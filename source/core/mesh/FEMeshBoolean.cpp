#include    "../../inc/mesh/FEMeshBoolean.hpp"
#include    "../../inc/mesh/FEMeshBuilder.hpp"
#include    "../../inc/FEFormatHelper.hpp"

#include    "../boolean/include/FEManifold.h"

#include    <algorithm>
#include    <atomic>
#include    <cmath>
#include    <condition_variable>
#include    <mutex>
#include    <thread>
#include    <vector>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// uint32 索引列表的列表(顶点到入射面的邻接表等)
        /// </summary>
        using   UintLists   =   std::vector<uints>;

        /// <summary>
        /// 工作线程列表
        /// </summary>
        using   Threads     =   std::vector<std::thread>;

        /// <summary>
        /// 三角面汤:位置按 double 存放(3 个/顶点),索引为三角面顶点下标
        /// </summary>
        struct  TriSoup
        {
            /// <summary>顶点位置,每顶点 3 个 double</summary>
            reals     _positions;
            /// <summary>三角面索引,长度必为 3 的倍数</summary>
            uints     _indices;
        };

        /// <summary>
        /// 解码位置属性为 double 数组
        /// </summary>
        /// <param name="mesh">源网格</param>
        /// <param name="out">输出位置数组,每顶点 3 个 double</param>
        /// <param name="count">输出顶点数量</param>
        /// <returns>true 表示读取成功</returns>
        bool    readPositions(const FEMesh& mesh,reals& out,uint32& count)
        {
            out.clear();
            count   =   0;
            const   FEAttribyteBuffer*  pos =   nullptr;
            for (const auto& var : mesh.buffers())
            {
                if (var.attr().slot() == IS_VERTEX_POS)
                {
                    pos =   &var;
                    break;
                }
            }
            if (pos == nullptr || pos->buffer() == nullptr || pos->data() == nullptr)
                return  false;
            const   uint32  n   =   pos->count();
            if (n == 0)
                return  false;

            /// 解码缓冲按线程复用, 避免每次转换重复分配
            static  thread_local  floats    decoded;
            if (!FEVertexFormat::unpack(pos->data(),n,pos->attr().format(),decoded))
                return  false;
            const   size_t  components  =   decoded.size() / n;
            if (components < 3)
                return  false;

            out.resize(size_t(n) * 3);
            for (uint32 i = 0; i < n; ++i)
            {
                out[size_t(i) * 3 + 0]  =   double(decoded[size_t(i) * components + 0]);
                out[size_t(i) * 3 + 1]  =   double(decoded[size_t(i) * components + 1]);
                out[size_t(i) * 3 + 2]  =   double(decoded[size_t(i) * components + 2]);
            }
            count   =   n;
            return  true;
        }

        /// <summary>
        /// 收集所有三角面索引(支持非索引与 8/16/32 位索引图元)
        /// </summary>
        /// <param name="mesh">源网格</param>
        /// <param name="out">输出索引数组</param>
        void    appendIndices(const FEMesh& mesh,uints& out)
        {
            for (const auto& var : mesh.primitives())
            {
                if (!var || var->primitive() != PRI_TRIANGLES)
                    continue;
                const   int offset  =   var->vertexOffset();
                switch (var->type())
                {
                case DRAW_ARRAY:
                    {
                        const   auto*   pri =   var->as<FEDrawArray>();
                        out.reserve(out.size() + pri->count());
                        for (uint32 i = 0; i < pri->count(); ++i)
                            out.push_back(uint32(int(pri->start() + i) + offset));
                    }
                    break;
                case DRAW_ELEMENT_UINT8:
                    {
                        const   auto*   pri =   var->as<FEDrawElementUint8>();
                        out.reserve(out.size() + pri->count());
                        for (auto v : pri->index())
                            out.push_back(uint32(int(v) + offset));
                    }
                    break;
                case DRAW_ELEMENT_UINT16:
                    {
                        const   auto*   pri =   var->as<FEDrawElementUint16>();
                        out.reserve(out.size() + pri->count());
                        for (auto v : pri->index())
                            out.push_back(uint32(int(v) + offset));
                    }
                    break;
                case DRAW_ELEMENT_UINT32:
                    {
                        const   auto*   pri =   var->as<FEDrawElementUint32>();
                        out.reserve(out.size() + pri->count());
                        for (auto v : pri->index())
                            out.push_back(uint32(int64(v) + int64(offset)));
                    }
                    break;
                default:
                    break;
                }
            }
        }

        /// <summary>
        /// 从 FEMesh 提取三角面汤,并校验索引范围
        /// </summary>
        /// <param name="mesh">源网格</param>
        /// <param name="soup">输出三角面汤</param>
        /// <returns>true 表示提取成功且索引合法</returns>
        bool    extractSoup(const FEMesh& mesh,TriSoup& soup)
        {
            uint32  vertCount   =   0;
            if (!readPositions(mesh,soup._positions,vertCount))
                return  false;
            soup._indices.clear();
            appendIndices(mesh,soup._indices);
            if (soup._indices.size() < 3 || (soup._indices.size() % 3) != 0)
                return  false;
            for (auto idx : soup._indices)
            {
                if (idx >= vertCount)
                    return  false;
            }
            return  true;
        }

        /// <summary>
        /// 焊接阶段的跨调用复用暂存区
        /// </summary>
        struct  WeldScratch
        {
            /// <summary>顶点排序索引,长度等于输入顶点数</summary>
            uints     _order;
            /// <summary>原始顶点到焊接后顶点的重映射,长度等于输入顶点数</summary>
            uints     _remap;
            /// <summary>焊接后位置,每顶点 3 个 double</summary>
            reals     _positions;
            /// <summary>焊接后三角面索引</summary>
            uints     _indices;
        };

        /// <summary>
        /// 精确位置去重(排序 + 唯一 + 索引重映射),并剔除退化三角面
        /// </summary>
        /// <param name="soup">输入三角面汤</param>
        /// <param name="scratch">复用暂存区,结果写入其 _positions/_indices</param>
        /// <returns>true 表示去重成功且仍有有效三角面</returns>
        bool    weldSoup(const TriSoup& soup,WeldScratch& scratch)
        {
            reals&  positions   =   scratch._positions;
            uints&  indices     =   scratch._indices;
            /// 失败时输出必须为空,防止复用缓冲残留上一次调用的数据
            positions.clear();
            indices.clear();

            const   size_t  vertCount   =   soup._positions.size() / 3;
            if (vertCount == 0 || soup._indices.size() < 3)
                return  false;

            /// 含非有限坐标时放弃精确去重, 交给带容差的 Merge 兜底
            for (double v : soup._positions)
            {
                if (!std::isfinite(v))
                    return  false;
            }

            uints&  order   =   scratch._order;
            /// 等长时 resize 不写内存,随后每个元素都会被覆盖
            order.resize(vertCount);
            for (size_t i = 0; i < vertCount; ++i)
                order[i]    =   uint32(i);

            const   auto&   src =   soup._positions;
            std::sort(order.begin(),order.end(),[&src](uint32 a,uint32 b)
            {
                const   double* pa  =   &src[size_t(a) * 3];
                const   double* pb  =   &src[size_t(b) * 3];
                if (pa[0] != pb[0])
                    return  pa[0] < pb[0];
                if (pa[1] != pb[1])
                    return  pa[1] < pb[1];
                return  pa[2] < pb[2];
            });

            uints&  remap   =   scratch._remap;
            remap.resize(vertCount);        ///< 每个元素随后都会被赋值,无需零初始化
            positions.reserve(soup._positions.size());
            uint32  lastVert    =   0xFFFFFFFFu;
            for (size_t i = 0; i < vertCount; ++i)
            {
                const   uint32  v   =   order[i];
                bool    isNew   =   (lastVert == 0xFFFFFFFFu);
                if (!isNew)
                {
                    const   double* pa  =   &src[size_t(lastVert) * 3];
                    const   double* pb  =   &src[size_t(v) * 3];
                    isNew   =   (pa[0] != pb[0]) || (pa[1] != pb[1]) || (pa[2] != pb[2]);
                }
                if (isNew)
                {
                    lastVert    =   v;
                    positions.push_back(src[size_t(v) * 3 + 0]);
                    positions.push_back(src[size_t(v) * 3 + 1]);
                    positions.push_back(src[size_t(v) * 3 + 2]);
                }
                remap[v]    =   uint32(positions.size() / 3 - 1);
            }

            indices.reserve(soup._indices.size());
            for (size_t t = 0; t < soup._indices.size(); t += 3)
            {
                const   uint32  a   =   remap[soup._indices[t + 0]];
                const   uint32  b   =   remap[soup._indices[t + 1]];
                const   uint32  c   =   remap[soup._indices[t + 2]];
                if (a == b || b == c || a == c)     ///< 退化三角形
                    continue;
                indices.push_back(a);
                indices.push_back(b);
                indices.push_back(c);
            }
            return  !indices.empty();
        }

        /// <summary>
        /// 引擎 4x4 矩阵转 manifold 的 3x4 变换矩阵(均为列主序)
        /// </summary>
        /// <param name="m">引擎矩阵</param>
        /// <returns>manifold 变换矩阵</returns>
        FE::mat3x4    toManifoldMatrix(const mat4r& m)
        {
            FE::mat3x4    out;
            for (int c = 0; c < 4; ++c)
                out[c]  =   FE::vec3(m[c][0],m[c][1],m[c][2]);
            return  out;
        }

        /// <summary>
        /// FEMesh 转 manifold 实体网格
        /// </summary>
        /// <param name="mesh">源网格</param>
        /// <param name="out">输出 manifold 对象</param>
        /// <returns>true 表示转换成功且为有效非空流形</returns>
        bool    toManifold(const FEMesh& mesh,FE::FEManifold& out)
        {
            /// 三角面汤与焊接暂存均按线程复用,避免每次布尔运算重复分配
            static  thread_local  TriSoup       soup;
            static  thread_local  WeldScratch   weldScratch;
            if (!extractSoup(mesh,soup))
                return  false;

            /// 由位置/索引构造 manifold 并校验
            auto    build   =   [](const reals& positions
                                  ,const uints& indices
                                  ,FE::FEManifold& result)->bool
            {
                FE::MeshGL  gl;
                gl.numProp  =   3;
                gl.vertProperties.resize(positions.size());
                for (size_t i = 0; i < positions.size(); ++i)
                    gl.vertProperties[i]    =   float(positions[i]);
                gl.triVerts =   indices;

                FE::FEManifold  tmp(gl);
                if (tmp.Status() != FE::FEManifold::Error::NoError || tmp.IsEmpty())
                    return  false;
                result  =   std::move(tmp);
                return  true;
            };

            /// 快速路径: 精确位置去重(排序 + 唯一 + 索引重映射), 兼容 24 顶点立方体这类重复顶点输入
            if (weldSoup(soup,weldScratch))
            {
                if (build(weldScratch._positions,weldScratch._indices,out))
                    return  true;
            }

            /// 兜底: 保留原始三角面汤, 交给带容差的 Merge 焊接(处理浮点微差/退化情况)
            FE::MeshGL  gl;
            gl.numProp  =   3;
            gl.vertProperties.resize(soup._positions.size());
            for (size_t i = 0; i < soup._positions.size(); ++i)
                gl.vertProperties[i]    =   float(soup._positions[i]);
            gl.triVerts =   soup._indices;
            gl.Merge();

            FE::FEManifold  result(gl);
            if (result.Status()  !=  FE::FEManifold::Error::NoError)
                return  false;
            if (result.IsEmpty())
                return  false;
            out =   std::move(result);
            return  true;
        }

        /// <summary>
        /// manifold 实体网格转 FEMesh:位置 + 平滑法线 + 索引三角面
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="src">源 manifold 对象</param>
        /// <returns>结果网格;为空或失败时返回 nullptr</returns>
        Mesh    fromManifold(FEContext& ctx,const FE::FEManifold& src)
        {
            if (src.Status() != FE::FEManifold::Error::NoError || src.IsEmpty())
                return  nullptr;

            const   FE::MeshGL    gl  =   src.GetMeshGL();
            const   uint32              vertCount   =   uint32(gl.NumVert());
            if (vertCount == 0 || gl.triVerts.empty())
                return  nullptr;

            /// 面法线: 单位法线用于平滑组聚类, 未归一化叉积(长度∝面积)用于加权
            struct  FaceNormal
            {
                float   _ux,_uy,_uz;
                double  _wx,_wy,_wz;
                bool    _valid;
            };
            /// <summary>
            /// 面法线数组
            /// </summary>
            using   FaceNormals =   std::vector<FaceNormal>;
            const   uint32  stride      =   gl.numProp;
            const   size_t  triCount    =   gl.triVerts.size() / 3;
            FaceNormals     faceNormals(triCount,FaceNormal{0.0f,0.0f,0.0f,0.0,0.0,0.0,false});
            UintLists       incident(vertCount);

            for (size_t t = 0; t < triCount; ++t)
            {
                const   uint32  i0  =   gl.triVerts[t * 3 + 0];
                const   uint32  i1  =   gl.triVerts[t * 3 + 1];
                const   uint32  i2  =   gl.triVerts[t * 3 + 2];
                if (i0 >= vertCount || i1 >= vertCount || i2 >= vertCount)
                    continue;
                incident[i0].push_back(uint32(t));
                incident[i1].push_back(uint32(t));
                incident[i2].push_back(uint32(t));

                const   float*  p0  =   &gl.vertProperties[size_t(i0) * stride];
                const   float*  p1  =   &gl.vertProperties[size_t(i1) * stride];
                const   float*  p2  =   &gl.vertProperties[size_t(i2) * stride];
                const   double  ax  =   p1[0] - p0[0];
                const   double  ay  =   p1[1] - p0[1];
                const   double  az  =   p1[2] - p0[2];
                const   double  bx  =   p2[0] - p0[0];
                const   double  by  =   p2[1] - p0[1];
                const   double  bz  =   p2[2] - p0[2];
                const   double  nx  =   ay * bz - az * by;
                const   double  ny  =   az * bx - ax * bz;
                const   double  nz  =   ax * by - ay * bx;
                const   double  len =   std::sqrt(nx * nx + ny * ny + nz * nz);
                if (len <= 1e-20)
                    continue;
                FaceNormal& f   =   faceNormals[t];
                f._valid        =   true;
                f._wx           =   nx;
                f._wy           =   ny;
                f._wz           =   nz;
                f._ux           =   float(nx / len);
                f._uy           =   float(ny / len);
                f._uz           =   float(nz / len);
            }

            /// 顶点按面法线聚类(平滑组): 夹角小于阈值的面共享一个法线,
            /// 硬边(如板面与孔壁交界)自动拆分成不同顶点, 避免被平均成斜面
            const   float   kCosThreshold   =   0.82f;      ///< 约 35°
            floats  positions;
            floats  normals;
            uints   indices;
            positions.reserve(size_t(vertCount) * 3);
            normals.reserve(size_t(vertCount) * 3);
            indices.reserve(triCount * 3);
            uints cornerOut(triCount * 3,0xFFFFFFFFu);

            struct  Cluster
            {
                double  _wx,_wy,_wz;
                uint32  _out;
            };
            std::vector<Cluster>    clusters;

            for (uint32 v = 0; v < vertCount; ++v)
            {
                const auto& inc =   incident[v];
                if (inc.empty())
                    continue;
                clusters.clear();
                const   float*  p   =   &gl.vertProperties[size_t(v) * stride];

                for (uint32 t : inc)
                {
                    const   FaceNormal& f   =   faceNormals[t];
                    uint32  cl  =   0xFFFFFFFFu;
                    if (f._valid)
                    {
                        for (uint32 c = 0; c < uint32(clusters.size()); ++c)
                        {
                            const   Cluster&    item    =   clusters[c];
                            const   double      len     =   std::sqrt(item._wx * item._wx + item._wy * item._wy + item._wz * item._wz);
                            if (len <= 1e-20)
                                continue;
                            const   double  dot =   (item._wx * f._ux + item._wy * f._uy + item._wz * f._uz) / len;
                            if (dot >= kCosThreshold)
                            {
                                cl  =   c;
                                break;
                            }
                        }
                    }

                    uint32  corner  =   0;
                    if (gl.triVerts[t * 3 + 1] == v)
                        corner  =   1;
                    else if (gl.triVerts[t * 3 + 2] == v)
                        corner  =   2;
                    const   size_t  key =   size_t(t) * 3 + corner;

                    if (cl == 0xFFFFFFFFu)
                    {
                        /// 新建平滑组: 该组共享一个新顶点
                        cl          =   uint32(clusters.size());
                        const   uint32  out =   uint32(positions.size() / 3);
                        clusters.push_back(Cluster{0.0,0.0,0.0,out});
                        positions.push_back(p[0]);
                        positions.push_back(p[1]);
                        positions.push_back(p[2]);
                        normals.push_back(0.0f);
                        normals.push_back(0.0f);
                        normals.push_back(0.0f);
                        cornerOut[key]  =   out;
                    }
                    else
                    {
                        cornerOut[key]  =   clusters[cl]._out;
                    }
                    if (f._valid)
                    {
                        clusters[cl]._wx    +=  f._wx;
                        clusters[cl]._wy    +=  f._wy;
                        clusters[cl]._wz    +=  f._wz;
                    }
                }

                for (const Cluster& item : clusters)
                {
                    const   double  len =   std::sqrt(item._wx * item._wx
                                            +   item._wy * item._wy + item._wz * item._wz);
                    float   nx  =   0.0f;
                    float   ny  =   0.0f;
                    float   nz  =   1.0f;
                    if (len > 1e-20)
                    {
                        nx  =   float(item._wx / len);
                        ny  =   float(item._wy / len);
                        nz  =   float(item._wz / len);
                    }
                    normals[size_t(item._out) * 3 + 0]  =   nx;
                    normals[size_t(item._out) * 3 + 1]  =   ny;
                    normals[size_t(item._out) * 3 + 2]  =   nz;
                }
            }

            for (size_t t = 0; t < triCount; ++t)
            {
                const   uint32  a   =   cornerOut[t * 3 + 0];
                const   uint32  b   =   cornerOut[t * 3 + 1];
                const   uint32  c   =   cornerOut[t * 3 + 2];
                if (a == 0xFFFFFFFFu || b == 0xFFFFFFFFu || c == 0xFFFFFFFFu)
                    continue;
                indices.push_back(a);
                indices.push_back(b);
                indices.push_back(c);
            }

            const   Attrs   attrs   =
            {
                FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT),
                FEAttribute(IS_VERTEX_NOR,FMT_R32G32B32_FLOAT)
            };
            Mesh    mesh    =   FEMeshBuilder::makeMesh(ctx,attrs,positions,normals,{},{},indices);
            if (mesh)
                mesh->updateAabb();
            return  mesh;
        }

    }

    Mesh    FEMeshBoolean::boolean(FEContext& ctx,const FEMesh& lhs,const FEMesh& rhs,FEBooleanOp op)
    {
        FE::FEManifold  a;
        FE::FEManifold  b;
        if (!toManifold(lhs,a) || !toManifold(rhs,b))
            return  nullptr;

        FE::FEManifold  result;
        switch (op)
        {
        case FEBooleanOp::Union:
            result  =   a + b;
            break;
        case FEBooleanOp::Difference:
            result  =   a - b;
            break;
        case FEBooleanOp::Intersection:
            result  =   a ^ b;
            break;
        default:
            return  nullptr;
        }
        return  fromManifold(ctx,result);
    }

    Mesh    FEMeshBoolean::boolean(FEContext& ctx,const FEMesh& lhs,const mat4r& lhsMatrix,
                                   const FEMesh& rhs,const mat4r& rhsMatrix,FEBooleanOp op)
    {
        FE::FEManifold  a;
        FE::FEManifold  b;
        if (!toManifold(lhs,a) || !toManifold(rhs,b))
            return  nullptr;

        /// 单位矩阵直接跳过,避免无谓的顶点变换
        if (!(lhsMatrix == mat4r(1.0)))
        {
            a   =   a.Transform(toManifoldMatrix(lhsMatrix));
            if (a.Status() != FE::FEManifold::Error::NoError || a.IsEmpty())
                return  nullptr;
        }
        if (!(rhsMatrix == mat4r(1.0)))
        {
            b   =   b.Transform(toManifoldMatrix(rhsMatrix));
            if (b.Status() != FE::FEManifold::Error::NoError || b.IsEmpty())
                return  nullptr;
        }

        FE::FEManifold  result;
        switch (op)
        {
        case FEBooleanOp::Union:
            result  =   a + b;
            break;
        case FEBooleanOp::Difference:
            result  =   a - b;
            break;
        case FEBooleanOp::Intersection:
            result  =   a ^ b;
            break;
        default:
            return  nullptr;
        }
        return  fromManifold(ctx,result);
    }

    Mesh    FEMeshBoolean::unite(FEContext& ctx,const FEMesh& lhs,const FEMesh& rhs)
    {
        return  boolean(ctx,lhs,rhs,FEBooleanOp::Union);
    }

    Mesh    FEMeshBoolean::difference(FEContext& ctx,const FEMesh& lhs,const FEMesh& rhs)
    {
        return  boolean(ctx,lhs,rhs,FEBooleanOp::Difference);
    }

    Mesh    FEMeshBoolean::difference(FEContext& ctx,const FEMesh& lhs,const FEMesh& cutter,const mat4rs& transforms)
    {
        if (transforms.empty())
            return  nullptr;

        FE::FEManifold  base;
        FE::FEManifold  proto;
        if (!toManifold(lhs,base) || !toManifold(cutter,proto))
            return  nullptr;

        /// 按实例变换展开切削体, 再批量求并(实例互不相交时开销很小)
        std::vector<FE::FEManifold> cutters;
        cutters.reserve(transforms.size());
        for (const auto& t : transforms)
        {
            FE::FEManifold  instance    =   proto.Transform(toManifoldMatrix(t));
            if (instance.Status() != FE::FEManifold::Error::NoError || instance.IsEmpty())
                return  nullptr;
            cutters.push_back(std::move(instance));
        }

        FE::FEManifold  tool    =   cutters.size() == 1
                                    ?   cutters.front()
                                    :   FE::FEManifold::BatchBoolean(cutters,FE::OpType::Add);
        if (tool.Status() != FE::FEManifold::Error::NoError || tool.IsEmpty())
            return  nullptr;

        FE::FEManifold  result  =   base - tool;
        return  fromManifold(ctx,result);
    }

    Mesh    FEMeshBoolean::intersect(FEContext& ctx,const FEMesh& lhs,const FEMesh& rhs)
    {
        return  boolean(ctx,lhs,rhs,FEBooleanOp::Intersection);
    }

    bool    FEMeshBoolean::isBooleanReady(const FEMesh& mesh)
    {
        TriSoup soup;
        return  extractSoup(mesh,soup);
    }

    void    FEMeshBooleanBatch::execute(uint32 index)
    {
        BooleanResult&          result  =   _results[index];
        const   BooleanTask&    job     =   _tasks[index];
        if (_canceled.load())
        {
            result._code    =   BE_CANCELED;
        }
        else if (job._lhs == nullptr || job._rhs == nullptr)
        {
            result._code    =   BE_INVALID_INPUT;
        }
        else
        {
            try
            {
                /// 直接复用带变换的单任务入口:与串行调用产生完全相同的结果
                result._mesh    =   FEMeshBoolean::boolean(   *_ctx
                                                          ,   *job._lhs
                                                          ,   job._lhsTransform
                                                          ,   *job._rhs
                                                          ,   job._rhsTransform
                                                          ,   job._op);
                result._code    =   (result._mesh != nullptr) ? BE_OK : BE_OPERATION_FAILED;
            }
            catch (...)
            {
                /// 单个任务异常单独记账,不影响同批其它任务
                result._mesh    =   nullptr;
                result._code    =   BE_EXCEPTION;
            }
        }

        if (result._code != BE_OK)
            _failed.fetch_add(1);
        if (_completed.fetch_add(1) + 1 < total())
            return;

        /// 最后一个完成任务置终态:与 wait() 共用 _mutex,避免丢失唤醒
        {
            std::lock_guard<std::mutex>    lock(_mutex);
            _finished   =   true;
        }
        _cv.notify_all();
        if (_onDone != nullptr)
        {
            try
            {
                _onDone(*this);
            }
            catch (...)
            {
                /// 回调异常不能传播到线程池工作线程
            }
        }
    }

    void    FEMeshBooleanBatch::wait() const
    {
        std::unique_lock<std::mutex>    lock(_mutex);
        _cv.wait(lock,[this]()
        {
            return  _finished;
        });
    }

    void    FEMeshBooleanBatch::runTeam(FEMeshBooleanBatch* batch,uint workers)
    {
        /// 工作窃取:所有线程从同一原子游标取下一个下标,任务耗时不均时自动均衡
        AtomicUint32    index{0};
        auto    pull    =   [batch,&index]()
        {
            for (;;)
            {
                const   uint32  i   =   index.fetch_add(1);
                if (i >= batch->total())
                    return;
                batch->execute(i);
            }
        };

        /// 调用线程本身参与执行:批次线程总数严格等于 workers,不额外常驻
        Threads     threads;
        threads.reserve(workers > 1 ? workers - 1 : 0);
        for (uint i = 1; i < workers; ++i)
        {
            try
            {
                threads.emplace_back(pull);
            }
            catch (...)
            {
                /// 线程创建失败:已有线程与调用线程继续消费任务,不丢任务
                break;
            }
        }
        pull();

        /// 批次结束即回收:join 全部线程,不保留任何后台线程
        for (auto& thread : threads)
        {
            if (thread.joinable())
                thread.join();
        }
    }

    BooleanBatch    FEMeshBoolean::runBatch(FEContext& ctx,const BooleanTasks& tasks,FEMeshBooleanBatch::Callback onDone,uint workerCount,FEBatchRunMode mode)
    {
        BooleanBatch    batch   =   new FEMeshBooleanBatch();
        batch->_ctx             =   &ctx;
        batch->_tasks           =   tasks;
        batch->_results.resize(tasks.size());
        batch->_onDone          =   std::move(onDone);

        /// 空任务:直接进入终态,同步返回;异步回调在调用线程触发一次
        if (tasks.empty())
        {
            batch->_finished    =   true;
            if (batch->_onDone != nullptr)
            {
                try
                {
                    batch->_onDone(*batch);
                }
                catch (...)
                {
                }
            }
            return  batch;
        }

        /// 线程数:0 表示按 CPU 核心数自动分配;不超过任务数,并限制线程上限
        uint    workers =   (workerCount == 0) ?   std::thread::hardware_concurrency() :   workerCount;
        if (workers == 0)
            workers =   1;
        workers =   (std::min<uint>)(workers,64);
        workers =   (std::min<uint>)(workers,uint(tasks.size()));
        workers =   (std::max<uint>)(workers,1);

        /// 等待方式:Auto 沿用旧行为(无回调则等待),Sync/Async 由调用方显式指定
        const   bool    wait    =   (mode == BRM_SYNC) || (mode == BRM_AUTO && batch->_onDone == nullptr);
        if (wait)
        {
            /// 同步等待:调用线程作为工作线程之一参与执行,返回时线程已全部回收
            FEMeshBooleanBatch::runTeam(batch.get(),workers);
            return  batch;
        }

        /// 异步模式:临时驱动线程负责组队与 join,全部任务结束后自行退出,无常驻线程;
        /// 线程按值持有句柄强引用,调用方提前丢弃句柄也不会出现悬空
        FEMeshBooleanBatch* core    =   batch.get();
        std::thread([batch,core,workers]()
        {
            FEMeshBooleanBatch::runTeam(core,workers);
        }).detach();
        return  batch;
    }
}
