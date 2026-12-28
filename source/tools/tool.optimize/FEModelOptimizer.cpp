#include    "FEModelOptimizer.hpp"

#include    <algorithm>
#include    <cmath>
#include    <cstdint>
#include    <cstring>
#include    <limits>
#include    <unordered_set>
#include    <utility>
#include    <vector>

#include    "../../../inc/FEFormatHelper.hpp"
#include    "../../../inc/node/FENode.hpp"
#include    "../../inc/skin/asset/FESkin.hpp"
#include    "../../../inc/material/FEMaterialOptimizer.hpp"
#include    "../../../inc/material/FEMaterialPBR.hpp"

#include    "../../../inc/geometry/FEGeometryBox.hpp"
#include    "../../../inc/geometry/FEGeometryPlane.hpp"
#include    "../../../inc/geometry/FEGeometrySphere.hpp"
#include    "../../../inc/geometry/FEGeometryCylinder.hpp"
#include    "../../../inc/geometry/FEGeometryTorus.hpp"
#include    "../../../inc/geometry/FEGeometryPRCN.hpp"
#include    "../../../inc/geometry/FEGeometryPRPY.hpp"
#include    "../../../inc/geometry/FEGeometryPRDH.hpp"
#include    "../../../inc/geometry/FEGeometryPRCP.hpp"
#include    "../../../inc/geometry/FEGeometryPRRT.hpp"

namespace   FE
{
    namespace
    {
        /// <summary>参数化单个网格允许的最大顶点数,避免对超大模型做无意义的识别</summary>
        constexpr   size_t      kMaxParamVertices   =   500000;
        /// <summary>参数化允许的最大分段数</summary>
        constexpr   uint32      kMaxSegments        =   512;
        /// <summary>几何中心判定相对包围盒对角线的倍率</summary>
        constexpr   double      kCenterScale        =   4.0;
        /// <summary>浮点参数共享/比较使用的量化精度</summary>
        constexpr   double      kParamQuant         =   10000.0;
        /// <summary>
        /// 网格裸指针集合
        /// </summary>
        using   MeshPtrSet          =   std::unordered_set<FEMesh*>;
        /// <summary>
        /// 网格强引用列表
        /// </summary>
        using   MeshList            =   std::vector<Mesh>;
        /// <summary>
        /// 已删除节点指针集合,避免重复入口造成重复统计
        /// </summary>
        using   RemovedNodeSet      =   std::unordered_set<const FENode*>;

        /// <summary>
        /// 解码后的网格数据:位置/法线/UV + 三角形索引 + 包围盒
        /// </summary>
        struct  DecodedMesh
        {
            /// <summary>属性签名(槽位+格式),用于确认重建网格属性一致</summary>
            std::string         _attrKey;
            /// <summary>位置(float3 交错)</summary>
            std::vector<float>  _pos;
            /// <summary>法线(float3 交错),可能为空</summary>
            std::vector<float>  _nor;
            /// <summary>UV(float2 交错),可能为空</summary>
            std::vector<float>  _uv;
            /// <summary>是否包含法线</summary>
            bool                _hasNor     =   false;
            /// <summary>是否包含 UV</summary>
            bool                _hasUv      =   false;
            /// <summary>三角形顶点索引</summary>
            std::vector<uint32> _triangles;
            /// <summary>包围盒最小点</summary>
            float3              _min        =   float3(0.0f);
            /// <summary>包围盒最大点</summary>
            float3              _max        =   float3(0.0f);
            /// <summary>包围盒对角线长度</summary>
            double              _diag       =   0.0;

            /// <summary>顶点数量</summary>
            size_t  vertexCount() const
            {
                return  _pos.size() / 3;
            }
        };

        /// <summary>
        /// 量化后的顶点记录:位置3 + 法线3 + UV2
        /// </summary>
        struct  VertexRec
        {
            int64   _v[8]   =   {0,0,0,0,0,0,0,0};

            int     compare(const VertexRec& other) const
            {
                for (int i = 0; i < 8; ++i)
                {
                    if (_v[i] < other._v[i])    return  -1;
                    if (_v[i] > other._v[i])    return  1;
                }
                return  0;
            }
            bool    operator < (const VertexRec& other) const
            {
                return  compare(other) < 0;
            }
            bool    operator == (const VertexRec& other) const
            {
                return  compare(other) == 0;
            }
        };

        /// <summary>
        /// 保持绕序的三角形记录:三个顶点按循环顺序规范化
        /// </summary>
        struct  TriangleRec
        {
            VertexRec   _v[3];

            bool    operator < (const TriangleRec& other) const
            {
                for (int i = 0; i < 3; ++i)
                {
                    const int   cmp =   _v[i].compare(other._v[i]);
                    if (cmp != 0)
                        return  cmp < 0;
                }
                return  false;
            }
            bool    operator == (const TriangleRec& other) const
            {
                for (int i = 0; i < 3; ++i)
                {
                    if (!(_v[i] == other._v[i]))
                        return  false;
                }
                return  true;
            }
        };

        /// <summary>
        /// 量化浮点值,带溢出保护
        /// </summary>
        int64   quantizeValue(double value,double eps)
        {
            const   double  q   =   value / eps;
            constexpr   double  kLimit  =   4.0e15;
            if (q >= kLimit)    return  int64(kLimit);
            if (q <= -kLimit)   return  int64(-kLimit);
            return  int64(std::llround(q));
        }

        /// <summary>
        /// 展开网格属性为 float 数组
        /// </summary>
        bool    unpackAttribute(const FEAttribyteBuffer& buffer,uint32 components,std::vector<float>& out,uint32& count)
        {
            if (buffer.data() == nullptr || buffer.count() == 0)
                return  false;
            floats  decoded;
            if (!FEVertexFormat::unpack(buffer.data(),buffer.count(),buffer.attr().format(),decoded))
                return  false;
            if (decoded.size() != size_t(buffer.count()) * components)
                return  false;
            out     =   std::move(decoded);
            count   =   buffer.count();
            return  true;
        }

        /// <summary>
        /// 从图元中展开三角形顶点索引
        /// </summary>
        bool    decodeTriangles(const FEMesh& mesh,std::vector<uint32>& out)
        {
            const   auto&   primitives  =   mesh.primitives();
            if (primitives.size() != 1 || primitives[0] == nullptr)
                return  false;
            const   Primitive   pri =   primitives[0];
            if (pri->lod() != nullptr || pri->primitive() != PRI_TRIANGLES)
                return  false;

            const   uint32  vertexOffset    =   uint32(pri->vertexOffset());

            switch (pri->type())
            {
            case DRAW_ARRAY:
                {
                    const   auto*   draw    =   pri->as<FEDrawArray>();
                    if (draw == nullptr)
                        return  false;
                    const   uint32  first   =   draw->start() + vertexOffset;
                    const   uint32  count   =   draw->count();
                    for (uint32 i = 0; i + 2 < count; i += 3)
                    {
                        out.push_back(first + i + 0);
                        out.push_back(first + i + 1);
                        out.push_back(first + i + 2);
                    }
                }
                break;
            case DRAW_ELEMENT_UINT8:
                {
                    const   auto*   draw    =   pri->as<FEDrawElementUint8>();
                    if (draw == nullptr)
                        return  false;
                    const   auto&   index   =   draw->index();
                    const   uint32  first   =   uint32(draw->indexOffset());
                    if (first >= index.size())
                        return  false;
                    const   uint32  count   =   (std::min)(uint32(draw->count()),uint32(index.size()) - first);
                    for (uint32 i = 0; i + 2 < count; i += 3)
                    {
                        out.push_back(uint32(index[first + i + 0]) + vertexOffset);
                        out.push_back(uint32(index[first + i + 1]) + vertexOffset);
                        out.push_back(uint32(index[first + i + 2]) + vertexOffset);
                    }
                }
                break;
            case DRAW_ELEMENT_UINT16:
                {
                    const   auto*   draw    =   pri->as<FEDrawElementUint16>();
                    if (draw == nullptr)
                        return  false;
                    const   auto&   index   =   draw->index();
                    const   uint32  first   =   uint32(draw->indexOffset());
                    if (first >= index.size())
                        return  false;
                    const   uint32  count   =   (std::min)(uint32(draw->count()),uint32(index.size()) - first);
                    for (uint32 i = 0; i + 2 < count; i += 3)
                    {
                        out.push_back(uint32(index[first + i + 0]) + vertexOffset);
                        out.push_back(uint32(index[first + i + 1]) + vertexOffset);
                        out.push_back(uint32(index[first + i + 2]) + vertexOffset);
                    }
                }
                break;
            case DRAW_ELEMENT_UINT32:
                {
                    const   auto*   draw    =   pri->as<FEDrawElementUint32>();
                    if (draw == nullptr)
                        return  false;
                    const   auto&   index   =   draw->index();
                    const   uint32  first   =   uint32(draw->indexOffset());
                    if (first >= index.size())
                        return  false;
                    const   uint32  count   =   (std::min)(uint32(draw->count()),uint32(index.size()) - first);
                    for (uint32 i = 0; i + 2 < count; i += 3)
                    {
                        out.push_back(index[first + i + 0] + vertexOffset);
                        out.push_back(index[first + i + 1] + vertexOffset);
                        out.push_back(index[first + i + 2] + vertexOffset);
                    }
                }
                break;
            default:
                return  false;
            }
            return  !out.empty();
        }

