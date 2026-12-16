#pragma     once

#include    "./FEParallel.h"
#include    "./FESparseIndices.h"
#include    "./FEUtils.h"
#include    "../include/FETArray.h"

namespace   FE
{

    /// <summary>
    /// 将向量归一化；若结果不是有限值则返回零向量。
    /// </summary>
    /// <param name="v">待归一化的向量</param>
    /// <returns>归一化后的向量，异常时为零向量</returns>
    inline vec3 SafeNormalize(vec3 v)
    {
        v = glm::normalize(v);
        return std::isfinite(v.x) ? v : vec3(0.0);
    }

    /// <summary>
    /// 由最小容差与包围盒尺度计算容差。
    /// </summary>
    /// <param name="minEpsilon">最小容差</param>
    /// <param name="bBox">包围盒</param>
    /// <returns>计算出的容差，非有限时返回 -1</returns>
    inline double MaxEpsilon(double minEpsilon, const Box& bBox)
    {
        double epsilon = std::max(minEpsilon, kPrecision * bBox.Scale());
        return std::isfinite(epsilon) ? epsilon : -1;
    }

    /// <summary>
    /// 返回同一三角形内循环的下一条半边索引。
    /// </summary>
    /// <param name="current">当前半边索引</param>
    /// <returns>下一条半边索引</returns>
    inline int NextHalfedge(int current)
    {
        ++current;
        if (current % 3 == 0)
            current -= 3;
        return current;
    }

    /// <summary>
    /// 由几何变换矩阵计算法线变换矩阵（逆转置）。
    /// </summary>
    /// <param name="transform">几何变换矩阵</param>
    /// <returns>法线变换矩阵</returns>
    inline mat3d NormalTransform(const mat3x4& transform)
    {
        return glm::inverse(glm::transpose(mat3d(transform)));
    }

