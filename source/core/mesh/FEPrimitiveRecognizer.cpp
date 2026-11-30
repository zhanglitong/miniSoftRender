#include    "../../inc/mesh/FEPrimitiveShape.hpp"
#include    "../../inc/FEContext.hpp"

#include    <algorithm>
#include    <cmath>
#include    <cstring>
#include    <unordered_map>
#include    <unordered_set>
#include    <vector>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 基础向量:统一使用引擎的 real3,不另建私有向量类型
        /// </summary>

        inline  double  dot(const real3& a,const real3& b)          {   return  glm::dot(a,b);                  }
        inline  real3   cross(const real3& a,const real3& b)        {   return  glm::cross(a,b);                }
        inline  double  length(const real3& a)                      {   return  glm::length(a);                 }
        inline  real3   normalize(const real3& a)
        {
            const   double  l   =   glm::length(a);
            return  l > 1e-30 ? real3(a.x/l,a.y/l,a.z/l) : real3(0.0);
        }
        inline  double  clamp01(double v)
        {
            return  v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
        }

        const   double  kPi     =   3.14159265358979323846;
        /// <summary>
        /// 球的平滑度上限:超过该二面角说明存在棱边(棱柱/棱锥),不能判为球
        /// </summary>
        const   double  kSphereMaxDihedral  =   40.0 * kPi / 180.0;
        /// <summary>
        /// 侧面三角形形心相对理想曲面的内缩比例上限。
        /// 圆的内接多边形三角化后形心必然略向内缩(24 段约 0.8%,八段约 6.7%),
        /// 该阈值用于排除"顶点恰好在圆柱面上、但表面明显凹陷"的情况
        /// </summary>
        const   double  kSurfaceChordTol    =   0.2;

        /// <summary>
        /// 对称矩阵特征分解
        /// </summary>

        /// <summary>
        /// 3x3 对称矩阵 Jacobi 特征分解;a 会被就地修改,d 为特征值,v 的列是对应特征向量
        /// </summary>
        void    jacobiEigen3(double a[3][3],double d[3],double v[3][3])
        {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    v[i][j] = (i == j) ? 1.0 : 0.0;

            for (int sweep = 0; sweep < 32; ++sweep)
            {
                const   double  off =   std::fabs(a[0][1]) + std::fabs(a[0][2]) + std::fabs(a[1][2]);
                if (off < 1e-18)
                    break;
                for (int p = 0; p < 2; ++p)
                {
                    for (int q = p + 1; q < 3; ++q)
                    {
                        if (std::fabs(a[p][q]) < 1e-18)
                            continue;
                        const   double  theta   =   (a[q][q] - a[p][p]) / (2.0 * a[p][q]);
                        const   double  t       =   (theta >= 0.0 ? 1.0 : -1.0)
                                                /   (std::fabs(theta) + std::sqrt(theta*theta + 1.0));
                        const   double  c       =   1.0 / std::sqrt(t*t + 1.0);
                        const   double  s       =   t * c;

                        const   double  app =   a[p][p];
                        const   double  aqq =   a[q][q];
                        const   double  apq =   a[p][q];
                        a[p][p] =   app - t * apq;
                        a[q][q] =   aqq + t * apq;
                        a[p][q] =   0.0;
                        a[q][p] =   0.0;

                        for (int i = 0; i < 3; ++i)
                        {
                            if (i == p || i == q)
                                continue;
                            const   double  aip =   a[i][p];
                            const   double  aiq =   a[i][q];
                            a[i][p] =   a[p][i] = c * aip - s * aiq;
                            a[i][q] =   a[q][i] = s * aip + c * aiq;
                        }
                        for (int i = 0; i < 3; ++i)
                        {
                            const   double  vip =   v[i][p];
                            const   double  viq =   v[i][q];
                            v[i][p] =   c * vip - s * viq;
                            v[i][q] =   s * vip + c * viq;
                        }
                    }
                }
            }
            for (int i = 0; i < 3; ++i)
                d[i]    =   a[i][i];
        }

        /// <summary>
        /// PCA:返回按特征值降序排列的轴
        /// </summary>
        void    computePca(const real3s& pts,real3& center,double eigVal[3],real3 eigVec[3])
        {
            center  =   real3(0,0,0);
            if (pts.empty())
                return;
            for (const auto& p : pts)
                center  =   center + p;
            center  =   center / double(pts.size());

            double  c[3][3] =   {   {0,0,0},{0,0,0},{0,0,0} };
            for (const auto& p : pts)
            {
                const   double  dx  =   p.x - center.x;
                const   double  dy  =   p.y - center.y;
                const   double  dz  =   p.z - center.z;
                c[0][0] +=  dx*dx;  c[0][1] += dx*dy;   c[0][2] += dx*dz;
                c[1][1] +=  dy*dy;  c[1][2] += dy*dz;
                c[2][2] +=  dz*dz;
            }
            c[1][0] =   c[0][1];
            c[2][0] =   c[0][2];
            c[2][1] =   c[1][2];

            const   double  inv =   1.0 / double(pts.size());
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    c[i][j] *=  inv;

            double  v[3][3];
            double  d[3];
            jacobiEigen3(c,d,v);

            int     order[3]    =   { 0,1,2 };
            std::sort(order,order + 3,[&](int a,int b) { return  d[a] > d[b]; });
            for (int i = 0; i < 3; ++i)
            {
                eigVal[i]   =   d[order[i]];
                eigVec[i]   =   normalize(real3(v[0][order[i]],v[1][order[i]],v[2][order[i]]));
            }
        }

        /// <summary>
        /// 用三条基向量构造四元数(列为局部轴)
        /// </summary>
        quatr   quatFromBasis(const real3& x,const real3& y,const real3& z)
        {
            const   tmat3<real> m(  real3(x.x,x.y,x.z),
                                    real3(y.x,y.y,y.z),
                                    real3(z.x,z.y,z.z));
            return  quatr(glm::quat_cast(m));
        }

        /// <summary>
        /// 网格数据提取
        /// </summary>

        /// <summary>
        /// 识别用的网格数据:焊接后的顶点与三角形、三角面法线和面积、包围盒对角线与拓扑统计
        /// </summary>
        struct  MeshData
        {
            real3s              _points;        // 焊接后的唯一顶点
            uints               _indices;       // 焊接后的三角形索引
            real3s              _triNormals;    // 每个三角形的几何法线
            reals               _triAreas;      // 每个三角形的面积
            real3               _centroid;
            double              _diag       =   0.0;
            uint32              _openEdges  =   0;  // 只被一个三角形使用的边(开放网格)
            double              _maxDihedral=   0.0;// 最大二面角,用于区分光滑曲面与棱面
        };

        /// <summary>
        /// 顶点焊接用的空间网格坐标
        /// </summary>
        struct  CellKey
        {
            long long   _x  =   0;
            long long   _y  =   0;
            long long   _z  =   0;

            bool    operator == (const CellKey& other) const
            {
                return  _x == other._x && _y == other._y && _z == other._z;
            }
        };

        /// <summary>
        /// 空间网格坐标的哈希函数
        /// </summary>
        struct  CellHash
        {
            size_t  operator () (const CellKey& k) const
            {
                size_t  h   =   std::hash<long long>()(k._x);
                h   =   h * 1000003u ^ std::hash<long long>()(k._y);
                h   =   h * 1000003u ^ std::hash<long long>()(k._z);
                return  h;
            }
        };

        /// <summary>
        /// 按位置焊接顶点,remap 保存原始索引到唯一顶点的映射
        /// </summary>
        void    weldPoints(const real3s& src,double eps,real3s& out,uints& remap)
        {
            out.clear();
            remap.assign(src.size(),0);
            if (eps <= 0.0)
                eps =   1e-9;

            using   CellMap     =   std::unordered_map<CellKey,uints,CellHash>;
            CellMap grid;
            const   double  eps2    =   eps * eps;

            for (size_t i = 0; i < src.size(); ++i)
            {
                const   real3&  p   =   src[i];
                const   long long   cx  =   (long long)std::floor(p.x / eps);
                const   long long   cy  =   (long long)std::floor(p.y / eps);
                const   long long   cz  =   (long long)std::floor(p.z / eps);

                uint32  found   =   0xFFFFFFFFu;
                for (int dx = -1; dx <= 1 && found == 0xFFFFFFFFu; ++dx)
                {
                    for (int dy = -1; dy <= 1 && found == 0xFFFFFFFFu; ++dy)
                    {
                        for (int dz = -1; dz <= 1 && found == 0xFFFFFFFFu; ++dz)
                        {
                            const   CellKey key =   { cx+dx,cy+dy,cz+dz };
                            auto    it  =   grid.find(key);
                            if (it == grid.end())
                                continue;
                            for (uint32 idx : it->second)
                            {
                                const   real3   diff    =   out[idx] - p;
                                if (dot(diff,diff) <= eps2)
                                {
                                    found   =   idx;
                                    break;
                                }
                            }
                        }
                    }
                }

                if (found == 0xFFFFFFFFu)
                {
                    found   =   uint32(out.size());
                    out.push_back(p);
                }
                remap[i]    =   found;
                grid[CellKey{cx,cy,cz}].push_back(found);
            }
        }

        /// <summary>
        /// 高斯消元(带部分主元),n <= 4
        /// </summary>
        bool    solveLinear(double a[4][4],double* b,int n,double* out)
        {
            for (int col = 0; col < n; ++col)
            {
                int     pivot   =   col;
                for (int row = col + 1; row < n; ++row)
                {
                    if (std::fabs(a[row][col]) > std::fabs(a[pivot][col]))
                        pivot   =   row;
                }
                if (std::fabs(a[pivot][col]) < 1e-18)
                    return  false;
                if (pivot != col)
                {
                    for (int j = col; j < n; ++j)
                        std::swap(a[col][j],a[pivot][j]);
                    std::swap(b[col],b[pivot]);
                }
                const   double  inv =   1.0 / a[col][col];
                for (int row = col + 1; row < n; ++row)
                {
                    const   double  f   =   a[row][col] * inv;
                    if (f == 0.0)
                        continue;
                    for (int j = col; j < n; ++j)
                        a[row][j] -= f * a[col][j];
                    b[row] -= f * b[col];
                }
            }
            for (int row = n - 1; row >= 0; --row)
            {
                double  sum =   b[row];
                for (int j = row + 1; j < n; ++j)
                    sum -=  a[row][j] * out[j];
                out[row]    =   sum / a[row][row];
            }
            return  true;
        }

        /// <summary>
        /// 从 FEMesh 提取识别所需的几何数据;只支持 R32G32B32 位置 + 三角形图元
        /// </summary>
        bool    extractMeshData(FEMesh& mesh,const FEPrimitiveOption& option,MeshData& data,std::string* reason)
        {
            auto    fail    =   [&](const char* msg)
            {
                if (reason != nullptr)
                    *reason =   msg;
                return  false;
            };

            data    =   MeshData();

            const   FEAttribyteBuffer*  pos =   nullptr;
            for (const auto& var : mesh.buffers())
            {
                if (var.data() == nullptr || var.length() == 0)
                    continue;
                if (var.attr().slot() == IS_VERTEX_POS)
                    pos =   &var;
            }
            if (pos == nullptr)
                return  fail("no position attribute");
            if (pos->attr().format() != FMT_R32G32B32_FLOAT)
                return  fail("unsupported position format");

            const   uint32  count   =   pos->count();
            if (count < option._minVertices)
                return  fail("too few vertices");

            const   float*  src =   (const float*)pos->data();
            real3s  raw(count);
            double  mn[3]   =   {  1e300,1e300,1e300 };
            double  mx[3]   =   { -1e300,-1e300,-1e300 };
            for (uint32 i = 0; i < count; ++i)
            {
                raw[i]  =   real3(src[i*3+0],src[i*3+1],src[i*3+2]);
                const   double  coord[3]    =   { raw[i].x,raw[i].y,raw[i].z };
                for (int k = 0; k < 3; ++k)
                {
                    if (coord[k] < mn[k])   mn[k] = coord[k];
                    if (coord[k] > mx[k])   mx[k] = coord[k];
                }
            }
            const   double  dx  =   mx[0] - mn[0];
            const   double  dy  =   mx[1] - mn[1];
            const   double  dz  =   mx[2] - mn[2];
            data._diag          =   std::sqrt(dx*dx + dy*dy + dz*dz);
            if (!(data._diag > 0.0))
                return  fail("degenerate bounds");

            // 位置焊接:glTF 常见按面拆分顶点,不焊接会导致拓扑/法线分析错误
            uints   remap;
            weldPoints(raw,data._diag * option._weldEpsilon,data._points,remap);
            if (data._points.size() < option._minVertices)
                return  fail("too few unique vertices");

            // 收集三角形索引
            uints   tris;
            bool    badIndex    =   false;
            for (const auto& pri : mesh.primitives())
            {
                if (pri == nullptr || pri->lod() != nullptr)
                    return  fail("unsupported primitive");
                if (pri->primitive() != PRI_TRIANGLES)
                    return  fail("not a triangle list");

                const   int     offset  =   pri->vertexOffset();
                auto    addIndex    =   [&](uint32 idx) -> bool
                {
                    const   long long   v   =   (long long)idx + (long long)offset;
                    if (v < 0 || v >= (long long)count)
                        return  false;
                    tris.push_back(remap[(size_t)v]);
                    return  true;
                };

                switch (pri->type())
                {
                case DRAW_ARRAY:
                    {
                        const   auto*   da  =   dynamic_cast<const FEDrawArray*>(pri.get());
                        if (da == nullptr)
                            return  fail("invalid draw array");
                        for (uint32 i = 0; i < da->count(); ++i)
                        {
                            if (!addIndex(da->start() + i))
                            {
                                badIndex    =   true;
                                break;
                            }
                        }
                    }
                    break;
                case DRAW_ELEMENT_UINT8:
                    {
                        const   auto*   de  =   dynamic_cast<const FEDrawElementUint8*>(pri.get());
                        if (de == nullptr)
                            return  fail("invalid draw element");
                        for (uint32 v : de->index())
                        {
                            if (!addIndex(v))
                            {
                                badIndex    =   true;
                                break;
                            }
                        }
                    }
                    break;
                case DRAW_ELEMENT_UINT16:
                    {
                        const   auto*   de  =   dynamic_cast<const FEDrawElementUint16*>(pri.get());
                        if (de == nullptr)
                            return  fail("invalid draw element");
                        for (uint32 v : de->index())
                        {
                            if (!addIndex(v))
                            {
                                badIndex    =   true;
                                break;
                            }
                        }
                    }
                    break;
                case DRAW_ELEMENT_UINT32:
                    {
                        const   auto*   de  =   dynamic_cast<const FEDrawElementUint32*>(pri.get());
                        if (de == nullptr)
                            return  fail("invalid draw element");
                        for (uint32 v : de->index())
                        {
                            if (!addIndex(v))
                            {
                                badIndex    =   true;
                                break;
                            }
                        }
                    }
                    break;
                default:
                    return  fail("unsupported draw type");
                }
                if (badIndex)
                    return  fail("index out of range");
            }

            // 过滤退化三角形并计算面积/法线
            const   double  areaEps =   1e-14 * data._diag * data._diag;
            for (size_t i = 0; i + 2 < tris.size(); i += 3)
            {
                const   uint32  ia  =   tris[i+0];
                const   uint32  ib  =   tris[i+1];
                const   uint32  ic  =   tris[i+2];
                if (ia == ib || ib == ic || ia == ic)
                    continue;
                const   real3   n   =   cross(data._points[ib] - data._points[ia],
                                              data._points[ic] - data._points[ia]);
                const   double  area    =   0.5 * length(n);
                if (area <= areaEps)
                    continue;
                data._indices.push_back(ia);
                data._indices.push_back(ib);
                data._indices.push_back(ic);
                data._triNormals.push_back(normalize(n));
                data._triAreas.push_back(area);
            }

            if (data._indices.size() / 3 < option._minTriangles)
                return  fail("too few triangles");

            data._centroid  =   real3(0,0,0);
            for (const auto& p : data._points)
                data._centroid  =   data._centroid + p;
            data._centroid  =   data._centroid / double(data._points.size());

            // 边邻接:统计开放边与最大二面角
            struct  EdgeInfo
            {
                uint32  _count  =   0;
                real3   _n0     =   real3(0,0,0);
            };
            using   EdgeInfos   =   std::unordered_map<uint64,EdgeInfo>;
            EdgeInfos   edges;
            const   uint32  triCount    =   uint32(data._triNormals.size());
            for (uint32 t = 0; t < triCount; ++t)
            {
                for (int k = 0; k < 3; ++k)
                {
                    const   uint32  a   =   data._indices[t*3 + k];
                    const   uint32  b   =   data._indices[t*3 + (k+1)%3];
                    const   uint32  lo  =   std::min(a,b);
                    const   uint32  hi  =   std::max(a,b);
                    const   uint64  key =   (uint64(lo) << 32) | uint64(hi);

                    EdgeInfo&   edge    =   edges[key];
                    ++edge._count;
                    if (edge._count == 1)
                    {
                        edge._n0    =   data._triNormals[t];
                    }
                    else if (edge._count == 2)
                    {
                        const   double  d   =   std::fabs(dot(edge._n0,data._triNormals[t]));
                        const   double  ang =   std::acos(std::min(1.0,d));
                        data._maxDihedral   =   std::max(data._maxDihedral,ang);
                    }
                }
            }
            for (const auto& item : edges)
            {
                if (item.second._count == 1)
                    ++data._openEdges;
            }
            return  true;
        }

        /// <summary>
        /// 类型判定
        /// </summary>

        /// <summary>
        /// 平面:所有顶点共面;输出平面内包围矩形
        /// </summary>
        bool    detectPlane(const MeshData& data,const FEPrimitiveOption& option,FEPrimitiveShape& out,double& residual)
        {
            if (data._points.size() < 3 || data._indices.empty())
                return  false;

            real3   center;
            double  eigVal[3];
            real3   eigVec[3];
            computePca(data._points,center,eigVal,eigVec);

            const   real3   n   =   eigVec[2];
            double  maxAbs  =   0.0;
            for (const auto& p : data._points)
                maxAbs  =   std::max(maxAbs,std::fabs(dot(p - center,n)));

            residual    =   maxAbs / data._diag;
            if (residual > option._tolerance)
                return  false;

            const   real3   u   =   eigVec[0];
            const   real3   v   =   eigVec[1];
            double  minU =  1e300, maxU = -1e300;
            double  minV =  1e300, maxV = -1e300;
            for (const auto& p : data._points)
            {
                const   double  uu  =   dot(p - center,u);
                const   double  vv  =   dot(p - center,v);
                minU    =   std::min(minU,uu);  maxU = std::max(maxU,uu);
                minV    =   std::min(minV,vv);  maxV = std::max(maxV,vv);
            }

            const   real3   w   =   normalize(cross(u,v));
            out._type       =   PT_PLANE;
            out._center     =   center + u*(0.5*(minU+maxU)) + v*(0.5*(minV+maxV));
            out._rotation   =   quatFromBasis(u,v,w);
            out._extents    =   real3(0.5*(maxU-minU),0.5*(maxV-minV),0.0);
            out._radius     =   0.0;
            out._topRadius  =   0.0;
            out._height     =   0.0;
            out._residual   =   residual;
            out._confidence =   clamp01(1.0 - residual / std::max(option._tolerance,1e-12));
            return  true;
        }

        /// <summary>
        /// 按法线方向聚类三角面(|dot| 视为同一轴向)
        /// </summary>
        void    clusterDirections(const MeshData& data,real3s& dirs,reals& areas,double cosTol)
        {
            dirs.clear();
            areas.clear();
            for (size_t i = 0; i < data._triNormals.size(); ++i)
            {
                const   real3&  n   =   data._triNormals[i];
                if (dot(n,n) == 0.0)
                    continue;
                bool    merged  =   false;
                for (size_t k = 0; k < dirs.size(); ++k)
                {
                    if (std::fabs(dot(dirs[k],n)) >= cosTol)
                    {
                        areas[k] += data._triAreas[i];
                        merged    = true;
                        break;
                    }
                }
                if (!merged)
                {
                    dirs.push_back(n);
                    areas.push_back(data._triAreas[i]);
                }
            }
        }

        /// <summary>
        /// 长方体:恰好 3 组正交法线 + 所有顶点落在 6 个面上
        /// </summary>
        bool    detectBox(const MeshData& data,const FEPrimitiveOption& option,FEPrimitiveShape& out,double& residual)
        {
            if (data._points.size() < 8 || data._triNormals.size() < 4)
                return  false;
            // 必须是封闭网格,否则缺面的盒壳也会通过"所有点落在 6 个面上"
            if (data._openEdges != 0)
                return  false;

            real3s  dirs;
            reals   areas;
            clusterDirections(data,dirs,areas,0.999);
            if (dirs.size() != 3)
                return  false;

            for (int i = 0; i < 3; ++i)
            {
                for (int j = i + 1; j < 3; ++j)
                {
                    if (std::fabs(dot(dirs[i],dirs[j])) > 1e-3)
                        return  false;
                }
            }

            const   real3   ax  =   normalize(dirs[0]);
            real3   tmp =   dirs[1] - ax * dot(dirs[1],ax);
            if (length(tmp) < 1e-6)
                return  false;
            const   real3   ay  =   normalize(tmp);
            const   real3   az  =   normalize(cross(ax,ay));
            if (std::fabs(dot(az,dirs[2])) < 0.999)
                return  false;

            double  mn[3]   =   {  1e300,1e300,1e300 };
            double  mx[3]   =   { -1e300,-1e300,-1e300 };
            for (const auto& p : data._points)
            {
                const   double  local[3]    =   { dot(p,ax),dot(p,ay),dot(p,az) };
                for (int k = 0; k < 3; ++k)
                {
                    mn[k]   =   std::min(mn[k],local[k]);
                    mx[k]   =   std::max(mx[k],local[k]);
                }
            }
            const   double  ext[3]  =   {   0.5*(mx[0]-mn[0]),
                                            0.5*(mx[1]-mn[1]),
                                            0.5*(mx[2]-mn[2]) };
            if (ext[0] <= 0.0 || ext[1] <= 0.0 || ext[2] <= 0.0)
                return  false;

            const   double  mid[3]  =   {   0.5*(mx[0]+mn[0]),
                                            0.5*(mx[1]+mn[1]),
                                            0.5*(mx[2]+mn[2]) };
            const   double  epsTol  =   option._tolerance * data._diag;
            double  maxOutside  =   0.0;
            double  maxInside   =   0.0;
            auto    accumulate  =   [&](const real3& p)
            {
                const   double  local[3]    =   { dot(p,ax),dot(p,ay),dot(p,az) };
                const   double  d[3]        =   {   ext[0] - std::fabs(local[0] - mid[0]),
                                                    ext[1] - std::fabs(local[1] - mid[1]),
                                                    ext[2] - std::fabs(local[2] - mid[2]) };
                for (int k = 0; k < 3; ++k)
                {
                    if (d[k] < 0.0)
                        maxOutside  =   std::max(maxOutside,-d[k]);
                }
                const   double  onFace  =   std::min(d[0],std::min(d[1],d[2]));
                maxInside   =   std::max(maxInside,onFace);
            };
            for (const auto& p : data._points)
                accumulate(p);

            // 顶点都落在包围盒表面还不够(多个分离盒子的角点也可能满足),
            // 必须要求每个三角面也贴在某个面上
            for (size_t t = 0; t < data._triNormals.size(); ++t)
            {
                const   real3   c   =   (   data._points[data._indices[t*3+0]]
                                        +   data._points[data._indices[t*3+1]]
                                        +   data._points[data._indices[t*3+2]] ) / 3.0;
                accumulate(c);
            }
            if (maxOutside > epsTol || maxInside > epsTol)
                return  false;

            residual    =   std::max(maxOutside,maxInside) / data._diag;

            out._type       =   PT_BOX;
            out._center     =   ax*mid[0] + ay*mid[1] + az*mid[2];
            out._rotation   =   quatFromBasis(ax,ay,az);
            out._extents    =   real3(ext[0],ext[1],ext[2]);
            out._radius     =   0.0;
            out._topRadius  =   0.0;
            out._height     =   2.0 * ext[2];
            out._residual   =   residual;
            out._confidence =   clamp01(1.0 - residual / std::max(option._tolerance,1e-12));
            return  true;
        }

        /// <summary>
        /// 最小二乘拟合球:2c·p + k = |p|²,k = R² - |c|²
        /// </summary>
        bool    fitSphere(const real3s& pts,real3& center,double& radius)
        {
            if (pts.size() < 4)
                return  false;
            double  a[4][4] =   {   {0,0,0,0},{0,0,0,0},{0,0,0,0},{0,0,0,0} };
            double  b[4]    =   {   0,0,0,0 };
            for (const auto& p : pts)
            {
                const   double  row[4]  =   { 2.0*p.x,2.0*p.y,2.0*p.z,1.0 };
                const   double  rhs     =   p.x*p.x + p.y*p.y + p.z*p.z;
                for (int i = 0; i < 4; ++i)
                {
                    for (int j = 0; j < 4; ++j)
                        a[i][j] +=  row[i] * row[j];
                    b[i]    +=  row[i] * rhs;
                }
            }
            double  sol[4];
            if (!solveLinear(a,b,4,sol))
                return  false;
            center  =   real3(sol[0]*0.5,sol[1]*0.5,sol[2]*0.5);
            const   double  rr  =   sol[3] + dot(center,center);
            if (!(rr > 0.0))
                return  false;
            radius  =   std::sqrt(rr);
            return  true;
        }

        /// <summary>
        /// 球体:所有顶点到球心等距
        /// </summary>
        bool    detectSphere(const MeshData& data,const FEPrimitiveOption& option,FEPrimitiveShape& out,double& residual)
        {
            if (data._points.size() < 8)
                return  false;
            // 球必须封闭;半球/缺球是开放网格
            if (data._openEdges != 0)
                return  false;
            // 正棱柱的所有顶点也可能等距于中心,必须排除带棱边的情况
            if (data._maxDihedral > kSphereMaxDihedral)
                return  false;

            real3   center;
            double  radius  =   0.0;
            if (!fitSphere(data._points,center,radius))
                return  false;
            if (!(radius > 0.0))
                return  false;

            double  maxDev  =   0.0;
            for (const auto& p : data._points)
                maxDev  =   std::max(maxDev,std::fabs(length(p - center) - radius));

            residual    =   maxDev / data._diag;
            if (residual > option._tolerance)
                return  false;

            out._type       =   PT_SPHERE;
            out._center     =   center;
            out._rotation   =   quatr(1,0,0,0);
            out._extents    =   real3(radius,radius,radius);
            out._radius     =   radius;
            out._topRadius  =   0.0;
            out._height     =   2.0 * radius;
            out._residual   =   residual;
            out._confidence =   clamp01(1.0 - residual / std::max(option._tolerance,1e-12));
            return  true;
        }

        /// <summary>
        /// 轴对称拟合结果:轴、两端半径、高与类型
        /// </summary>
        struct  AxisFit
        {
            real3           _center     =   real3(0,0,0);
            real3           _axis       =   real3(0,0,1);
            double          _r0         =   0.0;
            double          _r1         =   0.0;
            double          _height     =   0.0;
            double          _residual   =   1e300;
            FEPrimitiveType _type       =   PT_NONE;
        };

        /// <summary>
        /// 尝试把给定方向作为旋转轴,验证半径沿轴线性
        /// 侧面三角形(法线不平行于轴)的顶点必须落在 r(h) 上;端盖内部顶点允许 r < r(h)
        /// </summary>
        bool    tryAxis(const MeshData& data,const real3& dir,double tolerance,AxisFit& fit)
        {
            const   real3   axis    =   normalize(dir);
            if (dot(axis,axis) == 0.0)
                return  false;

            // 顶点沿轴坐标与径向距离
            double  hMin    =   1e300;
            double  hMax    =   -1e300;
            reals   hv(data._points.size());
            reals   rv(data._points.size());
            for (size_t i = 0; i < data._points.size(); ++i)
            {
                const   real3   rel =   data._points[i] - data._centroid;
                hv[i]   =   dot(rel,axis);
                rv[i]   =   length(rel - axis * hv[i]);
                hMin    =   std::min(hMin,hv[i]);
                hMax    =   std::max(hMax,hv[i]);
            }
            if (!(hMax - hMin > 0.0))
                return  false;

            // 侧面顶点:所在三角形法线不平行于轴
            std::vector<bool>   lateral(data._points.size(),false);
            uint32              lateralTris =   0;
            for (size_t t = 0; t < data._triNormals.size(); ++t)
            {
                if (std::fabs(dot(data._triNormals[t],axis)) >= 0.999)
                    continue;
                ++lateralTris;
                for (int k = 0; k < 3; ++k)
                    lateral[data._indices[t*3+k]] = true;
            }
            if (lateralTris == 0)
                return  false;

            // 线性拟合 r = alpha + beta * h(只用侧面顶点)
            double  n   =   0.0;
            double  sh  =   0.0, sr = 0.0, shh = 0.0, shr = 0.0;
            for (size_t i = 0; i < data._points.size(); ++i)
            {
                if (!lateral[i])
                    continue;
                n   +=  1.0;
                sh  +=  hv[i];
                sr  +=  rv[i];
                shh +=  hv[i]*hv[i];
                shr +=  hv[i]*rv[i];
            }
            if (n < 3.0)
                return  false;
            const   double  den =   n*shh - sh*sh;
            if (std::fabs(den) < 1e-12 * n * (shh + 1.0))
                return  false;
            const   double  beta    =   (n*shr - sh*sr) / den;
            const   double  alpha   =   (sr - beta*sh) / n;

            double  maxDev  =   0.0;
            for (size_t i = 0; i < data._points.size(); ++i)
            {
                if (!lateral[i])
                    continue;
                maxDev  =   std::max(maxDev,std::fabs(rv[i] - (alpha + beta*hv[i])));
            }
            if (maxDev > tolerance * data._diag)
                return  false;

            // 所有点(含端盖内部)不得超出半径轮廓
            for (size_t i = 0; i < data._points.size(); ++i)
            {
                const   double  r   =   alpha + beta*hv[i];
                if (r < -tolerance * data._diag)
                    return  false;
                if (rv[i] > r + tolerance * data._diag)
                    return  false;
            }

            // 侧面三角形形心也必须贴近理想曲面,排除"顶点在面上但表面凹陷"的伪圆柱
            for (size_t t = 0; t < data._triNormals.size(); ++t)
            {
                if (std::fabs(dot(data._triNormals[t],axis)) >= 0.999)
                    continue;
                const   real3   centroid    =   (   data._points[data._indices[t*3+0]]
                                                +   data._points[data._indices[t*3+1]]
                                                +   data._points[data._indices[t*3+2]] ) / 3.0;
                const   real3   rel =   centroid - data._centroid;
                const   double  hc  =   dot(rel,axis);
                const   double  rc  =   length(rel - axis*hc);
                const   double  hr  =   alpha + beta*hc;
                if (hr <= 0.0)
                    continue;
                if (rc < hr * (1.0 - kSurfaceChordTol) - tolerance * data._diag)
                    return  false;
                if (rc > hr + tolerance * data._diag)
                    return  false;
            }

            double  r0  =   alpha + beta*hMin;
            double  r1  =   alpha + beta*hMax;
            real3   outAxis =   axis;
            if (r1 > r0)
            {
                // 统一成"大半径 -> 小半径"
                std::swap(r0,r1);
                outAxis =   axis * -1.0;
            }
            const   double  rMax    =   std::max(r0,r1);
            if (rMax <= tolerance * data._diag)
                return  false;

            fit._axis       =   outAxis;
            fit._r0         =   r0;
            fit._r1         =   r1;
            fit._height     =   hMax - hMin;
            fit._residual   =   maxDev / data._diag;
            fit._center     =   data._centroid + axis * (0.5*(hMin+hMax));

            // 分类:圆锥(小端收缩到 0) / 圆柱(两端等半径) / 圆台
            const   double  classTol    =   1e-3 * rMax;
            if (r1 <= classTol || r0 <= classTol)
                fit._type   =   PT_CONE;
            else if (std::fabs(r1 - r0) <= classTol)
                fit._type   =   PT_CYLINDER;
            else
                fit._type   =   PT_FRUSTUM;
            return  true;
        }

        /// <summary>
        /// 轴对称体(圆柱/圆锥/圆台):轴必是 PCA 主方向之一,逐一验证
        /// </summary>
        bool    detectAxisymmetric(const MeshData& data,const FEPrimitiveOption& option,FEPrimitiveShape& out,double& residual)
        {
            if (data._points.size() < 8)
                return  false;
            // 轴对称体要求封闭,开放曲面容易退化成别的形状
            if (data._openEdges != 0)
                return  false;

            real3   center;
            double  eigVal[3];
            real3   eigVec[3];
            computePca(data._points,center,eigVal,eigVec);

            AxisFit best;
            for (int k = 0; k < 3; ++k)
            {
                AxisFit fit;
                if (!tryAxis(data,eigVec[k],option._tolerance,fit))
                    continue;
                if (fit._residual < best._residual)
                    best    =   fit;
            }
            if (best._type == PT_NONE)
                return  false;

            // 用轴构造正交基,+Z 为轴
            const   real3   z   =   best._axis;
            const   real3   helper  =   (std::fabs(z.y) < 0.9) ? real3(0,1,0) : real3(1,0,0);
            const   real3   x   =   normalize(cross(helper,z));
            const   real3   y   =   cross(z,x);

            residual    =   best._residual;

            out._type       =   best._type;
            out._center     =   best._center;
            out._rotation   =   quatFromBasis(x,y,z);
            out._extents    =   real3(best._r0,best._r0,best._height * 0.5);
            out._radius     =   best._r0;
            out._topRadius  =   best._r1;
            out._height     =   best._height;
            out._residual   =   residual;
            out._confidence =   clamp01(1.0 - residual / std::max(option._tolerance,1e-12));
            return  true;
        }

        /// <summary>
        /// 拟合一组点的平面;失败表示不共面
        /// </summary>
        bool    fitPlanePoints(const real3s& pts,double tol,real3& normal,double& offset)
        {
            if (pts.size() < 3)
                return  false;

            real3   center;
            double  eigVal[3];
            real3   eigVec[3];
            computePca(pts,center,eigVal,eigVec);
            normal  =   eigVec[2];

            double  maxDev  =   0.0;
            for (const auto& p : pts)
                maxDev  =   std::max(maxDev,std::fabs(dot(p - center,normal)));
            if (maxDev > tol)
                return  false;
            offset  =   dot(center,normal);
            return  true;
        }

        /// <summary>
        /// 在给定基下验证 4 个点恰好构成矩形;center 为矩形中心
        /// </summary>
        bool    rectFromFour(const real3s& pts,const real3& u,const real3& v,
                             const real3& normal,double offset,double tol,
                             real3& center,double& hu,double& hv,double& maxDev)
        {
            if (pts.size() != 4)
                return  false;

            double  uu[4],vv[4];
            double  mnU = 1e300, mxU = -1e300;
            double  mnV = 1e300, mxV = -1e300;
            for (int i = 0; i < 4; ++i)
            {
                uu[i]   =   dot(pts[i],u);
                vv[i]   =   dot(pts[i],v);
                mnU = std::min(mnU,uu[i]);  mxU = std::max(mxU,uu[i]);
                mnV = std::min(mnV,vv[i]);  mxV = std::max(mxV,vv[i]);
            }
            hu  =   0.5 * (mxU - mnU);
            hv  =   0.5 * (mxV - mnV);
            if (hu <= tol || hv <= tol)
                return  false;

            const   double  cu[4]   =   { mnU,mxU,mxU,mnU };
            const   double  cv[4]   =   { mnV,mnV,mxV,mxV };
            bool    used[4] =   { false,false,false,false };
            maxDev  =   0.0;
            for (int i = 0; i < 4; ++i)
            {
                int     best    =   -1;
                double  bestD   =   1e300;
                for (int k = 0; k < 4; ++k)
                {
                    const   double  du  =   uu[i] - cu[k];
                    const   double  dv  =   vv[i] - cv[k];
                    const   double  d   =   std::sqrt(du*du + dv*dv);
                    if (d < bestD)
                    {
                        bestD   =   d;
                        best    =   k;
                    }
                }
                if (best < 0 || bestD > tol || used[best])
                    return  false;
                used[best]  =   true;
                maxDev      =   std::max(maxDev,bestD);
            }

            center  =   u * (0.5*(mnU+mxU)) + v * (0.5*(mnV+mxV)) + normal * offset;
            return  true;
        }

        /// <summary>
        /// 取点集中最短的一条无向边作为矩形局部 X 轴
        /// </summary>
        bool    shortestEdgeDir(const real3s& pts,const real3& normal,double tol,real3& dir)
        {
            double  bestLen =   1e300;
            for (size_t i = 0; i < pts.size(); ++i)
            {
                for (size_t j = i + 1; j < pts.size(); ++j)
                {
                    const   real3   d   =   pts[j] - pts[i];
                    const   double  l   =   length(d);
                    if (l > tol && l < bestLen)
                    {
                        bestLen =   l;
                        dir     =   d;
                    }
                }
            }
            if (bestLen <= tol)
                return  false;
            dir =   normalize(dir - normal * dot(dir,normal));
            return  length(dir) > 0.9;
        }

        /// <summary>
        /// 绕轴按角度排序,用于底面/顶面顶点对应
        /// </summary>
        void    sortByAngle(real3s& pts,const real3& center,const real3& u,const real3& v)
        {
            std::sort(pts.begin(),pts.end(),[&](const real3& a,const real3& b)
            {
                const   double  aa  =   std::atan2(dot(a-center,v),dot(a-center,u));
                const   double  bb  =   std::atan2(dot(b-center,v),dot(b-center,u));
                return  aa < bb;
            });
        }

        /// <summary>
        /// 归一化角度到 [-pi,pi]
        /// </summary>
        double  wrapAngle(double a)
        {
            while (a > kPi)
                a   -=  2.0 * kPi;
            while (a < -kPi)
                a   +=  2.0 * kPi;
            return  a;
        }

        /// <summary>
        /// 用轴构造正交基
        /// </summary>
        void    axisFrame(const real3& z,real3& x,real3& y)
        {
            const   real3   helper  =   (std::fabs(z.y) < 0.9) ? real3(0,1,0) : real3(1,0,0);
            x   =   normalize(cross(helper,z));
            y   =   cross(z,x);
        }

        /// <summary>
        /// 环形点集的最大角度间隙,用于判断是否覆盖整圈
        /// </summary>
        double  maxAngularGap(const real3s& pts,const real3& center,const real3& u,const real3& v)
        {
            if (pts.size() < 2)
                return  2.0 * kPi;
            reals   ang;
            ang.reserve(pts.size());
            for (const auto& p : pts)
                ang.push_back(std::atan2(dot(p-center,v),dot(p-center,u)));
            std::sort(ang.begin(),ang.end());
            double  maxGap  =   ang[0] + 2.0 * kPi - ang.back();
            for (size_t i = 1; i < ang.size(); ++i)
                maxGap  =   std::max(maxGap,ang[i] - ang[i-1]);
            return  maxGap;
        }

        /// <summary>
        /// 矩形棱台:8 个焊接顶点、上下两个矩形、4 个梯形侧面
        /// </summary>
        bool    detectRectFrustum(const MeshData& data,const FEPrimitiveOption& option,FEPrimitiveShape& out,double& residual)
        {
            if (data._points.size() != 8 || data._openEdges != 0 || data._triNormals.size() != 12)
                return  false;

            const   double  eps =   option._tolerance * data._diag;
            if (!(eps > 0.0))
                return  false;

            real3s  cands;
            {
                real3   center;
                double  eigVal[3];
                real3   eigVec[3];
                computePca(data._points,center,eigVal,eigVec);
                for (int k = 0; k < 3; ++k)
                    cands.push_back(eigVec[k]);
            }
            {
                real3s  dirs;
                reals   areas;
                clusterDirections(data,dirs,areas,0.999);
                for (const real3& d : dirs)
                    cands.push_back(d);
            }

            bool                found   =   false;
            double              bestRes =   1e300;
            FEPrimitiveShape    best;

            for (const real3& dir : cands)
            {
                real3   axis    =   normalize(dir);
                if (dot(axis,axis) == 0.0)
                    continue;

                reals           h(data._points.size());
                double          hMin = 1e300, hMax = -1e300;
                for (size_t i = 0; i < data._points.size(); ++i)
                {
                    h[i]    =   dot(data._points[i] - data._centroid,axis);
                    hMin    =   std::min(hMin,h[i]);
                    hMax    =   std::max(hMax,h[i]);
                }
                if (hMax - hMin <= eps)
                    continue;

                const   double  mid =   0.5 * (hMin + hMax);
                real3s          bottom;
                real3s          top;
                for (size_t i = 0; i < data._points.size(); ++i)
                    (h[i] < mid ? bottom : top).push_back(data._points[i]);
                if (bottom.size() != 4 || top.size() != 4)
                    continue;

                real3           bn;
                double          boff    =   0.0;
                if (!fitPlanePoints(bottom,eps,bn,boff) || std::fabs(dot(bn,axis)) < 0.999)
                    continue;
                if (dot(bn,axis) < 0.0)
                    boff    =   -boff;

                real3   u;
                if (!shortestEdgeDir(bottom,axis,eps,u))
                    continue;
                real3   v   =   normalize(cross(axis,u));

                real3   bc;
                double  bhu = 0.0, bhv = 0.0, bdev = 0.0;
                if (!rectFromFour(bottom,u,v,axis,boff,eps,bc,bhu,bhv,bdev))
                    continue;

                real3           tn;
                double          toff    =   0.0;
                if (!fitPlanePoints(top,eps,tn,toff) || std::fabs(dot(tn,axis)) < 0.999)
                    continue;
                if (dot(tn,axis) < 0.0)
                    toff    =   -toff;

                real3   tc;
                double  thu = 0.0, thv = 0.0, tdev = 0.0;
                if (!rectFromFour(top,u,v,axis,toff,eps,tc,thu,thv,tdev))
                    continue;

                // 统一成"大端 -> 小端",与圆台/圆锥的轴约定一致
                if (bhu*bhv < thu*thv)
                {
                    std::swap(bc,tc);
                    std::swap(bhu,thu);
                    std::swap(bhv,thv);
                    axis    =   -axis;
                    v       =   normalize(cross(axis,u));
                    boff    =   dot(bc,axis);
                    toff    =   dot(tc,axis);
                }

                sortByAngle(bottom,bc,u,v);
                sortByAngle(top,tc,u,v);

                struct  Plane
                {
                    real3   _normal =   real3(0,0,0);
                    double  _offset =   0.0;
                };
                std::vector<Plane>  planes;
                planes.push_back({bn,boff});
                planes.push_back({tn,toff});

                bool    sideOk  =   true;
                for (int i = 0; i < 4 && sideOk; ++i)
                {
                    const   real3s  quad    =   {
                        bottom[size_t(i)],bottom[size_t((i+1)%4)],
                        top[size_t((i+1)%4)],top[size_t(i)]
                    };
                    real3   qn;
                    double  qoff    =   0.0;
                    if (!fitPlanePoints(quad,eps,qn,qoff))
                    {
                        sideOk  =   false;
                        break;
                    }
                    planes.push_back({qn,qoff});
                }
                if (!sideOk)
                    continue;

                // 端面必须是真实存在的、法线与轴平行的面;
                // 否则方台绕侧向轴也能凑出 6 个平面,导致参数歧义
                uint32  capBottom   =   0;
                uint32  capTop      =   0;
                for (size_t t = 0; t < data._triNormals.size(); ++t)
                {
                    if (std::fabs(dot(data._triNormals[t],axis)) < 0.999)
                        continue;
                    const   real3   c   =   (   data._points[data._indices[t*3+0]]
                                            +   data._points[data._indices[t*3+1]]
                                            +   data._points[data._indices[t*3+2]] ) / 3.0;
                    if (std::fabs(dot(c,axis) - boff) <= eps)
                        ++capBottom;
                    if (std::fabs(dot(c,axis) - toff) <= eps)
                        ++capTop;
                }
                if (capBottom == 0 || capTop == 0)
                    continue;

                double  maxDev  =   std::max(bdev,std::max(tdev,0.0));
                for (const auto& p : data._points)
                {
                    double  d   =   1e300;
                    for (const auto& pl : planes)
                        d   =   std::min(d,std::fabs(dot(p,pl._normal) - pl._offset));
                    maxDev  =   std::max(maxDev,d);
                }
                for (size_t t = 0; t < data._triNormals.size(); ++t)
                {
                    const   real3   c   =   (   data._points[data._indices[t*3+0]]
                                            +   data._points[data._indices[t*3+1]]
                                            +   data._points[data._indices[t*3+2]] ) / 3.0;
                    double  d   =   1e300;
                    for (const auto& pl : planes)
                        d   =   std::min(d,std::fabs(dot(c,pl._normal) - pl._offset));
                    maxDev  =   std::max(maxDev,d);
                }

                const   double  res =   maxDev / data._diag;
                if (res > option._tolerance || res >= bestRes)
                    continue;

                const   double  height  =   hMax - hMin;
                const   real3   off     =   tc - bc;

                best._type         =   PT_RECT_FRUSTUM;
                best._center       =   (bc + tc) * 0.5;
                best._rotation     =   quatFromBasis(u,v,axis);
                best._extents      =   real3(bhu,bhv,height*0.5);
                best._topExtents   =   real3(thu,thv,0.0);
                best._topOffset    =   u * dot(off,u) + v * dot(off,v);
                best._radius       =   0.0;
                best._topRadius    =   0.0;
                best._height       =   height;
                best._residual     =   res;
                best._confidence   =   clamp01(1.0 - res / std::max(option._tolerance,1e-12));

                bestRes =   res;
                found   =   true;
            }

            if (!found)
                return  false;

            residual    =   bestRes;
            out         =   best;
            return  true;
        }

        /// <summary>
        /// 矩形棱锥:5 个焊接顶点,1 个矩形底面 + 4 个三角侧面
        /// </summary>
        bool    detectPyramid(const MeshData& data,const FEPrimitiveOption& option,FEPrimitiveShape& out,double& residual)
        {
            if (data._points.size() != 5 || data._openEdges != 0 || data._triNormals.size() != 6)
                return  false;

            const   double  eps =   option._tolerance * data._diag;
            if (!(eps > 0.0))
                return  false;

            for (uint32 a = 0; a < 5; ++a)
            {
                std::vector<uint32> basIdx;
                real3s              base;
                for (uint32 i = 0; i < 5; ++i)
                {
                    if (i == a)
                        continue;
                    basIdx.push_back(i);
                    base.push_back(data._points[i]);
                }

                real3   normal;
                double  offset  =   0.0;
                if (!fitPlanePoints(base,eps,normal,offset))
                    continue;

                const   real3   apex    =   data._points[a];
                double          height  =   dot(apex,normal) - offset;
                if (std::fabs(height) <= eps)
                    continue;
                real3           axis    =   normal;
                if (height < 0.0)
                {
                    axis    =   -axis;
                    offset  =   -offset;
                    height  =   -height;
                }

                real3   u;
                if (!shortestEdgeDir(base,axis,eps,u))
                    continue;
                const   real3   v   =   normalize(cross(axis,u));

                real3   bc;
                double  hu = 0.0, hv = 0.0, bdev = 0.0;
                if (!rectFromFour(base,u,v,axis,offset,eps,bc,hu,hv,bdev))
                    continue;

                // 拓扑:4 个含顶点的三角形 + 2 个底面三角形
                uint32  apexTris  =   0;
                uint32  baseTris  =   0;
                bool    bad       =   false;
                for (size_t t = 0; t < data._triNormals.size() && !bad; ++t)
                {
                    const   uint32  ia  =   data._indices[t*3+0];
                    const   uint32  ib  =   data._indices[t*3+1];
                    const   uint32  ic  =   data._indices[t*3+2];
                    const   bool    hasA    =   (ia == a || ib == a || ic == a);
                    if (hasA)
                    {
                        ++apexTris;
                    }
                    else
                    {
                        ++baseTris;
                        for (uint32 idx : { ia,ib,ic })
                        {
                            if (std::fabs(dot(data._points[idx],axis) - offset) > eps)
                                bad =   true;
                        }
                    }
                }
                if (bad || apexTris != 4 || baseTris != 2)
                    continue;

                // 底面角点按角度排序,侧面三角形的底边必须落在矩形边界上
                reals   ang;
                for (uint32 idx : basIdx)
                    ang.push_back(std::atan2(dot(data._points[idx]-bc,v),dot(data._points[idx]-bc,u)));
                std::vector<size_t> order(basIdx.size());
                for (size_t i = 0; i < order.size(); ++i)
                    order[i]    =   i;
                std::sort(order.begin(),order.end(),[&](size_t x,size_t y) { return ang[x] < ang[y]; });

                for (size_t t = 0; t < data._triNormals.size() && !bad; ++t)
                {
                    const   uint32  ia  =   data._indices[t*3+0];
                    const   uint32  ib  =   data._indices[t*3+1];
                    const   uint32  ic  =   data._indices[t*3+2];
                    if (ia != a && ib != a && ic != a)
                        continue;

                    uint32  b0  =   0xFFFFFFFFu;
                    uint32  b1  =   0xFFFFFFFFu;
                    for (uint32 idx : { ia,ib,ic })
                    {
                        if (idx == a)
                            continue;
                        if (b0 == 0xFFFFFFFFu)
                            b0  =   idx;
                        else
                            b1  =   idx;
                    }

                    bool    onBoundary  =   false;
                    for (size_t k = 0; k < order.size(); ++k)
                    {
                        const   uint32  e0  =   basIdx[order[k]];
                        const   uint32  e1  =   basIdx[order[(k+1)%order.size()]];
                        if ((b0 == e0 && b1 == e1) || (b0 == e1 && b1 == e0))
                        {
                            onBoundary  =   true;
                            break;
                        }
                    }
                    if (!onBoundary)
                        bad =   true;
                }
                if (bad)
                    continue;

                const   real3   off =   apex - bc;
                out._type         =   PT_PYRAMID;
                out._center       =   bc + axis * (height * 0.5);
                out._rotation     =   quatFromBasis(u,v,axis);
                out._extents      =   real3(hu,hv,height*0.5);
                out._topExtents   =   real3(0);
                out._topOffset    =   u * dot(off,u) + v * dot(off,v);
                out._radius       =   0.0;
                out._topRadius    =   0.0;
                out._height       =   height;
                out._residual     =   bdev / data._diag;
                out._confidence   =   clamp01(1.0 - out._residual / std::max(option._tolerance,1e-12));
                residual          =   out._residual;
                return  true;
            }
            return  false;
        }

        /// <summary>
        /// 正棱柱:2n 个焊接顶点(3~6 边),上下全等正多边形 + n 个矩形侧面
        /// </summary>
        bool    detectPrism(const MeshData& data,const FEPrimitiveOption& option,FEPrimitiveShape& out,double& residual)
        {
            const   size_t  count   =   data._points.size();
            if (count < 6 || count > 12 || (count & 1) != 0 || data._openEdges != 0)
                return  false;
            const   uint32  sides   =   uint32(count / 2);
            if (sides < 3 || sides > 6)
                return  false;
            if (data._triNormals.size() != 2 * count - 4)
                return  false;

            const   double  eps =   option._tolerance * data._diag;
            if (!(eps > 0.0))
                return  false;

            real3s  cands;
            {
                real3   center;
                double  eigVal[3];
                real3   eigVec[3];
                computePca(data._points,center,eigVal,eigVec);
                for (int k = 0; k < 3; ++k)
                    cands.push_back(eigVec[k]);
            }
            {
                real3s  dirs;
                reals   areas;
                clusterDirections(data,dirs,areas,0.999);
                for (const real3& d : dirs)
                    cands.push_back(d);
            }

            for (const real3& dir : cands)
            {
                const   real3   axis    =   normalize(dir);
                if (dot(axis,axis) == 0.0)
                    continue;

                reals           h(count);
                double          hMin = 1e300, hMax = -1e300;
                for (size_t i = 0; i < count; ++i)
                {
                    h[i]    =   dot(data._points[i] - data._centroid,axis);
                    hMin    =   std::min(hMin,h[i]);
                    hMax    =   std::max(hMax,h[i]);
                }
                if (hMax - hMin <= eps)
                    continue;

                real3s  bottom;
                real3s  top;
                bool    bad =   false;
                for (size_t i = 0; i < count && !bad; ++i)
                {
                    if (std::fabs(h[i]-hMin) <= eps)
                        bottom.push_back(data._points[i]);
                    else if (std::fabs(h[i]-hMax) <= eps)
                        top.push_back(data._points[i]);
                    else
                        bad =   true;
                }
                if (bad || bottom.size() != sides || top.size() != sides)
                    continue;

                real3   bn;
                double  boff    =   0.0;
                real3   tn;
                double  toff    =   0.0;
                if (!fitPlanePoints(bottom,eps,bn,boff) || std::fabs(dot(bn,axis)) < 0.999)
                    continue;
                if (!fitPlanePoints(top,eps,tn,toff) || std::fabs(dot(tn,axis)) < 0.999)
                    continue;

                real3   x;
                real3   y;
                axisFrame(axis,x,y);

                real3   bc  =   real3(0,0,0);
                real3   tc  =   real3(0,0,0);
                for (const auto& p : bottom)
                    bc  =   bc + p;
                for (const auto& p : top)
                    tc  =   tc + p;
                bc  =   bc / double(bottom.size());
                tc  =   tc / double(top.size());

                if (std::fabs(dot(tc-bc,x)) > eps || std::fabs(dot(tc-bc,y)) > eps)
                    continue;

                const   double  step    =   2.0 * kPi / double(sides);
                const   double  angTol  =   std::max(1e-3,6.0*eps / std::max(data._diag,1e-12));

                auto    checkEnd    =   [&](const real3s& pts,const real3& center,double& radius)
                {
                    radius  =   0.0;
                    for (const auto& p : pts)
                        radius  +=  length(p - center - axis * dot(p-center,axis));
                    radius  /=  double(pts.size());
                    if (!(radius > eps))
                        return  false;

                    reals   ang;
                    for (const auto& p : pts)
                    {
                        const   real3   rel =   p - center;
                        const   double  rr  =   length(rel - axis * dot(rel,axis));
                        if (std::fabs(rr - radius) > eps)
                            return  false;
                        ang.push_back(std::atan2(dot(rel,y),dot(rel,x)));
                    }
                    std::sort(ang.begin(),ang.end());
                    for (size_t i = 1; i < ang.size(); ++i)
                    {
                        if (std::fabs((ang[i]-ang[i-1]) - step) > angTol)
                            return  false;
                    }
                    if (std::fabs((ang[0] + 2.0*kPi - ang.back()) - step) > angTol)
                        return  false;
                    return  true;
                };

                double  rb  =   0.0;
                double  rt  =   0.0;
                if (!checkEnd(bottom,bc,rb) || !checkEnd(top,tc,rt))
                    continue;
                if (std::fabs(rb - rt) > eps)
                    continue;

                sortByAngle(bottom,bc,x,y);
                sortByAngle(top,tc,x,y);

                bool    sideOk  =   true;
                double  sideDev =   0.0;
                for (uint32 i = 0; i < sides && sideOk; ++i)
                {
                    const   real3s  quad    =   {
                        bottom[i],bottom[(i+1)%sides],
                        top[(i+1)%sides],top[i]
                    };
                    real3   qn;
                    double  qoff    =   0.0;
                    if (!fitPlanePoints(quad,eps,qn,qoff))
                    {
                        sideOk  =   false;
                        break;
                    }
                    for (const auto& p : quad)
                        sideDev =   std::max(sideDev,std::fabs(dot(p,qn) - qoff));
                }
                if (!sideOk)
                    continue;

                const   double  height  =   hMax - hMin;
                const   double  res     =   sideDev / data._diag;

                out._type         =   PT_PRISM;
                out._center       =   (bc + tc) * 0.5;
                out._rotation     =   quatFromBasis(x,y,axis);
                out._extents      =   real3(rb,rb,height*0.5);
                out._topExtents   =   real3(0);
                out._topOffset    =   real3(0);
                out._radius       =   rb;
                out._topRadius    =   0.0;
                out._innerRadius  =   0.0;
                out._sides        =   sides;
                out._height       =   height;
                out._residual     =   res;
                out._confidence   =   clamp01(1.0 - res / std::max(option._tolerance,1e-12));
                residual          =   res;
                return  true;
            }
            return  false;
        }

        /// <summary>
        /// 圆管:内外两层同轴圆柱 + 环形端面
        /// </summary>
        bool    detectTube(const MeshData& data,const FEPrimitiveOption& option,FEPrimitiveShape& out,double& residual)
        {
            if (data._points.size() < 8 || data._openEdges != 0)
                return  false;

            const   double  eps =   option._tolerance * data._diag;
            if (!(eps > 0.0))
                return  false;

            real3s  cands;
            {
                real3   center;
                double  eigVal[3];
                real3   eigVec[3];
                computePca(data._points,center,eigVal,eigVec);
                for (int k = 0; k < 3; ++k)
                    cands.push_back(eigVec[k]);
            }
            {
                real3s  dirs;
                reals   areas;
                clusterDirections(data,dirs,areas,0.999);
                for (const real3& d : dirs)
                    cands.push_back(d);
            }

            for (const real3& dir : cands)
            {
                const   real3   axis    =   normalize(dir);
                if (dot(axis,axis) == 0.0)
                    continue;

                reals   hv(data._points.size());
                reals   rv(data._points.size());
                double  hMin = 1e300, hMax = -1e300;
                double  rMin = 1e300, rMax = -1e300;
                for (size_t i = 0; i < data._points.size(); ++i)
                {
                    const   real3   rel =   data._points[i] - data._centroid;
                    hv[i]   =   dot(rel,axis);
                    rv[i]   =   length(rel - axis * hv[i]);
                    hMin    =   std::min(hMin,hv[i]);
                    hMax    =   std::max(hMax,hv[i]);
                    rMin    =   std::min(rMin,rv[i]);
                    rMax    =   std::max(rMax,rv[i]);
                }
                if (hMax - hMin <= eps || rMax - rMin <= 4.0*eps)
                    continue;
                if (rMin <= 2.0*eps)
                    continue;

                bool            bad =   false;
                uint32          innerCount  =   0;
                uint32          outerCount  =   0;
                double          innerHMin   =   1e300;
                double          innerHMax   =   -1e300;
                double          outerHMin   =   1e300;
                double          outerHMax   =   -1e300;
                real3s          innerPts;
                real3s          outerPts;
                for (size_t i = 0; i < data._points.size() && !bad; ++i)
                {
                    const   double  dIn     =   std::fabs(rv[i]-rMin);
                    const   double  dOut    =   std::fabs(rv[i]-rMax);
                    if (std::min(dIn,dOut) > eps)
                    {
                        bad =   true;
                        break;
                    }
                    if (dIn <= dOut)
                    {
                        ++innerCount;
                        innerHMin = std::min(innerHMin,hv[i]);
                        innerHMax = std::max(innerHMax,hv[i]);
                        innerPts.push_back(data._points[i]);
                    }
                    else
                    {
                        ++outerCount;
                        outerHMin = std::min(outerHMin,hv[i]);
                        outerHMax = std::max(outerHMax,hv[i]);
                        outerPts.push_back(data._points[i]);
                    }
                }
                if (bad || innerCount < 3 || outerCount < 3)
                    continue;
                if (innerHMax - innerHMin < 0.9 * (hMax-hMin) ||
                    outerHMax - outerHMin < 0.9 * (hMax-hMin))
                    continue;

                real3   x;
                real3   y;
                axisFrame(axis,x,y);
                real3   center  =   data._centroid + axis * (0.5*(hMin+hMax));
                if (maxAngularGap(innerPts,center,x,y) > kPi ||
                    maxAngularGap(outerPts,center,x,y) > kPi)
                    continue;

                uint32  innerTris   =   0;
                uint32  outerTris   =   0;
                for (size_t t = 0; t < data._triNormals.size() && !bad; ++t)
                {
                    if (std::fabs(dot(data._triNormals[t],axis)) >= 0.999)
                        continue;
                    double  rm  =   0.0;
                    for (int k = 0; k < 3; ++k)
                        rm  +=  rv[data._indices[t*3+k]];
                    rm  /=  3.0;
                    if (std::fabs(rm-rMin) <= eps)
                        ++innerTris;
                    else if (std::fabs(rm-rMax) <= eps)
                        ++outerTris;
                    else
                        bad =   true;
                }
                if (bad || innerTris == 0 || outerTris == 0)
                    continue;

                out._type         =   PT_TUBE;
                out._center       =   center;
                out._rotation     =   quatFromBasis(x,y,axis);
                out._extents      =   real3(rMax,rMax,0.5*(hMax-hMin));
                out._topExtents   =   real3(0);
                out._topOffset    =   real3(0);
                out._radius       =   rMax;
                out._topRadius    =   0.0;
                out._innerRadius  =   rMin;
                out._sides        =   0;
                out._height       =   hMax - hMin;
                out._residual     =   0.0;
                out._confidence   =   1.0;
                residual          =   0.0;
                return  true;
            }
            return  false;
        }

        /// <summary>
        /// 球冠:球面 + 一个平面圆底
        /// </summary>
        bool    detectSphericalCap(const MeshData& data,const FEPrimitiveOption& option,FEPrimitiveShape& out,double& residual)
        {
            if (data._points.size() < 8 || data._openEdges != 0)
                return  false;

            const   double  eps =   option._tolerance * data._diag;
            if (!(eps > 0.0))
                return  false;

            real3s  dirs;
            reals   areas;
            clusterDirections(data,dirs,areas,0.999);

            bool    found   =   false;
            double  bestRes =   1e300;
            FEPrimitiveShape    best;

            for (const real3& dir : dirs)
            {
                const   real3   planeN  =   normalize(dir);
                real3s          basePts;
                for (size_t t = 0; t < data._triNormals.size(); ++t)
                {
                    if (std::fabs(dot(data._triNormals[t],planeN)) < 0.999)
                        continue;
                    for (int k = 0; k < 3; ++k)
                        basePts.push_back(data._points[data._indices[t*3+k]]);
                }
                if (basePts.size() < 3)
                    continue;

                real3   bn;
                double  boff    =   0.0;
                if (!fitPlanePoints(basePts,eps,bn,boff))
                    continue;

                real3   axis    =   bn;
                double  offset  =   boff;
                double  sMin    =   1e300;
                double  sMax    =   -1e300;
                for (const auto& p : data._points)
                {
                    const   double  s   =   dot(p,axis) - offset;
                    sMin    =   std::min(sMin,s);
                    sMax    =   std::max(sMax,s);
                }
                if (sMin < -eps && sMax > eps)
                    continue;
                if (sMax < -eps)
                {
                    axis    =   -axis;
                    offset  =   -offset;
                    std::swap(sMin,sMax);
                    sMin    =   -sMin;
                    sMax    =   -sMax;
                }
                if (sMin < -eps || sMax <= eps)
                    continue;

                real3   baseCenter  =   real3(0,0,0);
                for (const auto& p : basePts)
                    baseCenter  =   baseCenter + p;
                baseCenter  =   baseCenter / double(basePts.size());

                real3   x;
                real3   y;
                axisFrame(axis,x,y);

                double  baseRadius  =   0.0;
                for (const auto& p : data._points)
                {
                    const   double  s   =   dot(p,axis) - offset;
                    if (std::fabs(s) > eps)
                        continue;
                    const   real3   rel =   p - baseCenter;
                    baseRadius  =   std::max(baseRadius,length(rel - axis * dot(rel,axis)));
                }
                if (!(baseRadius > eps))
                    continue;

                real3s  rim;
                for (const auto& p : data._points)
                {
                    const   double  s   =   dot(p,axis) - offset;
                    if (std::fabs(s) > eps)
                        continue;
                    const   real3   rel =   p - baseCenter;
                    if (length(rel - axis * dot(rel,axis)) >= baseRadius - 2.0*eps)
                        rim.push_back(p);
                }
                if (rim.size() < 3 || maxAngularGap(rim,baseCenter,x,y) > kPi)
                    continue;

                const   double  height  =   sMax;
                const   double  radius  =   (baseRadius*baseRadius + height*height) / (2.0*height);
                if (!(radius > 0.0))
                    continue;

                // 球面必须有中间环;只有顶点+底圆时其实是圆锥/棱锥
                uint32  midDome =   0;
                for (const auto& p : data._points)
                {
                    const   double  s   =   dot(p,axis) - offset;
                    if (s > eps && s < 0.9*height)
                        ++midDome;
                }
                if (midDome < 3)
                    continue;

                const   real3   sphereCenter    =   baseCenter + axis * (height - radius);

                double  maxDev  =   0.0;
                for (const auto& p : data._points)
                {
                    const   double  s   =   dot(p,axis) - offset;
                    if (s < -eps)
                        continue;
                    const   double  dev =   std::fabs(length(p - sphereCenter) - radius);
                    // 底面内部点允许落在球内,只有球面上的点和底圆边缘需要严格贴合
                    if (s <= eps && length(p - baseCenter) < baseRadius - 2.0*eps)
                        continue;
                    maxDev  =   std::max(maxDev,dev);
                }

                const   double  res =   maxDev / data._diag;
                if (res > option._tolerance || res >= bestRes)
                    continue;

                best._type         =   PT_SPHERICAL_CAP;
                best._center       =   baseCenter + axis * (height * 0.5);
                best._rotation     =   quatFromBasis(x,y,axis);
                best._extents      =   real3(baseRadius,baseRadius,height*0.5);
                best._topExtents   =   real3(0);
                best._topOffset    =   real3(0);
                best._radius       =   radius;
                best._topRadius    =   0.0;
                best._innerRadius  =   0.0;
                best._baseRadius   =   baseRadius;
                best._sides        =   0;
                best._height       =   height;
                best._residual     =   res;
                best._confidence   =   clamp01(1.0 - res / std::max(option._tolerance,1e-12));

                bestRes =   res;
                found   =   true;
            }

            if (!found)
                return  false;

            residual    =   bestRes;
            out         =   best;
            return  true;
        }

        /// <summary>
        /// 节点遍历
        /// </summary>

        /// <summary>
        /// 节点指针列表
        /// </summary>
        using   NodePtrs    =   std::vector<FENode*>;
        /// <summary>
        /// 网格指针集合,用于去重
        /// </summary>
        using   MeshSet     =   std::unordered_set<FEMesh*>;

        /// <summary>
        /// 统计子树节点总数,用于一次性预分配
        /// </summary>
        size_t  countNodes(FENode* node)
        {
            if (node == nullptr)
                return  0;
            size_t  count   =   1;
            for (auto& child : node->children())
                count   +=  countNodes(child.get());
            return  count;
        }

        void    collectNodes(FENode* node,NodePtrs& nodes)
        {
            if (node == nullptr)
                return;
            nodes.emplace_back(node);
            for (auto& child : node->children())
                collectNodes(child.get(),nodes);
        }
    }

    bool    FEPrimitiveRecognizer::recognize(FEMesh& mesh,const FEPrimitiveOption& option,FEPrimitiveShape& shape,std::string* reason)
    {
        shape   =   FEPrimitiveShape();

        MeshData    data;
        if (!extractMeshData(mesh,option,data,reason))
            return  false;

        shape._vertices     =   uint32(data._points.size());
        shape._triangles    =   uint32(data._indices.size() / 3);

        double  residual    =   0.0;
        // 顺序不可调换:立方体/正方形会被球判定吃掉,平面会被盒子吃掉;
        // 棱柱必须先于轴对称,否则六棱柱会被当成圆柱;
        // 球冠必须先于球,否则带平底的球面会被球拒绝
        if (option._plane && detectPlane(data,option,shape,residual))
            return  true;
        if (option._box && detectBox(data,option,shape,residual))
            return  true;
        if (option._rectFrustum && detectRectFrustum(data,option,shape,residual))
            return  true;
        if (option._pyramid && detectPyramid(data,option,shape,residual))
            return  true;
        if (option._prism && detectPrism(data,option,shape,residual))
            return  true;
        if (option._tube && detectTube(data,option,shape,residual))
            return  true;
        if (option._sphericalCap && detectSphericalCap(data,option,shape,residual))
            return  true;
        if (option._sphere && detectSphere(data,option,shape,residual))
            return  true;
        if (option._axisymmetric && detectAxisymmetric(data,option,shape,residual))
            return  true;

        shape._type =   PT_NONE;
        if (reason != nullptr)
            *reason =   "not recognized as plane/box/rect-frustum/pyramid/prism/tube/spherical-cap/sphere/axisymmetric";
        return  false;
    }

    FEPrimitiveReportStats  FEPrimitiveRecognizer::report(Nodes& roots,const FEPrimitiveOption& option,bool logToConsole)
    {
        FEPrimitiveReportStats  stats;

        size_t  nodeCount   =   0;
        for (auto& root : roots)
            nodeCount   +=  countNodes(root.get());

        NodePtrs    nodes;
        nodes.reserve(nodeCount);
        for (auto& root : roots)
            collectNodes(root.get(),nodes);

        MeshSet seen;
        for (FENode* node : nodes)
        {
            FEMesh* mesh    =   node->mesh().get();
            if (mesh == nullptr || !seen.insert(mesh).second)
                continue;
            ++stats._meshes;

            FEPrimitiveShape    shape;
            std::string         reason;
            if (!recognize(*mesh,option,shape,&reason))
            {
                ++stats._unknown;
                continue;
            }
            switch (shape._type)
            {
            case PT_PLANE:      ++stats._plane;     break;
            case PT_BOX:        ++stats._box;       break;
            case PT_SPHERE:     ++stats._sphere;    break;
            case PT_CYLINDER:   ++stats._cylinder;  break;
            case PT_CONE:       ++stats._cone;      break;
            case PT_FRUSTUM:    ++stats._frustum;   break;
            case PT_PRISM:      ++stats._prism;     break;
            case PT_RECT_FRUSTUM:++stats._rectFrustum;break;
            case PT_PYRAMID:    ++stats._pyramid;   break;
            case PT_TUBE:       ++stats._tube;      break;
            case PT_SPHERICAL_CAP:++stats._sphericalCap;break;
            default:            ++stats._unknown;   break;
            }
            if (shape._residual > stats._maxResidual)
                stats._maxResidual  =   shape._residual;
        }

        if (logToConsole)
        {
            FEContext::instance().log().infor(
                "PrimitiveRecognition: meshes=%u plane=%u box=%u sphere=%u cylinder=%u cone=%u frustum=%u "
                "prism=%u rectFrustum=%u pyramid=%u tube=%u sphericalCap=%u unknown=%u maxResidual=%.3e",
                stats._meshes,stats._plane,stats._box,stats._sphere,stats._cylinder,
                stats._cone,stats._frustum,stats._prism,stats._rectFrustum,stats._pyramid,
                stats._tube,stats._sphericalCap,stats._unknown,double(stats._maxResidual));
        }
        return  stats;
    }
}