        /// <summary>
        /// 解码网格:仅接受单图元、三角形、POS/NOR/UV 属性的网格
        /// </summary>
        bool    decodeMesh(const FEMesh& mesh,DecodedMesh& out)
        {
            out     =   DecodedMesh();

            const   FEAttribyteBuffer*  posBuffer   =   nullptr;
            const   FEAttribyteBuffer*  norBuffer   =   nullptr;
            const   FEAttribyteBuffer*  uvBuffer    =   nullptr;
            std::vector<std::pair<uint32,uint32>>   signature;
            for (const auto& buffer : mesh.buffers())
            {
                const   uint32  slot    =   uint32(buffer.attr().slot());
                const   uint32  format  =   uint32(buffer.attr().format());
                if (slot == uint32(IS_VERTEX_POS))
                {
                    if (posBuffer != nullptr)   return  false;
                    posBuffer   =   &buffer;
                }
                else if (slot == uint32(IS_VERTEX_NOR))
                {
                    if (norBuffer != nullptr)   return  false;
                    norBuffer   =   &buffer;
                }
                else if (slot == uint32(IS_VERTEX_TEXCOORD0))
                {
                    if (uvBuffer != nullptr)    return  false;
                    uvBuffer    =   &buffer;
                }
                else
                {
                    return  false;
                }
                signature.emplace_back(slot,format);
            }
            if (posBuffer == nullptr)
                return  false;

            uint32  vertexCount =   0;
            if (!unpackAttribute(*posBuffer,3,out._pos,vertexCount) || vertexCount < 3)
                return  false;
            if (norBuffer != nullptr)
            {
                uint32  count =   0;
                if (!unpackAttribute(*norBuffer,3,out._nor,count) || count != vertexCount)
                    return  false;
                out._hasNor =   true;
            }
            if (uvBuffer != nullptr)
            {
                uint32  count =   0;
                if (!unpackAttribute(*uvBuffer,2,out._uv,count) || count != vertexCount)
                    return  false;
                out._hasUv  =   true;
            }
            if (!decodeTriangles(mesh,out._triangles))
                return  false;

            /// 属性签名排序后拼成字符串,与重建网格比对
            std::sort(signature.begin(),signature.end());
            for (const auto& item : signature)
            {
                out._attrKey    +=  std::to_string(item.first);
                out._attrKey    +=  ':';
                out._attrKey    +=  std::to_string(item.second);
                out._attrKey    +=  ';';
            }

            /// 包围盒与对角线
            out._min    =   float3(out._pos[0],out._pos[1],out._pos[2]);
            out._max    =   out._min;
            for (size_t i = 0; i < vertexCount; ++i)
            {
                const   float   x   =   out._pos[i * 3 + 0];
                const   float   y   =   out._pos[i * 3 + 1];
                const   float   z   =   out._pos[i * 3 + 2];
                out._min.x  =   (std::min)(out._min.x,x);
                out._min.y  =   (std::min)(out._min.y,y);
                out._min.z  =   (std::min)(out._min.z,z);
                out._max.x  =   (std::max)(out._max.x,x);
                out._max.y  =   (std::max)(out._max.y,y);
                out._max.z  =   (std::max)(out._max.z,z);
            }
            const   double  dx  =   double(out._max.x) - double(out._min.x);
            const   double  dy  =   double(out._max.y) - double(out._min.y);
            const   double  dz  =   double(out._max.z) - double(out._min.z);
            out._diag   =   std::sqrt(dx * dx + dy * dy + dz * dz);
            return  out._diag > 0.0;
        }

        /// <summary>
        /// 构造顶点记录
        /// </summary>
        VertexRec   makeRec(const DecodedMesh& mesh,size_t index,double posEps,double attrEps)
        {
            VertexRec   rec;
            rec._v[0]   =   quantizeValue(mesh._pos[index * 3 + 0],posEps);
            rec._v[1]   =   quantizeValue(mesh._pos[index * 3 + 1],posEps);
            rec._v[2]   =   quantizeValue(mesh._pos[index * 3 + 2],posEps);
            if (mesh._hasNor)
            {
                rec._v[3]   =   quantizeValue(mesh._nor[index * 3 + 0],attrEps);
                rec._v[4]   =   quantizeValue(mesh._nor[index * 3 + 1],attrEps);
                rec._v[5]   =   quantizeValue(mesh._nor[index * 3 + 2],attrEps);
            }
            if (mesh._hasUv)
            {
                rec._v[6]   =   quantizeValue(mesh._uv[index * 2 + 0],attrEps);
                rec._v[7]   =   quantizeValue(mesh._uv[index * 2 + 1],attrEps);
            }
            return  rec;
        }

        /// <summary>
        /// 计算保持绕序的规范化三角形记录
        /// </summary>
        TriangleRec makeTriangle(const VertexRec& a,const VertexRec& b,const VertexRec& c)
        {
            TriangleRec result;
            result._v[0]    =   a;
            result._v[1]    =   b;
            result._v[2]    =   c;
            /// 只在循环序中选择字典序最小者,不做交换,保持三角形绕序
            TriangleRec rotated;
            rotated._v[0]   =   b;
            rotated._v[1]   =   c;
            rotated._v[2]   =   a;
            if (rotated < result)
                result  =   rotated;
            rotated._v[0]   =   c;
            rotated._v[1]   =   a;
            rotated._v[2]   =   b;
            if (rotated < result)
                result  =   rotated;
            return  result;
        }

        /// <summary>
        /// 顺序无关的完全等价判定:顶点多重集 + 三角形多重集(含属性与绕序)
        /// </summary>
        bool    equivalent(const DecodedMesh& a,const DecodedMesh& b,double tolerance)
        {
            if (a._attrKey != b._attrKey || a._hasNor != b._hasNor || a._hasUv != b._hasUv)
                return  false;
            if (a.vertexCount() != b.vertexCount() || a._triangles.size() != b._triangles.size())
                return  false;

            const   double  posEps  =   (std::max)(1e-9,a._diag * tolerance);
            const   double  attrEps =   (std::max)(1e-5,tolerance * kCenterScale);

            std::vector<VertexRec>  recA(a.vertexCount());
            std::vector<VertexRec>  recB(b.vertexCount());
            for (size_t i = 0; i < a.vertexCount(); ++i)
                recA[i] =   makeRec(a,i,posEps,attrEps);
            for (size_t i = 0; i < b.vertexCount(); ++i)
                recB[i] =   makeRec(b,i,posEps,attrEps);

            std::vector<VertexRec>  sortedA   =   recA;
            std::vector<VertexRec>  sortedB   =   recB;
            std::sort(sortedA.begin(),sortedA.end());
            std::sort(sortedB.begin(),sortedB.end());
            for (size_t i = 0; i < sortedA.size(); ++i)
            {
                if (!(sortedA[i] == sortedB[i]))
                    return  false;
            }

            std::vector<TriangleRec>    triA;
            std::vector<TriangleRec>    triB;
            triA.reserve(a._triangles.size() / 3);
            triB.reserve(b._triangles.size() / 3);
            for (size_t i = 0; i + 2 < a._triangles.size(); i += 3)
            {
                if (a._triangles[i] >= recA.size() || a._triangles[i+1] >= recA.size() || a._triangles[i+2] >= recA.size())
                    return  false;
                triA.push_back(makeTriangle(recA[a._triangles[i]],recA[a._triangles[i+1]],recA[a._triangles[i+2]]));
            }
            for (size_t i = 0; i + 2 < b._triangles.size(); i += 3)
            {
                if (b._triangles[i] >= recB.size() || b._triangles[i+1] >= recB.size() || b._triangles[i+2] >= recB.size())
                    return  false;
                triB.push_back(makeTriangle(recB[b._triangles[i]],recB[b._triangles[i+1]],recB[b._triangles[i+2]]));
            }
            std::sort(triA.begin(),triA.end());
            std::sort(triB.begin(),triB.end());
            for (size_t i = 0; i < triA.size(); ++i)
            {
                if (!(triA[i] == triB[i]))
                    return  false;
            }
            return  true;
        }

        /// <summary>
        /// 用几何体按原网格属性重建,并与原网格做等价校验
        /// </summary>
        bool    validateGeometry(FEGeometryParam* geometry,const FEMesh& mesh,const DecodedMesh& original,double tolerance)
        {
            if (geometry == nullptr)
                return  false;
            const   Mesh    rebuilt =   geometry->triangular(mesh.inputs());
            if (rebuilt == nullptr)
                return  false;
            DecodedMesh     decoded;
            if (!decodeMesh(*rebuilt,decoded))
                return  false;
            return  equivalent(original,decoded,tolerance);
        }