    /// <summary>
    /// 通过使用法线最接近的轴对齐投影而不是沿法线的投影，来避免引入任何舍入误差。
    /// 计算出一个与坐标轴对齐的投影矩阵。它将三维法向量投影到一个二维平面上，平面是与法向量的主要分量垂直的。
    /// 具体来说，这段代码根据法向量的最大分量，选择与法向量垂直的平面，并生成相应的投影矩阵
    /// </summary>
    /// <param name="normal">要计算投影的法线向量</param>
    /// <returns>与法线主轴垂直的坐标轴对齐投影矩阵</returns>
    inline mat2x3 GetAxisAlignedProjection(vec3 normal)
    {
        vec3   absNormal = glm::abs(normal);
        double xyzMax;
        mat3x2 projection;
        if (absNormal.z > absNormal.x && absNormal.z > absNormal.y)
        {
            projection = mat3x2({1.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
            xyzMax     = normal.z;
        }
        else if (absNormal.y > absNormal.x)
        {
            projection = mat3x2({0.0, 0.0, 1.0}, {1.0, 0.0, 0.0});
            xyzMax     = normal.y;
        }
        else
        {
            projection = mat3x2({0.0, 1.0, 0.0}, {0.0, 0.0, 1.0});
            xyzMax     = normal.x;
        }
        if (xyzMax < 0)
            projection[0] *= -1.0;
        return glm::transpose(projection);
    }

    /// <summary>
    /// 计算点 v 在三角形 triPos 上的重心坐标，接近顶点、边或退化为点/线时做特殊处理。
    /// </summary>
    /// <param name="v">待求重心坐标的点</param>
    /// <param name="triPos">三角形的三个顶点位置</param>
    /// <param name="tolerance">容差</param>
    /// <returns>重心坐标 (u, v, w)</returns>
    inline vec3 GetBarycentric(const vec3& v, const mat3d& triPos, double tolerance)
    {
        const mat3d   edges(triPos[2] - triPos[1], triPos[0] - triPos[2], triPos[1] - triPos[0]);
        const vec3   d2(glm::dot(edges[0], edges[0]), glm::dot(edges[1], edges[1]), glm::dot(edges[2], edges[2]));
        const int    longSide = d2[0] > d2[1] && d2[0] > d2[2] ? 0
                                : d2[1] > d2[2]                ? 1
                                                               : 2;
        const vec3   crossP   = glm::cross(edges[0], edges[1]);
        const double area2    = glm::dot(crossP, crossP);
        const double tol2     = tolerance * tolerance;

        vec3 _uvw(0.0);
        for (const int i : {0, 1, 2})
        {
            const vec3 dv = v - triPos[i];
            if (glm::dot(dv, dv) < tol2)
            {
                // 若在顶点的容差范围内，则返回精确相等的结果。
                _uvw[i] = 1;
                return _uvw;
            }
        }

        if (d2[longSide] < tol2)
        { // 点
            return vec3(1, 0, 0);
        }
        else if (area2 > d2[longSide] * tol2)
        { // 三角形
            for (const int i : {0, 1, 2})
            {
                const int    j       = next3(i);
                const vec3   crossPv = glm::cross(edges[i], v - triPos[j]);
                const double area2v  = glm::dot(crossPv, crossPv);
                // 若在边的容差范围内，则返回精确相等的结果。
                _uvw[i] = area2v < d2[i] * tol2 ? 0 : glm::dot(crossPv, crossP);
            }
            _uvw /= (_uvw[0] + _uvw[1] + _uvw[2]);
            return _uvw;
        }
        else
        { // 线
            const int    nextV = next3(longSide);
            const double alpha = glm::dot(v - triPos[nextV], edges[longSide]) / d2[longSide];
            _uvw[longSide]     = 0;
            _uvw[nextV]        = 1 - alpha;
            const int lastV    = next3(nextV);
            _uvw[lastV]        = alpha;
            return _uvw;
        }
    }

    /// <summary>
    /// 半边数据结构的基本组成单元，用于存储和操作流形的拓扑关系。
    /// </summary>
    struct Halfedge
    {
        /// <summary>
        /// 起始顶点索引
        /// </summary>
        int _startVert;
        /// <summary>
        /// 结束顶点索引
        /// </summary>
        int _endVert;
        /// <summary>
        /// 配对（反向）半边索引
        /// </summary>
        int _pairedHalfedge;
        /// <summary>
        /// 判断该半边是否为正向（起点索引小于终点索引）。
        /// </summary>
        /// <returns>正向返回 true</returns>
        bool isForward() const
        {
            return _startVert < _endVert;
        }
        /// <summary>
        /// 先按起点、再按终点比较两条半边的大小，用于排序。
        /// </summary>
        /// <param name="other">另一条半边</param>
        /// <returns>本半边更小返回 true</returns>
        bool operator<(const Halfedge& other) const
        {
            return _startVert == other._startVert ? _endVert < other._endVert : _startVert < other._startVert;
        }
    };

    /// <summary>
    /// 细分后顶点的重心坐标，记录其所属三角形与 (u, v, w) 权重。
    /// </summary>
    struct Barycentric
    {
        /// <summary>
        /// 所属三角形索引
        /// </summary>
        int tri;
        /// <summary>
        /// 重心权重，第四分量通常为 1
        /// </summary>
        vec4 _uvw;
    };

    /// <summary>
    /// 三角形的来源引用，记录其所属网格实例、原始网格、原始三角形与面 ID。
    /// </summary>
    struct TriRef
    {
        /// <summary>
        /// 该三角形所属网格实例的唯一 ID。若两个三角形的 meshID 与 tri
        /// 都相同，则它们共面且来自同一个面。
        /// </summary>
        int meshID;
        /// <summary>
        /// 该三角形来源网格的 OriginalID。便于将 UV 坐标等属性重新应用到
        /// 输出网格上。
        /// </summary>
        int originalID;
        /// <summary>
        /// 通常是原始三角形的索引：Mesh.triVerts[tri]；由于它来自输入，
        /// 故原样传递。
        /// </summary>
        int tri;
        /// <summary>
        /// 面 ID 相同的三角形共面。
        /// </summary>
        int faceID;

        /// <summary>
        /// 判断两个三角形是否属于同一个面。
        /// </summary>
        /// <param name="other">另一个三角形引用</param>
        /// <returns>属于同一面返回 true</returns>
        bool SameFace(const TriRef& other) const
        {
            return meshID == other.meshID && faceID == other.faceID;
        }
    };

    /// <summary>
    /// 临时边结构，只存储正向边并引用生成它的半边。
    /// </summary>
    struct TmpEdge
    {
        /// <summary>
        /// 较小的顶点索引
        /// </summary>
        int _first;
        /// <summary>
        /// 较大的顶点索引
        /// </summary>
        int _second;
        /// <summary>
        /// 来源半边索引，负值表示该边来自反向半边
        /// </summary>
        int _halfedgeIdx;

        /// <summary>
        /// 默认构造一个空的临时边。
        /// </summary>
        TmpEdge()
        {
        }
        /// <summary>
        /// 由起点、终点与来源半边索引构造临时边，并保证 _first &lt;= _second。
        /// </summary>
        /// <param name="start">起点顶点索引</param>
        /// <param name="end">终点顶点索引</param>
        /// <param name="idx">来源半边索引</param>
        TmpEdge(int start, int end, int idx)
        {
            _first       = std::min(start, end);
            _second      = std::max(start, end);
            _halfedgeIdx = idx;
        }

        /// <summary>
        /// 先按 _first、再按 _second 比较两条临时边的大小，用于排序。
        /// </summary>
        /// <param name="other">另一条临时边</param>
        /// <returns>本边更小返回 true</returns>
        bool operator<(const TmpEdge& other) const
        {
            return _first == other._first ? _second < other._second : _first < other._first;
        }
    };

    using TmpEdgeView = FETArray<TmpEdge>;

    /// <summary>
    /// 由半边数组生成只含正向边的临时边数组，并校验方向一致性。
    /// </summary>
    /// <param name="halfedge">半边数组</param>
    /// <returns>临时边数组</returns>
    TmpEdgeView inline createTmpEdges(const FETArray<Halfedge>& halfedge)
    {
        TmpEdgeView edges(halfedge.size());
        for_each_n(autoPolicy(edges.size()), countAt(0), edges.size(),
                   [&edges, &halfedge](const int idx)
                   {
                       auto& half = halfedge[idx];
                       edges[idx] = TmpEdge(half._startVert, half._endVert, half.isForward() ? idx : -1);
                   });

        size_t numEdge = remove_if(edges.begin(), edges.end(), [](const TmpEdge& edge)
                                   { return edge._halfedgeIdx < 0; }) -
                         edges.begin();
        DEBUG_ASSERT(numEdge == halfedge.size() / 2, topologyErr, "Not oriented!");
        edges.resize(numEdge);
        return edges;
    }

    /// <summary>
    /// 将稀疏索引中的边编号替换为对应半边的索引。
    /// </summary>
    /// <remarks>模板参数 inverted 表示是否使用稀疏索引的反向列。</remarks>
    template<const bool inverted>
    struct ReindexEdge
    {
        /// <summary>
        /// 临时边数组
        /// </summary>
        FETArrayView<const TmpEdge> edges;
        /// <summary>
        /// 待更新的稀疏索引
        /// </summary>
        FESparseIndices& indices;

        /// <summary>
        /// 处理第 i 个稀疏索引项，将其边编号替换为半边索引。
        /// </summary>
        /// <param name="i">稀疏索引项下标</param>
        inline void operator()(size_t i)
        {
            int& edge = indices.get(i, inverted);
            edge      = edges[edge]._halfedgeIdx;
        }
    };
}

namespace   FE
{
    //using namespace FE;
    using HalfedgeView = FETArrayView<Halfedge>;
    using Vec4View     = FETArrayView<vec4>;
    /// <summary>
    /// 返回同一三角形内与给定半边方向相反的半边索引。
    /// </summary>
    /// <param name="halfedge">半边索引</param>
    /// <returns>反向半边索引</returns>
    inline int flipHalfedge(int halfedge)
    {
        const int tri  = halfedge / 3;
        const int vert = 2 - (halfedge - 3 * tri);
        return 3 * tri + vert;
    }

    /// <summary>
    /// 用法线变换矩阵对法线做变换并归一化。
    /// </summary>
    struct TransformNormals
    {
        /// <summary>
        /// 法线变换矩阵
        /// </summary>
        mat3d transform;

        /// <summary>
        /// 变换并归一化单个法线，若出现 NaN 则返回零向量。
        /// </summary>
        /// <param name="normal">输入法线</param>
        /// <returns>变换后的法线</returns>
        vec3 operator()(vec3 normal) const
        {
            normal = glm::normalize(transform * normal);
            if (std::isnan(normal.x))
                normal = vec3(0.0);
            return normal;
        }
    };

    /// <summary>
    /// 对半边切线做变换，可选择先翻转半边方向再读取原切线。
    /// </summary>
    struct TransformTangents
    {
        /// <summary>
        /// 输出的切线数组
        /// </summary>
        Vec4View _tangent;
        /// <summary>
        /// 输出数组的起始偏移
        /// </summary>
        const int _edgeOffset;
        /// <summary>
        /// 切线变换矩阵
        /// </summary>
        const mat3d _transform;
        /// <summary>
        /// 是否翻转半边方向
        /// </summary>
        const bool _invert;
        /// <summary>
        /// 原始切线数组
        /// </summary>
        FETArrayView<const vec4> _oldTangents;
        /// <summary>
        /// 半边数组
        /// </summary>
        FETArrayView<const Halfedge> _halfedge;

        /// <summary>
        /// 处理一个输出半边，写入变换后的切线。
        /// </summary>
        /// <param name="edgeOut">输出半边索引</param>
        void operator()(const int edgeOut)
        {
            const int edgeIn                = _invert ? _halfedge[flipHalfedge(edgeOut)]._pairedHalfedge : edgeOut;
            _tangent[edgeOut + _edgeOffset] = vec4(_transform * vec3(_oldTangents[edgeIn]), _oldTangents[edgeIn].w);
        }
    };

    /// <summary>
    /// 翻转指定三角形的绕向（交换半边顺序并更新配对关系）。
    /// </summary>
    struct FlipTris
    {
        /// <summary>
        /// 半边视图
        /// </summary>
        HalfedgeView _halfedgeView;

        /// <summary>
        /// 翻转指定三角形的绕向。
        /// </summary>
        /// <param name="tri">三角形索引</param>
        void operator()(const int tri)
        {
            std::swap(_halfedgeView[3 * tri], _halfedgeView[3 * tri + 2]);

            for (const int i : {0, 1, 2})
            {
                std::swap(_halfedgeView[3 * tri + i]._startVert, _halfedgeView[3 * tri + i]._endVert);
                _halfedgeView[3 * tri + i]._pairedHalfedge = flipHalfedge(_halfedgeView[3 * tri + i]._pairedHalfedge);
            }
        }
    };
}