        /// <summary>
        /// 统计去重后的浮点值数量(相邻差值大于 eps 视为不同值)
        /// </summary>
        uint32  uniqueCount(std::vector<double> values,double eps)
        {
            if (values.empty())
                return  0;
            std::sort(values.begin(),values.end());
            uint32  count   =   1;
            double  last    =   values[0];
            for (size_t i = 1; i < values.size(); ++i)
            {
                if (values[i] - last > eps)
                {
                    ++  count;
                    last    =   values[i];
                }
            }
            return  count;
        }

        /// <summary>
        /// 提取某一轴坐标
        /// </summary>
        std::vector<double> axisValues(const DecodedMesh& mesh,int axis)
        {
            const   size_t  count   =   mesh.vertexCount();
            std::vector<double> values;
            values.reserve(count);
            for (size_t i = 0; i < count; ++i)
                values.push_back(double(mesh._pos[i * 3 + axis]));
            return  values;
        }

        /// <summary>
        /// 包围盒中心是否在原点附近
        /// </summary>
        bool    centered(const DecodedMesh& mesh,double eps,bool x,bool y,bool z)
        {
            const   double  cx  =   (double(mesh._min.x) + double(mesh._max.x)) * 0.5;
            const   double  cy  =   (double(mesh._min.y) + double(mesh._max.y)) * 0.5;
            const   double  cz  =   (double(mesh._min.z) + double(mesh._max.z)) * 0.5;
            if (x && std::fabs(cx) > eps)   return  false;
            if (y && std::fabs(cy) > eps)   return  false;
            if (z && std::fabs(cz) > eps)   return  false;
            return  true;
        }

        /// <summary>
        /// 顶点在 XZ 平面上到给定中心的距离
        /// </summary>
        double  radialXZ(const DecodedMesh& mesh,size_t index,double cx,double cz)
        {
            const   double  dx  =   double(mesh._pos[index * 3 + 0]) - cx;
            const   double  dz  =   double(mesh._pos[index * 3 + 2]) - cz;
            return  std::sqrt(dx * dx + dz * dz);
        }

        /// <summary>
        /// 顶点在 XY 平面上到给定中心的距离
        /// </summary>
        double  radialXY(const DecodedMesh& mesh,size_t index,double cx,double cy)
        {
            const   double  dx  =   double(mesh._pos[index * 3 + 0]) - cx;
            const   double  dy  =   double(mesh._pos[index * 3 + 1]) - cy;
            return  std::sqrt(dx * dx + dy * dy);
        }

        /// <summary>
        /// 收集指定 y 层的顶点索引
        /// </summary>
        std::vector<uint32> rowsAtY(const DecodedMesh& mesh,double y,double eps)
        {
            std::vector<uint32> result;
            for (uint32 i = 0; i < mesh.vertexCount(); ++i)
            {
                if (std::fabs(double(mesh._pos[i * 3 + 1]) - y) <= eps)
                    result.push_back(i);
            }
            return  result;
        }

        /// <summary>
        /// 统计某一层顶点的角度去重数量(角度单位:弧度)
        /// </summary>
        uint32  uniqueAnglesXZ(const DecodedMesh& mesh,const std::vector<uint32>& indices,double cx,double cz,double eps,double* maxAngle)
        {
            std::vector<double> angles;
            angles.reserve(indices.size());
            for (uint32 index : indices)
            {
                const   double  dx  =   double(mesh._pos[index * 3 + 0]) - cx;
                const   double  dz  =   double(mesh._pos[index * 3 + 2]) - cz;
                if (std::fabs(dx) <= eps && std::fabs(dz) <= eps)
                    continue;
                double  angle   =   std::atan2(dz,dx);
                if (angle < 0.0)
                    angle   +=  double(TWO_PI);
                angles.push_back(angle);
                if (maxAngle != nullptr && angle > *maxAngle)
                    *maxAngle   =   angle;
            }
            if (angles.empty())
                return  0;
            std::sort(angles.begin(),angles.end());
            uint32  count   =   1;
            double  last    =   angles[0];
            for (size_t i = 1; i < angles.size(); ++i)
            {
                if (angles[i] - last > eps)
                {
                    ++  count;
                    last    =   angles[i];
                }
            }
            return  count;
        }

        /// <summary>
        /// 统计某一层顶点在 XY 平面上的角度去重数量
        /// </summary>
        uint32  uniqueAnglesXY(const DecodedMesh& mesh,const std::vector<uint32>& indices,double cx,double cy,double eps,double* maxAngle)
        {
            std::vector<double> angles;
            angles.reserve(indices.size());
            for (uint32 index : indices)
            {
                const   double  dx  =   double(mesh._pos[index * 3 + 0]) - cx;
                const   double  dy  =   double(mesh._pos[index * 3 + 1]) - cy;
                if (std::fabs(dx) <= eps && std::fabs(dy) <= eps)
                    continue;
                double  angle   =   std::atan2(dy,dx);
                if (angle < 0.0)
                    angle   +=  double(TWO_PI);
                angles.push_back(angle);
                if (maxAngle != nullptr && angle > *maxAngle)
                    *maxAngle   =   angle;
            }
            if (angles.empty())
                return  0;
            std::sort(angles.begin(),angles.end());
            uint32  count   =   1;
            double  last    =   angles[0];
            for (size_t i = 1; i < angles.size(); ++i)
            {
                if (angles[i] - last > eps)
                {
                    ++  count;
                    last    =   angles[i];
                }
            }
            return  count;
        }

        /// <summary>
        /// 识别立方体
        /// </summary>
        Object  fitBox(FEContext& ctx,const FEMesh& mesh,const DecodedMesh& decoded,double tolerance)
        {
            const   double  eps =   (std::max)(1e-9,decoded._diag * tolerance);
            if (!centered(decoded,eps * kCenterScale,true,true,true))
                return  {};

            const   double  sx  =   double(decoded._max.x) - double(decoded._min.x);
            const   double  sy  =   double(decoded._max.y) - double(decoded._min.y);
            const   double  sz  =   double(decoded._max.z) - double(decoded._min.z);
            if (sx <= eps * 2.0 || sy <= eps * 2.0 || sz <= eps * 2.0)
                return  {};

            const   uint32  ux  =   uniqueCount(axisValues(decoded,0),eps);
            const   uint32  uy  =   uniqueCount(axisValues(decoded,1),eps);
            const   uint32  uz  =   uniqueCount(axisValues(decoded,2),eps);
            if (ux == 0 || uy == 0 || uz == 0 || ux > kMaxSegments || uy > kMaxSegments || uz > kMaxSegments)
                return  {};

            Object  object  =   new FEGeometryBox(ctx);
            auto*   geometry=   object->as<FEGeometryBox>();
            if (geometry == nullptr)
                return  {};
            geometry->param()._size    =   float3(float(sx),float(sy),float(sz));
            geometry->param()._segs    =   uint3((std::max)(1u,ux - 1),(std::max)(1u,uy - 1),(std::max)(1u,uz - 1));
            if (!validateGeometry(geometry,mesh,decoded,tolerance))
                return  {};
            return  object;
        }

        /// <summary>
        /// 识别平面
        /// </summary>
        Object  fitPlane(FEContext& ctx,const FEMesh& mesh,const DecodedMesh& decoded,double tolerance)
        {
            const   double  eps =   (std::max)(1e-9,decoded._diag * tolerance);
            const   double  sx  =   double(decoded._max.x) - double(decoded._min.x);
            const   double  sy  =   double(decoded._max.y) - double(decoded._min.y);
            const   double  sz  =   double(decoded._max.z) - double(decoded._min.z);
            if (sz > eps * 2.0 || sx <= eps * 2.0 || sy <= eps * 2.0)
                return  {};
            if (!centered(decoded,eps * kCenterScale,true,true,false))
                return  {};

            const   uint32  ux  =   uniqueCount(axisValues(decoded,0),eps);
            const   uint32  uy  =   uniqueCount(axisValues(decoded,1),eps);
            if (ux == 0 || uy == 0 || ux > kMaxSegments || uy > kMaxSegments)
                return  {};

            Object  object  =   new FEGeometryPlane(ctx);
            auto*   geometry=   object->as<FEGeometryPlane>();
            if (geometry == nullptr)
                return  {};
            geometry->param()._width   =   float(sx);
            geometry->param()._height  =   float(sy);
            geometry->param()._wSegs   =   (std::max)(1u,ux - 1);
            geometry->param()._hSegs   =   (std::max)(1u,uy - 1);
            if (!validateGeometry(geometry,mesh,decoded,tolerance))
                return  {};
            return  object;
        }

        /// <summary>
        /// 识别球体
        /// </summary>
        Object  fitSphere(FEContext& ctx,const FEMesh& mesh,const DecodedMesh& decoded,double tolerance)
        {
            const   double  eps =   (std::max)(1e-9,decoded._diag * tolerance);
            if (!centered(decoded,eps * kCenterScale,true,true,true))
                return  {};

            const   double  radius  =   (std::max)((std::max)(double(decoded._max.x) - double(decoded._min.x),
                                                              double(decoded._max.y) - double(decoded._min.y)),
                                                  double(decoded._max.z) - double(decoded._min.z)) * 0.5;
            if (radius <= eps)
                return  {};
            for (size_t i = 0; i < decoded.vertexCount(); ++i)
            {
                const   double  len =   std::sqrt(double(decoded._pos[i*3+0]) * double(decoded._pos[i*3+0])
                                                + double(decoded._pos[i*3+1]) * double(decoded._pos[i*3+1])
                                                + double(decoded._pos[i*3+2]) * double(decoded._pos[i*3+2]));
                if (std::fabs(len - radius) > radius * tolerance * kCenterScale)
                    return  {};
            }

            const   uint32  uniqueY =   uniqueCount(axisValues(decoded,1),eps);
            if (uniqueY < 3 || uniqueY > kMaxSegments + 1)
                return  {};
            const   uint32  heightSegments  =   uniqueY - 1;
            const   size_t  vertexCount     =   decoded.vertexCount();
            if (vertexCount % (heightSegments + 1) != 0)
                return  {};
            const   uint32  widthSegments   =   uint32(vertexCount / (heightSegments + 1)) - 1;
            if (widthSegments < 3 || widthSegments > kMaxSegments)
                return  {};

            Object  object  =   new FEGeometrySphere(ctx);
            auto*   geometry=   object->as<FEGeometrySphere>();
            if (geometry == nullptr)
                return  {};
            auto&   param   =   geometry->param();
            param.radius            =   float(radius);
            param.widthSegments     =   widthSegments;
            param.heightSegments    =   heightSegments;
            param.phiStart          =   0.0f;
            param.phiLength         =   float(TWO_PI);
            param.thetaStart        =   0.0f;
            param.thetaLength       =   float(PI);
            if (!validateGeometry(geometry,mesh,decoded,tolerance))
                return  {};
            return  object;
        }

        /// <summary>
        /// 识别圆柱/圆锥/棱锥(FEGeometryCylinder)
        /// </summary>
        Object  fitCylinder(FEContext& ctx,const FEMesh& mesh,const DecodedMesh& decoded,double tolerance)
        {
            const   double  eps =   (std::max)(1e-9,decoded._diag * tolerance);
            if (!centered(decoded,eps * kCenterScale,true,true,true))
                return  {};

            const   double  height  =   double(decoded._max.y) - double(decoded._min.y);
            if (height <= eps)
                return  {};
            const   uint32  uniqueY =   uniqueCount(axisValues(decoded,1),eps);
            if (uniqueY < 2 || uniqueY > kMaxSegments + 1)
                return  {};
            const   uint32  heightSegments  =   uniqueY - 1;

            const   double  minY    =   double(decoded._min.y);
            const   double  maxY    =   double(decoded._max.y);
            const   auto    bottom  =   rowsAtY(decoded,minY,eps * 2.0);
            const   auto    top     =   rowsAtY(decoded,maxY,eps * 2.0);
            if (bottom.empty() || top.empty())
                return  {};

            double  radiusBottom    =   0.0;
            double  radiusTop       =   0.0;
            for (uint32 index : bottom)
                radiusBottom    =   (std::max)(radiusBottom,radialXZ(decoded,index,0.0,0.0));
            for (uint32 index : top)
                radiusTop       =   (std::max)(radiusTop,radialXZ(decoded,index,0.0,0.0));
            if (radiusBottom <= eps && radiusTop <= eps)
                return  {};

            /// 取半径最大的那一层统计圆周分段数
            std::vector<uint32> ring;
            const   double      maxRadius   =   (std::max)(radiusBottom,radiusTop);
            for (uint32 i = 0; i < decoded.vertexCount(); ++i)
            {
                if (radialXZ(decoded,i,0.0,0.0) >= maxRadius - eps * 2.0)
                    ring.push_back(i);
            }
            const   uint32  radialSegments  =   uniqueAnglesXZ(decoded,ring,0.0,0.0,1e-4,nullptr);
            if (radialSegments < 3 || radialSegments > kMaxSegments)
                return  {};

            const   size_t  torso   =   size_t(radialSegments + 1) * size_t(heightSegments + 1);
            const   size_t  capTop  =   radiusTop > eps ? size_t(radialSegments) + size_t(radialSegments + 1) : 0;
            const   size_t  capBot  =   radiusBottom > eps ? size_t(radialSegments) + size_t(radialSegments + 1) : 0;
            const   size_t  vertexCount =   decoded.vertexCount();

            bool    openEnded   =   false;
            if (vertexCount == torso)
                openEnded   =   true;
            else if (vertexCount != torso + capTop + capBot)
                return  {};

            Object  object  =   new FEGeometryCylinder(ctx);
            auto*   geometry=   object->as<FEGeometryCylinder>();
            if (geometry == nullptr)
                return  {};
            auto&   param   =   geometry->param();
            param.radiusTop         =   float(radiusTop);
            param.radiusBottom      =   float(radiusBottom);
            param.height            =   float(height);
            param.radialSegments    =   radialSegments;
            param.heightSegments    =   heightSegments;
            param.thetaStart        =   0.0f;
            param.thetaLength       =   float(TWO_PI);
            param.openEnded         =   openEnded;
            if (!validateGeometry(geometry,mesh,decoded,tolerance))
                return  {};
            return  object;
        }

        /// <summary>
        /// 识别圆环体(FEGeometryTorus,环面位于 XY 平面)
        /// </summary>
        Object  fitTorus(FEContext& ctx,const FEMesh& mesh,const DecodedMesh& decoded,double tolerance)
        {
            const   double  eps =   (std::max)(1e-9,decoded._diag * tolerance);
            if (!centered(decoded,eps * kCenterScale,true,true,true))
                return  {};

            double  minRadius   =   (std::numeric_limits<double>::max)();
            double  maxRadius   =   0.0;
            for (size_t i = 0; i < decoded.vertexCount(); ++i)
            {
                const   double  r   =   radialXY(decoded,i,0.0,0.0);
                minRadius   =   (std::min)(minRadius,r);
                maxRadius   =   (std::max)(maxRadius,r);
            }
            const   double  radius  =   (maxRadius + minRadius) * 0.5;
            const   double  tube    =   (maxRadius - minRadius) * 0.5;
            if (tube <= eps || radius <= eps || radius <= tube)
                return  {};

            std::vector<uint32> outer;
            for (uint32 i = 0; i < decoded.vertexCount(); ++i)
            {
                if (radialXY(decoded,i,0.0,0.0) >= maxRadius - eps * 2.0)
                    outer.push_back(i);
            }
            double          maxAngle    =   0.0;
            const   uint32  angleCount  =   uniqueAnglesXY(decoded,outer,0.0,0.0,1e-4,&maxAngle);
            if (angleCount < 3)
                return  {};

            const   size_t  vertexCount =   decoded.vertexCount();
            std::vector<uint32> tubularCandidates;
            if (angleCount >= 3)    tubularCandidates.push_back(angleCount);
            if (angleCount >= 4)    tubularCandidates.push_back(angleCount - 1);
            tubularCandidates.push_back(angleCount + 1);

            std::vector<double> arcCandidates;
            arcCandidates.push_back(double(TWO_PI));
            if (maxAngle > 0.0 && maxAngle < double(TWO_PI) - 1e-3)
                arcCandidates.push_back(maxAngle);

            for (uint32 tubular : tubularCandidates)
            {
                if (tubular < 3 || tubular > kMaxSegments)
                    continue;
                if (vertexCount % (tubular + 1) != 0)
                    continue;
                const   uint32  radial  =   uint32(vertexCount / (tubular + 1)) - 1;
                if (radial < 3 || radial > kMaxSegments)
                    continue;
                for (double arc : arcCandidates)
                {
                    Object  object  =   new FEGeometryTorus(ctx);
                    auto*   geometry=   object->as<FEGeometryTorus>();
                    if (geometry == nullptr)
                        continue;
                    auto&   param   =   geometry->param();
                    param.radius            =   float(radius);
                    param.tube              =   float(tube);
                    param.radialSegments    =   radial;
                    param.tubularSegments   =   tubular;
                    param.arc               =   float(arc);
                    if (validateGeometry(geometry,mesh,decoded,tolerance))
                        return  object;
                }
            }
            return  {};
        }

        /// <summary>
        /// 识别圆台体(PRCN)
        /// </summary>
        Object  fitPRCN(FEContext& ctx,const FEMesh& mesh,const DecodedMesh& decoded,double tolerance)
        {
            const   double  eps =   (std::max)(1e-9,decoded._diag * tolerance);
            if (!centered(decoded,eps * kCenterScale,false,true,false))
                return  {};

            const   double  height  =   double(decoded._max.y) - double(decoded._min.y);
            if (height <= eps)
                return  {};
            const   size_t  vertexCount =   decoded.vertexCount();
            if (vertexCount < 3 || ((vertexCount - 2) % 4) != 0)
                return  {};
            const   uint32  radialSegments  =   uint32((vertexCount - 2) / 4) - 1;
            if (radialSegments < 3 || radialSegments > kMaxSegments)
                return  {};

            const   double  minY    =   double(decoded._min.y);
            const   double  maxY    =   double(decoded._max.y);
            const   auto    bottom  =   rowsAtY(decoded,minY,eps * 2.0);
            const   auto    top     =   rowsAtY(decoded,maxY,eps * 2.0);
            if (bottom.empty() || top.empty())
                return  {};

            double  radiusBottom    =   0.0;
            double  bottomMinX      =   (std::numeric_limits<double>::max)();
            double  bottomMaxX      =   -bottomMinX;
            double  bottomMinZ      =   bottomMinX;
            double  bottomMaxZ      =   -bottomMinX;
            for (uint32 index : bottom)
            {
                radiusBottom    =   (std::max)(radiusBottom,radialXZ(decoded,index,0.0,0.0));
                bottomMinX      =   (std::min)(bottomMinX,double(decoded._pos[index * 3 + 0]));
                bottomMaxX      =   (std::max)(bottomMaxX,double(decoded._pos[index * 3 + 0]));
                bottomMinZ      =   (std::min)(bottomMinZ,double(decoded._pos[index * 3 + 2]));
                bottomMaxZ      =   (std::max)(bottomMaxZ,double(decoded._pos[index * 3 + 2]));
            }
            const   double  bottomCx    =   (bottomMinX + bottomMaxX) * 0.5;
            const   double  bottomCz    =   (bottomMinZ + bottomMaxZ) * 0.5;
            if (std::fabs(bottomCx) > eps * kCenterScale || std::fabs(bottomCz) > eps * kCenterScale)
                return  {};
            if (radiusBottom <= eps)
                return  {};

            double  topMinX =   (std::numeric_limits<double>::max)();
            double  topMaxX =   -topMinX;
            double  topMinZ =   topMinX;
            double  topMaxZ =   -topMinX;
            for (uint32 index : top)
            {
                topMinX =   (std::min)(topMinX,double(decoded._pos[index * 3 + 0]));
                topMaxX =   (std::max)(topMaxX,double(decoded._pos[index * 3 + 0]));
                topMinZ =   (std::min)(topMinZ,double(decoded._pos[index * 3 + 2]));
                topMaxZ =   (std::max)(topMaxZ,double(decoded._pos[index * 3 + 2]));
            }
            const   double  topCx   =   (topMinX + topMaxX) * 0.5;
            const   double  topCz   =   (topMinZ + topMaxZ) * 0.5;
            double          radiusTop   =   0.0;
            for (uint32 index : top)
                radiusTop   =   (std::max)(radiusTop,radialXZ(decoded,index,topCx,topCz));

            Object  object  =   new FEGeometryPRCN(ctx);
            auto*   geometry=   object->as<FEGeometryPRCN>();
            if (geometry == nullptr)
                return  {};
            auto&   param   =   geometry->param();
            param.bottomRadius  =   float(radiusBottom);
            param.topRadius     =   float(radiusTop);
            param.height        =   float(height);
            param.xOffset       =   float(topCx);
            param.yOffset       =   float(topCz);
            param.bottomTiltX   =   0.0f;
            param.bottomTiltY   =   0.0f;
            param.topTiltX      =   0.0f;
            param.topTiltY      =   0.0f;
            param.radialSegments=   radialSegments;
            if (!validateGeometry(geometry,mesh,decoded,tolerance))
                return  {};
            return  object;
        }

        /// <summary>
        /// 识别棱台体(PRPY)
        /// </summary>
        Object  fitPRPY(FEContext& ctx,const FEMesh& mesh,const DecodedMesh& decoded,double tolerance)
        {
            const   double  eps =   (std::max)(1e-9,decoded._diag * tolerance);
            if (decoded.vertexCount() != 24)
                return  {};

            const   double  height  =   double(decoded._max.y) - double(decoded._min.y);
            if (height <= eps)
                return  {};
            const   double  minY    =   double(decoded._min.y);
            const   double  maxY    =   double(decoded._max.y);
            const   auto    bottom  =   rowsAtY(decoded,minY,eps * 2.0);
            const   auto    top     =   rowsAtY(decoded,maxY,eps * 2.0);
            if (bottom.empty() || top.empty())
                return  {};

            auto    extents =   [&](const std::vector<uint32>& indices,double& minX,double& maxX,double& minZ,double& maxZ)
            {
                minX    =   (std::numeric_limits<double>::max)();
                maxX    =   -minX;
                minZ    =   minX;
                maxZ    =   -minX;
                for (uint32 index : indices)
                {
                    const   double  x   =   double(decoded._pos[index * 3 + 0]);
                    const   double  z   =   double(decoded._pos[index * 3 + 2]);
                    minX    =   (std::min)(minX,x);
                    maxX    =   (std::max)(maxX,x);
                    minZ    =   (std::min)(minZ,z);
                    maxZ    =   (std::max)(maxZ,z);
                }
            };

            double  bx0,bx1,bz0,bz1,tx0,tx1,tz0,tz1;
            extents(bottom,bx0,bx1,bz0,bz1);
            extents(top,tx0,tx1,tz0,tz1);
            const   double  bottomCx    =   (bx0 + bx1) * 0.5;
            const   double  bottomCz    =   (bz0 + bz1) * 0.5;
            if (std::fabs(bottomCx) > eps * kCenterScale || std::fabs(bottomCz) > eps * kCenterScale)
                return  {};

            Object  object  =   new FEGeometryPRPY(ctx);
            auto*   geometry=   object->as<FEGeometryPRPY>();
            if (geometry == nullptr)
                return  {};
            auto&   param   =   geometry->param();
            param.bottomXlen    =   float(bx1 - bx0);
            param.bottomYlen    =   float(bz1 - bz0);
            param.topXlen       =   float(tx1 - tx0);
            param.topYlen       =   float(tz1 - tz0);
            param.xOffset       =   float((tx0 + tx1) * 0.5);
            param.yOffset       =   float((tz0 + tz1) * 0.5);
            param.height        =   float(height);
            if (!validateGeometry(geometry,mesh,decoded,tolerance))
                return  {};
            return  object;
        }

        /// <summary>
        /// 识别椭球体(PRDH)
        /// </summary>
        Object  fitPRDH(FEContext& ctx,const FEMesh& mesh,const DecodedMesh& decoded,double tolerance)
        {
            const   double  eps =   (std::max)(1e-9,decoded._diag * tolerance);
            if (!centered(decoded,eps * kCenterScale,true,true,true))
                return  {};

            double  radius  =   0.0;
            for (size_t i = 0; i < decoded.vertexCount(); ++i)
                radius  =   (std::max)(radius,radialXZ(decoded,i,0.0,0.0));
            const   double  semiY   =   double(decoded._max.y);
            if (radius <= eps || semiY <= eps)
                return  {};

            const   uint32  uniqueY =   uniqueCount(axisValues(decoded,1),eps);
            if (uniqueY < 3 || uniqueY > kMaxSegments + 1)
                return  {};
            const   uint32  heightSegments  =   uniqueY - 1;
            const   size_t  vertexCount     =   decoded.vertexCount();
            if (vertexCount % (heightSegments + 1) != 0)
                return  {};
            const   uint32  widthSegments   =   uint32(vertexCount / (heightSegments + 1)) - 1;
            if (widthSegments < 3 || widthSegments > kMaxSegments)
                return  {};

            Object  object  =   new FEGeometryPRDH(ctx);
            auto*   geometry=   object->as<FEGeometryPRDH>();
            if (geometry == nullptr)
                return  {};
            auto&   param   =   geometry->param();
            param.radius            =   float(radius);
            param.height            =   float(semiY);
            param.widthSegments     =   widthSegments;
            param.heightSegments    =   heightSegments;
            if (!validateGeometry(geometry,mesh,decoded,tolerance))
                return  {};
            return  object;
        }

        /// <summary>
        /// 识别球冠体(PRCP)
        /// </summary>
        Object  fitPRCP(FEContext& ctx,const FEMesh& mesh,const DecodedMesh& decoded,double tolerance)
        {
            const   double  eps =   (std::max)(1e-9,decoded._diag * tolerance);
            const   double  minY    =   double(decoded._min.y);
            const   double  maxY    =   double(decoded._max.y);
            const   double  height  =   maxY - minY;
            if (height <= eps || std::fabs(minY) > eps * kCenterScale)
                return  {};
            if (!centered(decoded,eps * kCenterScale,true,false,true))
                return  {};

            const   auto    base    =   rowsAtY(decoded,minY,eps * 2.0);
            if (base.empty())
                return  {};
            double  baseRadius  =   0.0;
            for (uint32 index : base)
                baseRadius  =   (std::max)(baseRadius,radialXZ(decoded,index,0.0,0.0));
            if (baseRadius <= eps)
                return  {};
            const   double  radius  =   (baseRadius * baseRadius + height * height) / (2.0 * height);

            const   uint32  uniqueY =   uniqueCount(axisValues(decoded,1),eps);
            if (uniqueY < 2 || uniqueY > kMaxSegments + 1)
                return  {};
            const   uint32  heightSegments  =   uniqueY - 1;
            const   size_t  vertexCount     =   decoded.vertexCount();
            if (vertexCount < 1 || (vertexCount - 1) % (heightSegments + 1) != 0)
                return  {};
            const   uint32  radialSegments  =   uint32((vertexCount - 1) / (heightSegments + 1)) - 1;
            if (radialSegments < 3 || radialSegments > kMaxSegments)
                return  {};

            Object  object  =   new FEGeometryPRCP(ctx);
            auto*   geometry=   object->as<FEGeometryPRCP>();
            if (geometry == nullptr)
                return  {};
            auto&   param   =   geometry->param();
            param.radius            =   float(radius);
            param.height            =   float(height);
            param.radialSegments    =   radialSegments;
            param.heightSegments    =   heightSegments;
            if (!validateGeometry(geometry,mesh,decoded,tolerance))
                return  {};
            return  object;
        }

        /// <summary>
        /// 识别方环体(PRRT)
        /// </summary>
        Object  fitPRRT(FEContext& ctx,const FEMesh& mesh,const DecodedMesh& decoded,double tolerance)
        {
            const   double  eps =   (std::max)(1e-9,decoded._diag * tolerance);
            if (!centered(decoded,eps * kCenterScale,true,true,true))
                return  {};

            const   double  height  =   double(decoded._max.y) - double(decoded._min.y);
            if (height <= eps)
                return  {};
            double  innerRadius =   (std::numeric_limits<double>::max)();
            double  outerRadius =   0.0;
            for (size_t i = 0; i < decoded.vertexCount(); ++i)
            {
                const   double  r   =   radialXZ(decoded,i,0.0,0.0);
                innerRadius =   (std::min)(innerRadius,r);
                outerRadius =   (std::max)(outerRadius,r);
            }
            if (outerRadius <= eps || outerRadius <= innerRadius)
                return  {};

            std::vector<uint32> outer;
            for (uint32 i = 0; i < decoded.vertexCount(); ++i)
            {
                if (radialXZ(decoded,i,0.0,0.0) >= outerRadius - eps * 2.0)
                    outer.push_back(i);
            }
            double          maxAngle    =   0.0;
            const   uint32  angleCount  =   uniqueAnglesXZ(decoded,outer,0.0,0.0,1e-4,&maxAngle);
            if (angleCount < 3)
                return  {};

            const   size_t  vertexCount =   decoded.vertexCount();
            std::vector<uint32> segCandidates;
            segCandidates.push_back(angleCount);
            if (angleCount >= 4)    segCandidates.push_back(angleCount - 1);
            segCandidates.push_back(angleCount + 1);

            std::vector<double> arcCandidates;
            arcCandidates.push_back(double(TWO_PI));
            if (maxAngle > 0.0 && maxAngle < double(TWO_PI) - 1e-3)
                arcCandidates.push_back(maxAngle);

            for (uint32 segs : segCandidates)
            {
                if (segs < 3 || segs > kMaxSegments)
                    continue;
                const   size_t  fullCount   =   size_t(segs + 1) * 8;
                const   bool    full        =   vertexCount == fullCount;
                const   bool    partial     =   vertexCount == fullCount + 8;
                if (!full && !partial)
                    continue;
                for (double arc : arcCandidates)
                {
                    if (full && arc < double(TWO_PI) - 1e-3)
                        continue;
                    if (partial && arc >= double(TWO_PI) - 1e-3)
                        continue;
                    Object  object  =   new FEGeometryPRRT(ctx);
                    auto*   geometry=   object->as<FEGeometryPRRT>();
                    if (geometry == nullptr)
                        continue;
                    auto&   param   =   geometry->param();
                    param.innerRadius       =   float(innerRadius);
                    param.outerRadius       =   float(outerRadius);
                    param.height            =   float(height);
                    param.arcAngle          =   float(arc);
                    param.radialSegments    =   segs;
                    if (validateGeometry(geometry,mesh,decoded,tolerance))
                        return  object;
                }
            }
            return  {};
        }

        /// <summary>
        /// 参数化识别器表
        /// </summary>
        struct  Fitter
        {
            const   char*   _name;
            Object          (*_function)(FEContext&,const FEMesh&,const DecodedMesh&,double);
        };

        const   Fitter  g_fitters[]  =
        {
            {   "box",      fitBox      },
            {   "plane",    fitPlane    },
            {   "sphere",   fitSphere   },
            {   "cylinder", fitCylinder },
            {   "torus",    fitTorus    },
            {   "prcn",     fitPRCN     },
            {   "prpy",     fitPRPY     },
            {   "prdh",     fitPRDH     },
            {   "prcp",     fitPRCP     },
            {   "prrt",     fitPRRT     },
        };

        /// <summary>
        /// 生成几何参数缓存键(类型 + 量化参数);未知类型返回空串
        /// </summary>
        std::string geometryKey(const FEGeometry& geometry)
        {
            auto    addFloat    =   [](std::string& key,float value)
            {
                key +=  std::to_string((long long)std::llround(double(value) * kParamQuant));
                key +=  ',';
            };
            auto    addUint     =   [](std::string& key,uint32 value)
            {
                key +=  std::to_string(value);
                key +=  ',';
            };

            std::string key;
            if (const auto* ptr = dynamic_cast<const FEGeometryBox*>(&geometry))
            {
                key =   "box,";
                addFloat(key,ptr->param()._size.x);
                addFloat(key,ptr->param()._size.y);
                addFloat(key,ptr->param()._size.z);
                addUint(key,ptr->param()._segs.x);
                addUint(key,ptr->param()._segs.y);
                addUint(key,ptr->param()._segs.z);
                return  key;
            }
            if (const auto* ptr = dynamic_cast<const FEGeometryPlane*>(&geometry))
            {
                key =   "plane,";
                addFloat(key,ptr->param()._width);
                addFloat(key,ptr->param()._height);
                addUint(key,ptr->param()._wSegs);
                addUint(key,ptr->param()._hSegs);
                return  key;
            }
            if (const auto* ptr = dynamic_cast<const FEGeometrySphere*>(&geometry))
            {
                key =   "sphere,";
                addFloat(key,ptr->param().radius);
                addUint(key,ptr->param().widthSegments);
                addUint(key,ptr->param().heightSegments);
                addFloat(key,ptr->param().phiStart);
                addFloat(key,ptr->param().phiLength);
                addFloat(key,ptr->param().thetaStart);
                addFloat(key,ptr->param().thetaLength);
                return  key;
            }
            if (const auto* ptr = dynamic_cast<const FEGeometryCylinder*>(&geometry))
            {
                key =   "cylinder,";
                addFloat(key,ptr->param().radiusTop);
                addFloat(key,ptr->param().radiusBottom);
                addFloat(key,ptr->param().height);
                addUint(key,ptr->param().radialSegments);
                addUint(key,ptr->param().heightSegments);
                addFloat(key,ptr->param().thetaStart);
                addFloat(key,ptr->param().thetaLength);
                addUint(key,ptr->param().openEnded ? 1u : 0u);
                return  key;
            }
            if (const auto* ptr = dynamic_cast<const FEGeometryTorus*>(&geometry))
            {
                key =   "torus,";
                addFloat(key,ptr->param().radius);
                addFloat(key,ptr->param().tube);
                addUint(key,ptr->param().radialSegments);
                addUint(key,ptr->param().tubularSegments);
                addFloat(key,ptr->param().arc);
                return  key;
            }
            if (const auto* ptr = dynamic_cast<const FEGeometryPRCN*>(&geometry))
            {
                key =   "prcn,";
                addFloat(key,ptr->param().bottomRadius);
                addFloat(key,ptr->param().topRadius);
                addFloat(key,ptr->param().height);
                addFloat(key,ptr->param().xOffset);
                addFloat(key,ptr->param().yOffset);
                addFloat(key,ptr->param().bottomTiltX);
                addFloat(key,ptr->param().bottomTiltY);
                addFloat(key,ptr->param().topTiltX);
                addFloat(key,ptr->param().topTiltY);
                addUint(key,ptr->param().radialSegments);
                return  key;
            }
            if (const auto* ptr = dynamic_cast<const FEGeometryPRPY*>(&geometry))
            {
                key =   "prpy,";
                addFloat(key,ptr->param().bottomXlen);
                addFloat(key,ptr->param().bottomYlen);
                addFloat(key,ptr->param().topXlen);
                addFloat(key,ptr->param().topYlen);
                addFloat(key,ptr->param().xOffset);
                addFloat(key,ptr->param().yOffset);
                addFloat(key,ptr->param().height);
                return  key;
            }
            if (const auto* ptr = dynamic_cast<const FEGeometryPRDH*>(&geometry))
            {
                key =   "prdh,";
                addFloat(key,ptr->param().radius);
                addFloat(key,ptr->param().height);
                addUint(key,ptr->param().widthSegments);
                addUint(key,ptr->param().heightSegments);
                return  key;
            }
            if (const auto* ptr = dynamic_cast<const FEGeometryPRCP*>(&geometry))
            {
                key =   "prcp,";
                addFloat(key,ptr->param().radius);
                addFloat(key,ptr->param().height);
                addUint(key,ptr->param().radialSegments);
                addUint(key,ptr->param().heightSegments);
                return  key;
            }
            if (const auto* ptr = dynamic_cast<const FEGeometryPRRT*>(&geometry))
            {
                key =   "prrt,";
                addFloat(key,ptr->param().innerRadius);
                addFloat(key,ptr->param().outerRadius);
                addFloat(key,ptr->param().height);
                addFloat(key,ptr->param().arcAngle);
                addUint(key,ptr->param().radialSegments);
                return  key;
            }
            return  {};
        }

        /// <summary>
        /// 遍历节点树收集节点与蒙皮保护网格
        /// </summary>
        void    collectNode(FENode* node,std::vector<FENode*>& nodes,MeshPtrSet& protectedMeshes)
        {
            if (node == nullptr)
                return;
            nodes.push_back(node);
            for (const auto& component : node->components())
            {
                if (dynamic_cast<const FESkin*>(component.get()) == nullptr)
                    continue;
                auto    mesh    =   node->mesh();
                if (mesh != nullptr)
                    protectedMeshes.emplace(mesh.get());
                break;
            }
            for (auto& child : node->children())
                collectNode(child.get(),nodes,protectedMeshes);
        }

        /// <summary>
        /// 收集入口对象中可达的所有网格
        /// </summary>
        void    collectMeshes(Objects& entries,const std::vector<FENode*>& nodes,std::vector<Mesh>& meshes,MeshPtrSet& seen)
        {
            auto    add =   [&](Mesh mesh)
            {
                if (mesh == nullptr)
                    return;
                if (!seen.insert(mesh.get()).second)
                    return;
                meshes.push_back(mesh);
            };
            for (FENode* node : nodes)
                add(node->mesh());
            for (auto& object : entries)
            {
                if (auto* mesh = object ? object->cast<FEMesh>() : nullptr)
                    add(Mesh(mesh));
            }
        }

        /// <summary>
        /// 判断节点是否持有可渲染的有效 Mesh。
        /// 仅判断对象是否存在会把空壳 FEMesh 误当成有效数据,因此参数化几何
        /// 或至少一个非空图元且具备顶点数据的网格才算有效。
        /// </summary>
        /// <param name="node">待检测节点,允许为空</param>
        /// <returns>true 表示节点包含有效 Mesh 数据</returns>
        bool    hasValidMesh(const FENode* node)
        {
            if (node == nullptr)
                return  false;
            Mesh    mesh    =   node->mesh();
            if (mesh == nullptr)
                return  false;
            if (mesh->geometry() != nullptr)
                return  true;
            bool    hasPositions    =   false;
            for (const auto& buffer : mesh->buffers())
            {
                if (buffer.attr().slot() == IS_VERTEX_POS
                    && buffer.buffer() != nullptr && buffer.count() > 0)
                {
                    hasPositions    =   true;
                    break;
                }
            }
            if (!hasPositions)
                return  false;
            for (const auto& primitive : mesh->primitives())
            {
                if (primitive != nullptr)
                    return  true;
            }
            return  false;
        }

        /// <summary>
        /// 记录一个即将从场景树删除的节点及其 Mesh 引用
        /// </summary>
        /// <param name="node">被删除节点</param>
        /// <param name="stats">优化统计</param>
        /// <param name="detachedMeshes">被删除节点解除的 Mesh 强引用,保证统计期间对象仍存活</param>
        /// <param name="removedNodes">已统计的删除节点集合</param>
        void    recordRemovedNode(  FENode* node
                                  , OptimizeStats& stats
                                  , MeshList& detachedMeshes
                                  , RemovedNodeSet& removedNodes)
        {
            if (node == nullptr || !removedNodes.emplace(node).second)
                return;
            Mesh    mesh    =   node->mesh();
            if (mesh != nullptr)
            {
                ++  stats._removedMeshRefs;
                detachedMeshes.push_back(mesh);
            }
            ++  stats._emptyNodesRemoved;
        }

        /// <summary>
        /// 自底向上递归判定并删除无有效 Mesh 的空叶子。
        /// 子节点先处理:全部被删除后父节点若也无有效 Mesh,则继续删除,
        /// 因而整条无 Mesh 的父链会一直清理到入口根节点。
        /// </summary>
        /// <param name="parent">当前节点</param>
        /// <param name="stats">优化统计</param>
        /// <param name="detachedMeshes">被删除节点解除的 Mesh 强引用,保证统计期间对象存活</param>
        /// <param name="removedNodes">已统计的删除节点集合</param>
        /// <returns>true 表示当前节点已空,应由其父节点删除</returns>
        bool    pruneEmptyNodes(FENode* parent,OptimizeStats& stats,MeshList& detachedMeshes,
                                RemovedNodeSet& removedNodes)
        {
            if (parent == nullptr)
                return  false;

            /// 从后向前处理,erase 不会影响尚未访问的前序下标。
            auto&   children    =   parent->children();
            for (size_t i = children.size(); i > 0; --i)
            {
                Node    child   =   children[i - 1];
                if (child == nullptr)
                    continue;
                if (!pruneEmptyNodes(child.get(),stats,detachedMeshes,removedNodes))
                    continue;

                recordRemovedNode(child.get(),stats,detachedMeshes,removedNodes);
                parent->removeChild(child);
            }

            return  !hasValidMesh(parent) && parent->children().empty();
        }

        /// <summary>
        /// PBR 材质贴图槽位的读写访问器:去重后把共享纹理写回材质
        /// </summary>
        struct  TextureSlotAccess
        {
            /// <summary>读取槽位纹理</summary>
            TexPtr  (FEMaterialPBR::*_get)() const;
            /// <summary>写入槽位纹理</summary>
            void    (FEMaterialPBR::*_set)(TexPtr);
        };
        /// <summary>
        /// 参与纹理去重的 PBR 槽位表:环境/辐照度/BRDF/场景/阴影等运行时
        /// 共享贴图不在其中,避免破坏全局绑定
        /// </summary>
        const   TextureSlotAccess   g_textureSlots[]   =
        {
            { &FEMaterialPBR::baseColorMap,             &FEMaterialPBR::setBaseColorMap             },
            { &FEMaterialPBR::metallicRoughnessMap,     &FEMaterialPBR::setMetallicRoughnessMap     },
            { &FEMaterialPBR::normalMap,                &FEMaterialPBR::setNormalMap                },
            { &FEMaterialPBR::occlusionMap,             &FEMaterialPBR::setOcclusionMap             },
            { &FEMaterialPBR::emissiveMap,              &FEMaterialPBR::setEmissiveMap              },
            { &FEMaterialPBR::iriThicknessMap,          &FEMaterialPBR::setIriThicknessMap          },
        };

        /// <summary>
        /// 材质纹理内容去重:采样参数与源内容完全一致的纹理只保留一个实例,
        /// 其余槽位改绑已有实例。默认纹理/渲染目标没有内容指纹,不参与复用
        /// </summary>
        /// <param name="nodes">节点列表(材质来源)</param>
        /// <param name="stats">优化统计,累加唯一纹理数与合并次数</param>
        void    dedupTextures(const std::vector<FENode*>& nodes,OptimizeStats& stats)
        {
            std::unordered_map<FEMd5Key,TexPtr> cache;
            std::unordered_set<FEMaterialPBR*>  seen;
            for (FENode* node : nodes)
            {
                if (node == nullptr)
                    continue;
                auto    material    =   node->material();
                FEMaterialPBR*  pbr =   material != nullptr ? material->cast<FEMaterialPBR>() : nullptr;
                /// 共享材质只处理一次
                if (pbr == nullptr || !seen.insert(pbr).second)
                    continue;
                for (const auto& slot : g_textureSlots)
                {
                    TexPtr  texture =   (pbr->*slot._get)();
                    if (texture == nullptr)
                        continue;
                    const   FEMd5Key&   key =   texture->fingerprint();
                    /// 空指纹表示内容不可判定(默认纹理/程序纹理),不做合并
                    if (key.isNull())
                        continue;
                    auto    itr =   cache.find(key);
                    if (itr == cache.end())
                    {
                        cache.emplace(key,texture);
                        continue;
                    }
                    if (itr->second.get() == texture.get())
                        continue;
                    (pbr->*slot._set)(itr->second);
                    ++  stats._textureMerged;
                }
            }
            stats._textures =   uint32(cache.size());
        }
    }

    OptimizeStats   FEModelOptimizer::optimize(Objects& entries,const OptimizeOption& option)
    {
        OptimizeStats   stats;
        FEContext&      ctx =   FEContext::instance();

        /// 1. 收集根节点与节点表中的蒙皮保护网格
        Nodes                   roots;
        std::vector<FENode*>    nodes;
        MeshPtrSet              protectedMeshes;
        std::unordered_set<FENode*> seenNodes;
        for (auto& object : entries)
        {
            if (object == nullptr)
                continue;
            auto*   node    =   object->cast<FENode>();
            if (node == nullptr || !seenNodes.insert(node).second)
                continue;
            roots.emplace_back(node);
            collectNode(node,nodes,protectedMeshes);
        }
        stats._nodes    =   uint32(nodes.size());

        /// 2. 网格去重(必须在参数化之前,减少重复计算)
        if (option._dedup)
        {
            MeshDedupOption dedupOption;
            dedupOption._matchTransform =   option._dedupTransform;
            stats._dedup    =   FEMeshOptimizer::dedup(roots,dedupOption,false);
            /// 去重会改写节点的 mesh 指针,重新收集
            nodes.clear();
            protectedMeshes.clear();
            seenNodes.clear();
            for (auto& object : entries)
            {
                auto*   node    =   object ? object->cast<FENode>() : nullptr;
                if (node == nullptr || !seenNodes.insert(node).second)
                    continue;
                collectNode(node,nodes,protectedMeshes);
            }
        }

        /// 3. 收集唯一网格
        std::vector<Mesh>   meshes;
        MeshPtrSet          seenMeshes;
        collectMeshes(entries,nodes,meshes,seenMeshes);
        stats._meshes   =   uint32(meshes.size());

        /// 4. 已有参数化网格的几何对象共享
        std::unordered_map<std::string,FEGeometry*> geometryCache;
        std::unordered_set<FEGeometry*>             seenGeometries;
        for (auto& mesh : meshes)
        {
            auto*   geometry    =   mesh->geometry();
            if (geometry == nullptr)
                continue;
            seenGeometries.emplace(geometry);
            const   std::string key =   geometryKey(*geometry);
            if (key.empty())
                continue;
            auto    itr =   geometryCache.find(key);
            if (itr == geometryCache.end())
            {
                geometryCache.emplace(key,geometry);
            }
            else if (itr->second != geometry)
            {
                mesh->setGeometry(itr->second);
                ++  stats._geometryShared;
            }
        }

        /// 5. 非参数网格升级为参数化几何
        if (option._param)
        {
            std::unordered_set<std::string> enabledTypes;
            for (const auto& name : option._types)
                enabledTypes.insert(name);

            for (auto& mesh : meshes)
            {
                if (mesh == nullptr || mesh->geometry() != nullptr)
                    continue;
                if (protectedMeshes.count(mesh.get()) != 0)
                    continue;
                if (mesh->primitives().size() != 1 || mesh->primitives()[0] == nullptr
                    || mesh->primitives()[0]->lod() != nullptr)
                    continue;

                DecodedMesh decoded;
                if (!decodeMesh(*mesh,decoded))
                    continue;

                ++  stats._paramCandidates;
                if (decoded.vertexCount() > kMaxParamVertices)
                {
                    ++  stats._paramSkipped;
                    continue;
                }

                Object          fitted;
                const   char*   typeName    =   nullptr;
                for (const auto& fitter : g_fitters)
                {
                    if (!enabledTypes.empty() && enabledTypes.count(fitter._name) == 0)
                        continue;
                    Object  geometry    =   fitter._function(ctx,*mesh,decoded,option._tolerance);
                    if (geometry == nullptr)
                        continue;
                    fitted      =   std::move(geometry);
                    typeName    =   fitter._name;
                    break;
                }
                if (fitted == nullptr)
                {
                    ++  stats._paramSkipped;
                    continue;
                }

                FEGeometry*     geometry    =   fitted->as<FEGeometry>();
                const   std::string key     =   geometry != nullptr ? geometryKey(*geometry) : std::string();
                FEGeometry*     target      =   geometry;
                if (geometry != nullptr && !key.empty())
                {
                    auto    itr =   geometryCache.find(key);
                    if (itr == geometryCache.end())
                    {
                        geometryCache.emplace(key,geometry);
                    }
                    else if (itr->second != geometry)
                    {
                        target  =   itr->second;
                        ++  stats._geometryShared;
                    }
                }
                mesh->setGeometry(target);
                seenGeometries.emplace(mesh->geometry());
                ++  stats._paramConverted;
                ++  stats._paramByType[typeName != nullptr ? typeName : "unknown"];
            }
        }

        /// 6. 参数化网格去重:几何体与属性完全一致时共享同一网格对象
        if (option._dedup)
        {
            std::unordered_map<std::string,Mesh>    meshCache;
            for (FENode* node : nodes)
            {
                Mesh    mesh    =   node->mesh();
                if (mesh == nullptr || mesh->geometry() == nullptr)
                    continue;
                std::string key =   geometryKey(*mesh->geometry());
                if (key.empty())
                    continue;
                key +=  '|';
                for (const auto& attr : mesh->inputs())
                {
                    key +=  std::to_string(uint32(attr.slot()));
                    key +=  ':';
                    key +=  std::to_string(uint32(attr.format()));
                    key +=  ';';
                }
                auto    itr =   meshCache.find(key);
                if (itr == meshCache.end())
                {
                    meshCache.emplace(key,mesh);
                }
                else if (itr->second.get() != mesh.get())
                {
                    node->setMesh(itr->second.get());
                    ++  stats._paramMeshMerged;
                }
            }
        }

        /// 7. 材质内容去重:参数与贴图内容一致的材质共享实例
        if (option._dedup)
            stats._materialMerged   =   uint32(FEMaterialOptimizer::dedup(roots));

        /// 8. 纹理内容去重:采样参数与源内容一致的纹理共享实例,
        ///    材质槽位经 setter 改绑,描述符集随之刷新
        if (option._dedup)
            dedupTextures(nodes,stats);

        /// 9. 空叶子清理:放在参数化/去重/材质处理之后,确保只根据最终 Mesh
        ///    状态判定;该阶段不修改任何保留节点上的原有优化结果。
        if (option._removeEmptyLeaves)
        {
            MeshList        detachedMeshes;
            RemovedNodeSet  removedNodes;
            for (auto& object : entries)
            {
                Node    root    =   object ? object->cast<FENode>() : nullptr;
                if (root == nullptr)
                    continue;
                if (!pruneEmptyNodes(root.get(),stats,detachedMeshes,removedNodes))
                    continue;

                /// 入口根本身也为空:记录后从 entries 移除,确保不会写回空父链。
                recordRemovedNode(root.get(),stats,detachedMeshes,removedNodes);
                object  =   nullptr;
            }
            entries.erase(std::remove_if(entries.begin(),entries.end(),
                                          [](const Object& object){ return  object == nullptr; }),
                          entries.end());

            /// 用清理后的真实可达树重建节点/网格列表,供最终统计使用。
            roots.clear();
            nodes.clear();
            protectedMeshes.clear();
            seenNodes.clear();
            for (auto& object : entries)
            {
                auto*   node    =   object ? object->cast<FENode>() : nullptr;
                if (node == nullptr || !seenNodes.insert(node).second)
                    continue;
                roots.emplace_back(node);
                collectNode(node,nodes,protectedMeshes);
            }
            stats._nodesAfter   =   uint32(nodes.size());

            MeshList            remainingMeshes;
            MeshPtrSet          remainingMeshSet;
            collectMeshes(entries,nodes,remainingMeshes,remainingMeshSet);
            stats._meshesAfter  =   uint32(remainingMeshes.size());

            MeshPtrSet  detachedMeshSet;
            for (auto& mesh : detachedMeshes)
                detachedMeshSet.emplace(mesh.get());
            for (FEMesh* mesh : detachedMeshSet)
            {
                if (remainingMeshSet.count(mesh) == 0)
                    ++  stats._removedMeshes;
            }
            meshes  =   std::move(remainingMeshes);
        }
        else
        {
            stats._nodesAfter   =   stats._nodes;
            stats._meshesAfter  =   stats._meshes;
        }

        /// 10. 重新统计材质与几何体数量
        std::unordered_set<FEMaterial*> uniqueMaterials;
        for (FENode* node : nodes)
        {
            auto    material    =   node != nullptr ? node->material() : nullptr;
            if (material != nullptr)
                uniqueMaterials.emplace(material.get());
        }
        stats._materials    =   uint32(uniqueMaterials.size());
        seenGeometries.clear();
        for (auto& mesh : meshes)
        {
            auto*   geometry    =   mesh != nullptr ? mesh->geometry() : nullptr;
            if (geometry != nullptr)
                seenGeometries.emplace(geometry);
        }
        stats._geometries   =   uint32(seenGeometries.size());
        return  stats;
    }
}
