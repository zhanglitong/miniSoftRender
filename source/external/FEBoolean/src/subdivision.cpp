#include    "./impl.h"
#include    "./parallel.h"
#include    <mutex>

/// <summary>
/// manifold::ivec4 的哈希特化,使 ivec4 可作为 unordered_map 的键
/// </summary>
template<>
struct std::hash<manifold::ivec4>
{
    /// <summary>
    /// 计算 ivec4 四个分量哈希值的异或组合
    /// </summary>
    /// <param name="p">待哈希的四维整数向量</param>
    /// <returns>哈希值</returns>
    size_t operator()(const manifold::ivec4& p) const
    {
        return std::hash<int>()(p.x) ^ std::hash<int>()(p.y) ^ std::hash<int>()(p.z) ^ std::hash<int>()(p.w);
    }
};

namespace   manifold
{
    /// <summary>
    /// 一个三角形(或其细分出的四边形)的细分布局缓存
    /// </summary>
    /// <remarks>
    /// 该划分只依赖各条边的 division 数,是纯拓扑的,因此可按 division 数缓存并复用于相似三角形。
    /// 缓存项本身不含 _idx;_idx 仅在 getPartition 返回的副本中填充,记录输入顺序到排序后
    /// (唯一缓存)顺序的映射。_vertBary 为顶点重心坐标,_triVert 为细分后的三角形顶点索引。
    /// </remarks>
    class Partition
    {
    public:
        ivec4      _idx;
        ivec4      _sortedDivs;
        ArrayVec4  _vertBary;
        ArrayIVec3 _triVert;

        /// <summary>
        /// 内部新增顶点在 _vertBary 中的起始下标
        /// </summary>
        /// <returns>各边 division 数之和</returns>
        inline int interiorOffset() const
        {
            return _sortedDivs[0] + _sortedDivs[1] + _sortedDivs[2] + _sortedDivs[3];
        }

        /// <summary>
        /// 该细分布局中内部新增顶点的数量
        /// </summary>
        /// <returns>内部顶点个数</returns>
        inline int numInterior() const
        {
            return int(_vertBary.size() - interiorOffset());
        }

        /// <summary>
        /// 按各边的 division 数取得细分布局,并补上 _idx 映射
        /// </summary>
        /// <param name="divisions">四条边的 division 数;第 4 个分量为 0 时表示三角形</param>
        /// <returns>细分布局副本,其 _idx 记录输入顺序到排序后顺序的映射</returns>
        /// <remarks>
        /// 先规范化各边顺序以便共用缓存:三角形按降序排序,四边形旋转到最小的角作为起点,
        /// 背向(镜像)四边形使用独立缓存键。若 divisions[0] 为 0,说明是四边形背向的一侧,
        /// 直接返回空布局。
        /// </remarks>
        static Partition getPartition(ivec4 divisions)
        {
            if (divisions[0] == 0)
                return Partition(); // 跳过四边形的背向一侧

            ivec4 sortedDiv = divisions;
            ivec4 triIdx    = {0, 1, 2, 3};
            if (divisions[3] == 0)
            { // 三角形
                if (sortedDiv[2] > sortedDiv[1])
                {
                    std::swap(sortedDiv[2], sortedDiv[1]);
                    std::swap(triIdx[2], triIdx[1]);
                }
                if (sortedDiv[1] > sortedDiv[0])
                {
                    std::swap(sortedDiv[1], sortedDiv[0]);
                    std::swap(triIdx[1], triIdx[0]);
                    if (sortedDiv[2] > sortedDiv[1])
                    {
                        std::swap(sortedDiv[2], sortedDiv[1]);
                        std::swap(triIdx[2], triIdx[1]);
                    }
                }
            }
            else
            { // 四边形
                int minIdx = 0;
                int min    = divisions[minIdx];
                int next   = divisions[1];
                for (const int i : {1, 2, 3})
                {
                    const int n = divisions[(i + 1) % 4];
                    if (divisions[i] < min || (divisions[i] == min && n < next))
                    {
                        minIdx = i;
                        min    = divisions[i];
                        next   = n;
                    }
                }
                // 为简单起见,背向(镜像)的四边形目前使用
                // 独立的缓存键,因此四边形在重新索引时
                // 不需要做反转处理。
                ivec4 tmp = sortedDiv;
                for (const int i : {0, 1, 2, 3})
                {
                    triIdx[i]    = (i + minIdx) % 4;
                    sortedDiv[i] = tmp[triIdx[i]];
                }
            }

            Partition partition = GetCachedPartition(sortedDiv);
            partition._idx      = triIdx;

            return partition;
        }

        /// <summary>
        /// 把缓存的拓扑布局映射到实际网格顶点索引上,得到细分后的三角形
        /// </summary>
        /// <param name="triVerts">四个角点的全局顶点索引;第 4 个为 -1 表示三角形</param>
        /// <param name="edgeOffsets">四条边新增顶点在全局顶点数组中的起始下标</param>
        /// <param name="edgeFwd">四条边的新增顶点是否沿边正向排列</param>
        /// <param name="interiorOffset">本三角形内部新增顶点的全局起始下标</param>
        /// <returns>细分后每个三角形的三个顶点索引</returns>
        /// <remarks>
        /// 边上的顶点按 _sortedDivs 和 _idx 重新排序(必要时反转边的方向并对调前两个输出角),
        /// 内部顶点使用连续编号填充。
        /// </remarks>
        ArrayIVec3 Reindex(ivec4 triVerts, ivec4 edgeOffsets, bvec4 edgeFwd, int interiorOffset) const
        {
            ArrayInt newVerts;
            newVerts.reserve(_vertBary.size());
            ivec4 triIdx = _idx;
            ivec4 outTri = {0, 1, 2, 3};
            if (triVerts[3] < 0 && _idx[1] != next3(_idx[0]))
            {
                triIdx  = {_idx[2], _idx[0], _idx[1], _idx[3]};
                edgeFwd = glm::not_(edgeFwd);
                std::swap(outTri[0], outTri[1]);
            }
            for (const int i : {0, 1, 2, 3})
            {
                if (triVerts[triIdx[i]] >= 0)
                    newVerts.push_back(triVerts[triIdx[i]]);
            }
            for (const int i : {0, 1, 2, 3})
            {
                int n      = _sortedDivs[i] - 1;
                int offset = edgeOffsets[_idx[i]] + (edgeFwd[_idx[i]] ? 0 : n - 1);
                for (int j = 0; j < n; ++j)
                {
                    newVerts.push_back(offset);
                    offset += edgeFwd[_idx[i]] ? 1 : -1;
                }
            }
            int    offset = interiorOffset - (int)newVerts.size();
            size_t old    = newVerts.size();
            newVerts.resize(_vertBary.size());
            std::iota(newVerts.begin() + old, newVerts.end(), old + offset);

            size_t     numTri = _triVert.size();
            ArrayIVec3 newTriVert(numTri);
            for_each_n(autoPolicy(numTri), countAt(0), numTri,
                       [&newTriVert, &outTri, &newVerts, this](const int tri)
                       {
                           for (const int j : {0, 1, 2})
                           {
                               newTriVert[tri][outTri[j]] = newVerts[_triVert[tri][j]];
                           }
                       });
            return newTriVert;
        }

    private:
        static inline auto cacheLock = std::mutex();
        static inline auto cache =
            std::unordered_map<ivec4, std::unique_ptr<Partition>>();

        /// <summary>
        /// 取出或生成给定 division 数对应的细分布局,并写入全局缓存
        /// </summary>
        /// <param name="n">排序后的 division 数,三角形须满足 n[0] 不小于 n[1] 不小于 n[2] 且 n[2] 大于 0;第 4 个分量为 0 表示三角形</param>
        /// <returns>对应的细分布局(不含 _idx)</returns>
        /// <remarks>
        /// 该三角化是纯拓扑的,只依赖三条边的 division 数,因此可缓存并复用于相似三角形;
        /// 最终曲面形状由切线和新顶点的重心坐标决定。第 4 个分量大于 0 时按四边形处理。
        /// </remarks>
        static Partition GetCachedPartition(ivec4 n)
        {
            {
                auto lockGuard = std::lock_guard<std::mutex>(cacheLock);
                auto cached    = cache.find(n);
                if (cached != cache.end())
                {
                    return *cached->second;
                }
            }
            Partition partition;
            partition._sortedDivs = n;
            if (n[3] > 0)
            {
                // 四边形
                partition._vertBary.push_back({1, 0, 0, 0});
                partition._vertBary.push_back({0, 1, 0, 0});
                partition._vertBary.push_back({0, 0, 1, 0});
                partition._vertBary.push_back({0, 0, 0, 1});
                ivec4 edgeOffsets;
                edgeOffsets[0] = 4;
                for (const int i : {0, 1, 2, 3})
                {
                    if (i > 0)
                    {
                        edgeOffsets[i] = edgeOffsets[i - 1] + n[i - 1] - 1;
                    }
                    const vec4 nextBary = partition._vertBary[(i + 1) % 4];
                    for (int j = 1; j < n[i]; ++j)
                    {
                        partition._vertBary.push_back(glm::mix(partition._vertBary[i], nextBary, (double)j / n[i]));
                    }
                }
                PartitionQuad(partition._triVert, partition._vertBary, {0, 1, 2, 3},
                              edgeOffsets, n - 1, {true, true, true, true});
            }
            else
            { // 三角形
                partition._vertBary.push_back({1, 0, 0, 0});
                partition._vertBary.push_back({0, 1, 0, 0});
                partition._vertBary.push_back({0, 0, 1, 0});
                for (const int i : {0, 1, 2})
                {
                    const vec4 nextBary = partition._vertBary[(i + 1) % 3];
                    for (int j = 1; j < n[i]; ++j)
                    {
                        partition._vertBary.push_back(glm::mix(partition._vertBary[i], nextBary, (double)j / n[i]));
                    }
                }
                ivec3 edgeOffsets = {3, 3 + n[0] - 1, 3 + n[0] - 1 + n[1] - 1};

                const double f = n[2] * n[2] + n[0] * n[0];
                if (n[1] == 1)
                {
                    if (n[0] == 1)
                    {
                        partition._triVert.push_back({0, 1, 2});
                    }
                    else
                    {
                        PartitionFan(partition._triVert, {0, 1, 2}, n[0] - 1, edgeOffsets[0]);
                    }
                }
                else if (n[1] * n[1] > f - std::sqrt(2.0) * n[0] * n[2])
                { // 近似锐角
                    partition._triVert.push_back({edgeOffsets[1] - 1, 1, edgeOffsets[1]});
                    PartitionQuad(partition._triVert, partition._vertBary,
                                  {edgeOffsets[1] - 1, edgeOffsets[1], 2, 0},
                                  {-1, edgeOffsets[1] + 1, edgeOffsets[2], edgeOffsets[0]},
                                  {0, n[1] - 2, n[2] - 1, n[0] - 2},
                                  {true, true, true, true});
                }
                else
                { // 钝角 -> 拆分成两个锐角
                    // n[0] 边在 n[2] 边下方的部分
                    int ns = std::min(n[0] - 2, (int)std::round((f - n[1] * n[1]) / (2 * n[0])));
                    // 相对 n[0] 的高度:nh <= n[2]
                    int nh = std::max(1, (int)std::round(std::sqrt(n[2] * n[2] - ns * ns)));

                    int  hOffset    = (int)partition._vertBary.size();
                    vec4 middleBary = partition._vertBary[edgeOffsets[0] + ns - 1];
                    for (int j = 1; j < nh; ++j)
                    {
                        partition._vertBary.push_back(glm::mix(partition._vertBary[2], middleBary, (double)j / nh));
                    }

                    partition._triVert.push_back({edgeOffsets[1] - 1, 1, edgeOffsets[1]});
                    PartitionQuad(
                        partition._triVert, partition._vertBary, {edgeOffsets[1] - 1, edgeOffsets[1], 2, edgeOffsets[0] + ns - 1}, {-1, edgeOffsets[1] + 1, hOffset, edgeOffsets[0] + ns}, {0, n[1] - 2, nh - 1, n[0] - ns - 2}, {true, true, true, true});

                    if (n[2] == 1)
                    {
                        PartitionFan(partition._triVert, {0, edgeOffsets[0] + ns - 1, 2}, ns - 1, edgeOffsets[0]);
                    }
                    else
                    {
                        if (ns == 1)
                        {
                            partition._triVert.push_back({hOffset, 2, edgeOffsets[2]});
                            PartitionQuad(partition._triVert, partition._vertBary,
                                          {hOffset, edgeOffsets[2], 0, edgeOffsets[0]},
                                          {-1, edgeOffsets[2] + 1, -1, hOffset + nh - 2},
                                          {0, n[2] - 2, ns - 1, nh - 2},
                                          {true, true, true, false});
                        }
                        else
                        {
                            partition._triVert.push_back({hOffset - 1, 0, edgeOffsets[0]});

                            PartitionQuad(partition._triVert, partition._vertBary, {hOffset - 1, edgeOffsets[0], edgeOffsets[0] + ns - 1, 2}, {-1, edgeOffsets[0] + 1, hOffset + nh - 2, edgeOffsets[2]}, {0, ns - 2, nh - 1, n[2] - 2}, {true, true, false, true});
                        }
                    }
                }
            }

            auto lockGuard = std::lock_guard<std::mutex>(cacheLock);
            cache.insert({n, std::make_unique<Partition>(partition)});
            return partition;
        }

        /// <summary>
        /// 生成扇形三角化:仅边 0 上有新增顶点,三角形以角点 2 为中心呈扇形展开
        /// </summary>
        /// <param name="triVert">输出的三角形顶点索引数组,追加写入</param>
        /// <param name="cornerVerts">三个角点的顶点索引</param>
        /// <param name="added">边 0 上新增的顶点数</param>
        /// <param name="edgeOffset">边 0 上新增顶点的起始索引</param>
        static void PartitionFan(ArrayIVec3& triVert, ivec3 cornerVerts, int added, int edgeOffset)
        {
            int last = cornerVerts[0];
            for (int i = 0; i < added; ++i)
            {
                const int next = edgeOffset + i;
                triVert.push_back({last, next, cornerVerts[2]});
                last = next;
            }
            triVert.push_back({last, cornerVerts[1], cornerVerts[2]});
        }

        /// <summary>
        /// 把四边形区域递归切分为三角形,用于四边形细分或三角形边数不均衡时的内部三角化
        /// </summary>
        /// <param name="triVert">输出的三角形顶点索引数组,追加写入</param>
        /// <param name="vertBary">顶点重心坐标数组,新增的内部顶点会追加写入</param>
        /// <param name="cornerVerts">四边形四个角点的顶点索引</param>
        /// <param name="edgeOffsets">四条边新增顶点的起始索引</param>
        /// <param name="edgeAdded">四条边上新增顶点的个数</param>
        /// <param name="edgeFwd">四条边的新增顶点是否沿边正向排列</param>
        /// <remarks>
        /// 划分结果平行于第一条边;若存在两条连续边的 edgeAdded 均为 0,则改为执行终止性三角化。
        /// </remarks>
        static void PartitionQuad(ArrayIVec3& triVert, ArrayVec4& vertBary, ivec4 cornerVerts, ivec4 edgeOffsets, ivec4 edgeAdded, bvec4 edgeFwd)
        {
            auto GetEdgeVert = [&](int edge, int idx)
            {
                return edgeOffsets[edge] + (edgeFwd[edge] ? 1 : -1) * idx;
            };

            DEBUG_ASSERT(glm::all(glm::greaterThanEqual(edgeAdded, ivec4(0))), logicErr, "negative divisions!");

            int corner  = -1;
            int last0   = 3;
            int maxEdge = -1;
            for (const int i : {0, 1, 2, 3})
            {
                if (corner == -1 && edgeAdded[i] == 0 && edgeAdded[last0] == 0)
                {
                    corner = i;
                }
                if (edgeAdded[i] > 0)
                {
                    maxEdge = maxEdge == -1 ? i : -2;
                }
                last0 = i;
            }
            if (corner >= 0)
            { // 终止
                if (maxEdge >= 0)
                {
                    ivec4 edge   = (ivec4(0, 1, 2, 3) + maxEdge) % 4;
                    int   middle = edgeAdded[maxEdge] / 2;
                    triVert.push_back({cornerVerts[edge[2]], cornerVerts[edge[3]], GetEdgeVert(maxEdge, middle)});
                    int last = cornerVerts[edge[0]];
                    for (int i = 0; i <= middle; ++i)
                    {
                        int next = GetEdgeVert(maxEdge, i);
                        triVert.push_back({cornerVerts[edge[3]], last, next});
                        last = next;
                    }
                    last = cornerVerts[edge[1]];
                    for (int i = edgeAdded[maxEdge] - 1; i >= middle; --i)
                    {
                        int next = GetEdgeVert(maxEdge, i);
                        triVert.push_back({cornerVerts[edge[2]], next, last});
                        last = next;
                    }
                }
                else
                {
                    int sideVert = cornerVerts[0]; // 初值不会被使用
                    for (int j : {1, 2})
                    {
                        int side = (corner + j) % 4;
                        if (j == 2 && edgeAdded[side] > 0)
                        {
                            triVert.push_back({cornerVerts[side], GetEdgeVert(side, 0), sideVert});
                        }
                        else
                        {
                            sideVert = cornerVerts[side];
                        }
                        for (int i = 0; i < edgeAdded[side]; ++i)
                        {
                            int nextVert = GetEdgeVert(side, i);
                            triVert.push_back({cornerVerts[corner], sideVert, nextVert});
                            sideVert = nextVert;
                        }
                        if (j == 2 || edgeAdded[side] == 0)
                        {
                            triVert.push_back({cornerVerts[corner], sideVert, cornerVerts[(corner + j + 1) % 4]});
                        }
                    }
                }
                return;
            }
            // 递归划分
            int   partitions     = 1 + std::min(edgeAdded[1], edgeAdded[3]);
            ivec4 newCornerVerts = {cornerVerts[1], -1, -1, cornerVerts[0]};
            ivec4 newEdgeOffsets = {edgeOffsets[1], -1, GetEdgeVert(3, edgeAdded[3] + 1), edgeOffsets[0]};
            ivec4 newEdgeAdded   = {0, -1, 0, edgeAdded[0]};
            bvec4 newEdgeFwd     = {edgeFwd[1], true, edgeFwd[3], edgeFwd[0]};

            for (int i = 1; i < partitions; ++i)
            {
                const int cornerOffset1 = (edgeAdded[1] * i) / partitions;
                const int cornerOffset3 = edgeAdded[3] - 1 - (edgeAdded[3] * i) / partitions;
                const int nextOffset1   = GetEdgeVert(1, cornerOffset1 + 1);
                const int nextOffset3   = GetEdgeVert(3, cornerOffset3 + 1);
                const int added         = (int)std::round(glm::mix((double)edgeAdded[0], (double)edgeAdded[2], (double)i / partitions));

                newCornerVerts[1] = GetEdgeVert(1, cornerOffset1);
                newCornerVerts[2] = GetEdgeVert(3, cornerOffset3);
                newEdgeAdded[0]   = std::abs(nextOffset1 - newEdgeOffsets[0]) - 1;
                newEdgeAdded[1]   = added;
                newEdgeAdded[2]   = std::abs(nextOffset3 - newEdgeOffsets[2]) - 1;
                newEdgeOffsets[1] = (int)vertBary.size();
                newEdgeOffsets[2] = nextOffset3;

                for (int j = 0; j < added; ++j)
                {
                    vertBary.push_back(glm::mix(vertBary[newCornerVerts[1]], vertBary[newCornerVerts[2]], (j + 1.0) / (added + 1.0)));
                }

                PartitionQuad(triVert, vertBary, newCornerVerts, newEdgeOffsets, newEdgeAdded, newEdgeFwd);

                newCornerVerts[0] = newCornerVerts[1];
                newCornerVerts[3] = newCornerVerts[2];
                newEdgeAdded[3]   = newEdgeAdded[1];
                newEdgeOffsets[0] = nextOffset1;
                newEdgeOffsets[3] = newEdgeOffsets[1] + newEdgeAdded[1] - 1;
                newEdgeFwd[3]     = false;
            }

            newCornerVerts[1] = cornerVerts[2];
            newCornerVerts[2] = cornerVerts[3];
            newEdgeOffsets[1] = edgeOffsets[2];
            newEdgeAdded[0]   = edgeAdded[1] - std::abs(newEdgeOffsets[0] - edgeOffsets[1]);
            newEdgeAdded[1]   = edgeAdded[2];
            newEdgeAdded[2]   = std::abs(newEdgeOffsets[2] - edgeOffsets[3]) - 1;
            newEdgeOffsets[2] = edgeOffsets[3];
            newEdgeFwd[1]     = edgeFwd[2];

            PartitionQuad(triVert, vertBary, newCornerVerts, newEdgeOffsets, newEdgeAdded, newEdgeFwd);
        }
    };

    /// <summary>
    /// 若该三角形属于四边形,则返回与四边形另一侧相连的
    /// 三角形边索引(0-2);否则返回 -1。
    /// </summary>
    int Manifold::Impl::GetNeighbor(int tri) const
    {
        int neighbor = -1;
        for (const int i : {0, 1, 2})
        {
            if (IsMarkedInsideQuad(3 * tri + i))
            {
                neighbor = neighbor == -1 ? i : -2;
            }
        }
        return neighbor;
    }

    /// <summary>
    /// 对于给定的三角形索引,返回该三角形的三条半边索引,
    /// 并令 _halfedges[3] = -1;若该三角形属于某个四边形,
    /// 则返回该四边形的四条半边索引。若该三角形属于四边形
    /// 且不是两个三角形索引中较小的那个,则全部返回 -1。
    /// </summary>
    ivec4 Manifold::Impl::GetHalfedges(int tri) const
    {
        ivec4 _halfedges(-1);
        for (const int i : {0, 1, 2})
        {
            _halfedges[i] = 3 * tri + i;
        }
        const int neighbor = GetNeighbor(tri);
        if (neighbor >= 0)
        { // 四边形
            const int pair = _halfedge[3 * tri + neighbor]._pairedHalfedge;
            if (pair / 3 < tri)
            {
                return ivec4(-1); // 只处理较小的三角形索引
            }
            // 这里的顺序很重要,它能让小四边形保持最初的拆分方式,
            // 否则可能产生 4-流形边。
            _halfedges[2] = NextHalfedge(_halfedges[neighbor]);
            _halfedges[3] = NextHalfedge(_halfedges[2]);
            _halfedges[0] = NextHalfedge(pair);
            _halfedges[1] = NextHalfedge(_halfedges[0]);
        }
        return _halfedges;
    }

    /// <summary>
    /// 返回 BaryIndices,其中给出三角形以及索引(0-3),使得
    /// GetHalfedges(val.tri)[val.start4] 指回这条半边,
    /// 而 val.end4 指向下一条半边。本函数同时处理三角形和
    /// 四边形。若该边是四边形的内部,则返回 {-1, -1, -1}。
    /// </summary>
    Manifold::Impl::BaryIndices Manifold::Impl::GetIndices(int halfedge) const
    {
        int tri      = halfedge / 3;
        int idx      = halfedge % 3;
        int neighbor = GetNeighbor(tri);
        if (idx == neighbor)
        {
            return {-1, -1, -1};
        }

        if (neighbor < 0)
        { // 三角形
            return {tri, idx, next3(idx)};
        }
        else
        { // 四边形
            const int pair = _halfedge[3 * tri + neighbor]._pairedHalfedge;
            if (pair / 3 < tri)
            {
                tri = pair / 3;
                idx = next3(neighbor) == idx ? 0 : 1;
            }
            else
            {
                idx = next3(neighbor) == idx ? 2 : 3;
            }
            return {tri, idx, (idx + 1) % 4};
        }
    }

    /// <summary>
    /// 保留的顶点会属于多个三角形,而 vertBary 引用其中哪一个都
    /// 无所谓。这里以最后一个为准,目前为了简单起见在 CPU
    /// 上完成。如果以后需要 GPU 版本,对 .tri 使用 atomicCAS
    /// 应该也可以。
    /// </summary>
    void Manifold::Impl::FillRetainedVerts(TArray<Barycentric>& vertBary) const
    {
        const int numTri = int(_halfedge.size() / 3);
        for (int tri = 0; tri < numTri; ++tri)
        {
            for (const int i : {0, 1, 2})
            {
                const BaryIndices indices = GetIndices(3 * tri + i);
                if (indices.start4 < 0)
                    continue; // 跳过四边形内部
                vec4 _uvw(0.0);
                _uvw[indices.start4]                        = 1;
                vertBary[_halfedge[3 * tri + i]._startVert] = {indices.tri, _uvw};
            }
        }
    }

    /// <summary>
    /// 按照调用 edgeDivisions 函数得到的 n,把每条边切成若干段,
    /// 并据此对每个三角形做子三角化。本函数不调用 Finish(),
    /// 因为它开销较大,而且需要在新的 _vertices 完成移动之后
    /// 再运行;而在细化(平滑)之后,
    /// 顶点移动是很可能出现的情形。
    /// </summary>
    TArray<Barycentric> Manifold::Impl::Subdivide(std::function<int(vec3, vec4, vec4)> edgeDivisions, bool keepInterior)
    {
        auto     edges   = createTmpEdges(_halfedge);
        int      numVert = (int)NumVert();
        int      numEdge = (int)edges.size();
        int      numTri  = (int)NumTri();
        ArrayInt half2Edge(2 * numEdge);
        auto     policy = autoPolicy(numEdge, (size_t)1e4);
        for_each_n(policy, countAt(0), numEdge, [&half2Edge, &edges, this](const int edge)
                   {
            const int idx = edges[edge]._halfedgeIdx;
            half2Edge[idx] = edge;
            half2Edge[_halfedge[idx]._pairedHalfedge] = edge; });

        TArray<ivec4> faceHalfedges(numTri);
        for_each_n(policy, countAt(0), numTri, [&faceHalfedges, this](const int tri)
                   { faceHalfedges[tri] = GetHalfedges(tri); });

        ArrayInt edgeAdded(numEdge);
        for_each_n(policy, countAt(0), numEdge, [&edgeAdded, &edges, edgeDivisions, this](const int i)
                   {
            TmpEdge edge    =   edges[i];
            int     hIdx    =   edge._halfedgeIdx;
            if (IsMarkedInsideQuad(hIdx))
            {
                edgeAdded[i] = 0;
                return;
            }
            vec3    vec         =   _vertPos[edge._first] - _vertPos[edge._second];
            vec4    tangent0    =   _halfedgeTangent.empty() ? vec4(0.0): _halfedgeTangent[hIdx];
            vec4    tangent1    =   _halfedgeTangent.empty() ? vec4(0.0): _halfedgeTangent[_halfedge[hIdx]._pairedHalfedge];
            edgeAdded[i]        =   edgeDivisions(vec, tangent0, tangent1); });

        if (keepInterior)
        {
            // 若某个三角形的最大 division 数超过另外两边之和,
            // 它会被三角化为条带,因为若各子边长度都相等,结果会退化。
            // 这会让 RefineToTolerance 得到较差的结果,因此我们通过
            // 给较短的边增加一些额外的 division 来避免这种情况,
            // 使三角化具有一定厚度,
            // 并产生更多内部面片。
            ArrayInt tmp(numEdge);
            for_each_n(
                policy, countAt(0), numEdge,
                [&tmp, &edgeAdded, &edges, &half2Edge, this](const int i)
                {
                    tmp[i]       = edgeAdded[i];
                    TmpEdge edge = edges[i];
                    int     hIdx = edge._halfedgeIdx;
                    if (IsMarkedInsideQuad(hIdx))
                        return;

                    int  thisAdded = tmp[i];
                    auto added     = [&edgeAdded, &half2Edge, thisAdded, this](int hIdx)
                    {
                        int longest = 0;
                        int total   = 0;
                        for (int j : {0, 1, 2})
                        {
                            (void*)&j;
                            const int added = edgeAdded[half2Edge[hIdx]];
                            longest         = glm::max(longest, added);
                            total += added;
                            hIdx = NextHalfedge(hIdx);
                            if (IsMarkedInsideQuad(hIdx))
                            {
                                // 四边形上不额外增加
                                longest = 0;
                                total   = 1;
                                break;
                            }
                        }
                        int minExtra = (int)(longest * 0.2 + 1);
                        int extra    = (int)(2 * longest + minExtra - total);
                        return extra > 0 ? (extra * (longest - thisAdded)) / longest : 0;
                    };

                    tmp[i] += glm::max(added(hIdx), added(_halfedge[hIdx]._pairedHalfedge));
                });
            edgeAdded.swap(tmp);
        }

        ArrayInt edgeOffset(numEdge);
        exclusive_scan(edgeAdded.begin(), edgeAdded.end(), edgeOffset.begin(), numVert);

        TArray<Barycentric> vertBary(edgeOffset.back() + edgeAdded.back());
        const int           totalEdgeAdded = (int)(vertBary.size() - numVert);
        FillRetainedVerts(vertBary);
        for_each_n(policy, countAt(0), numEdge, [&vertBary, &edges, &edgeAdded, &edgeOffset, this](const int ix)
                   {
            const int    n       =   edgeAdded[ix];
            const int    offset  =   edgeOffset[ix];

            const auto   indices =   GetIndices(edges[ix]._halfedgeIdx);
            if (indices.tri < 0)
            {
                return;  // 位于四边形内部
            }
            const double frac = 1.0 / (n + 1);

            for (int i = 0; i < n; ++i)
            {
                vec4 _uvw(0.0);
                _uvw[indices.end4] = (i + 1) * frac;
                _uvw[indices.start4] = 1 - _uvw[indices.end4];
                vertBary[offset + i]._uvw = _uvw;
                vertBary[offset + i].tri = indices.tri;
            } });

        std::vector<Partition> subTris(numTri);
        for_each_n(policy, countAt(0), numTri,
                   [this, &subTris, &half2Edge, &edgeAdded, &faceHalfedges](int tri)
                   {
                       const ivec4 _halfedges = faceHalfedges[tri];
                       ivec4       divisions(0);
                       for (const int i : {0, 1, 2, 3})
                       {
                           if (_halfedges[i] >= 0)
                           {
                               divisions[i] = edgeAdded[half2Edge[_halfedges[i]]] + 1;
                           }
                       }
                       subTris[tri] = Partition::getPartition(divisions);
                   });

        ArrayInt triOffset(numTri);
        auto     numSubTris = TransformItr(subTris.begin(), [](const Partition& part)
                                           { return static_cast<int>(part._triVert.size()); });
        manifold::exclusive_scan(numSubTris, numSubTris + numTri, triOffset.begin(), 0);

        ArrayInt interiorOffset(numTri);
        auto     numInterior = TransformItr(subTris.begin(), [](const Partition& part)
                                            { return static_cast<int>(part.numInterior()); });
        manifold::exclusive_scan(numInterior, numInterior + numTri,
                                 interiorOffset.begin(),
                                 static_cast<int>(vertBary.size()));

        ArrayIVec3 triVerts(triOffset.back() + subTris.back()._triVert.size());
        vertBary.resize(interiorOffset.back() + subTris.back().numInterior());
        TArray<TriRef> triRef(triVerts.size());
        for_each_n(
            policy, countAt(0), numTri, [this, &triVerts, &triRef, &vertBary, &subTris, &edgeOffset, &half2Edge, &triOffset, &interiorOffset, &faceHalfedges](int tri)
            {
            const ivec4 _halfedges = faceHalfedges[tri];
            if (_halfedges[0] < 0) return;
            ivec4 tri3;
            ivec4 edgeOffsets;
            bvec4 edgeFwd(false);
            for (const int i : {0, 1, 2, 3})
            {
                if (_halfedges[i] < 0)
                {
                    tri3[i] = -1;
                    continue;
                }
                const Halfedge& halfedge = _halfedge[_halfedges[i]];
                tri3[i] = halfedge._startVert;
                edgeOffsets[i] = edgeOffset[half2Edge[_halfedges[i]]];
                edgeFwd[i] = halfedge.isForward();
            }

            ArrayIVec3 newTris = subTris[tri].Reindex(tri3, edgeOffsets, edgeFwd,
                interiorOffset[tri]);
            copy(newTris.begin(), newTris.end(), triVerts.begin() + triOffset[tri]);
            auto start = triRef.begin() + triOffset[tri];
            fill(start, start + newTris.size(), _meshRelation.triRef[tri]);

            const ivec4 idx = subTris[tri]._idx;
            const ivec4 vIdx = _halfedges[3] >= 0 || idx[1] == next3(idx[0])
                ? idx
                : ivec4(idx[2], idx[0], idx[1], idx[3]);
            ivec4 rIdx;
            for (const int i : {0, 1, 2, 3})
            {
                rIdx[vIdx[i]] = i;
            }

            const auto& subBary = subTris[tri]._vertBary;
            transform(subBary.begin() + subTris[tri].interiorOffset(),
                subBary.end(), vertBary.begin() + interiorOffset[tri],
                [tri, rIdx](vec4 bary)
            {
                return Barycentric({tri,{bary[rIdx[0]], bary[rIdx[1]],bary[rIdx[2]], bary[rIdx[3]]}});
            }); });
        _meshRelation.triRef = triRef;

        TArray<vec3> newVertPos(vertBary.size());
        for_each_n(policy, countAt(0), vertBary.size(),
                   [&newVertPos, &vertBary, &faceHalfedges, this](const int vert)
                   {
                       const Barycentric bary       = vertBary[vert];
                       const ivec4       _halfedges = faceHalfedges[bary.tri];
                       if (_halfedges[3] < 0)
                       {
                           mat3 triPos;
                           for (const int i : {0, 1, 2})
                           {
                               triPos[i] = _vertPos[_halfedge[_halfedges[i]]._startVert];
                           }
                           newVertPos[vert] = triPos * vec3(bary._uvw);
                       }
                       else
                       {
                           mat3x4 quadPos;
                           for (const int i : {0, 1, 2, 3})
                           {
                               quadPos[i] = _vertPos[_halfedge[_halfedges[i]]._startVert];
                           }
                           newVertPos[vert] = quadPos * bary._uvw;
                       }
                   });
        _vertPos = newVertPos;

        _faceNormal.resize(0);

        if (_meshRelation.numProp > 0)
        {
            int         numPropVert = (int)NumPropVert();
            int         addedVerts  = (int)NumVert() - numVert;
            int         propOffset  = numPropVert - numVert;
            ArrayDouble prop(_meshRelation.numProp * (numPropVert + addedVerts + totalEdgeAdded));

            // 拷贝保留的属性顶点
            copy(_meshRelation.properties.begin(), _meshRelation.properties.end(),
                 prop.begin());

            // 拷贝内部属性顶点以及正向边上的属性顶点
            for_each_n(
                policy, countAt(0), addedVerts,
                [&prop, &vertBary, &faceHalfedges, numVert, numPropVert,
                 this](const int x)
                {
                    const int         vert       = numPropVert + x;
                    const Barycentric bary       = vertBary[numVert + x];
                    const ivec4       _halfedges = faceHalfedges[bary.tri];
                    auto&             rel        = _meshRelation;

                    for (int p = 0; p < rel.numProp; ++p)
                    {
                        if (_halfedges[3] < 0)
                        {
                            vec3 triProp;
                            for (const int i : {0, 1, 2})
                            {
                                triProp[i] = rel.properties[rel.triProperties[bary.tri][i] * rel.numProp + p];
                            }
                            prop[vert * rel.numProp + p] = glm::dot(triProp, vec3(bary._uvw));
                        }
                        else
                        {
                            vec4 quadProp;
                            for (const int i : {0, 1, 2, 3})
                            {
                                const int tri = _halfedges[i] / 3;
                                const int j   = _halfedges[i] % 3;
                                quadProp[i] =
                                    rel.properties[rel.triProperties[tri][j] * rel.numProp + p];
                            }
                            prop[vert * rel.numProp + p] = glm::dot(quadProp, bary._uvw);
                        }
                    }
                });

            // 拷贝反向边上的属性顶点
            for_each_n(policy, countAt(0), numEdge,
                       [this, &prop, &edges, &edgeAdded, &edgeOffset, propOffset,
                        addedVerts](const int idx)
                       {
                           const int n      = edgeAdded[idx];
                           const int offset = edgeOffset[idx] + propOffset + addedVerts;
                           auto&     rel    = _meshRelation;

                           const double frac        = 1.0 / (n + 1);
                           const int    halfedgeIdx = _halfedge[edges[idx]._halfedgeIdx]._pairedHalfedge;
                           const int    v0          = halfedgeIdx % 3;
                           const int    tri         = halfedgeIdx / 3;
                           const int    prop0       = rel.triProperties[tri][v0];
                           const int    prop1       = rel.triProperties[tri][next3(v0)];
                           for (int i = 0; i < n; ++i)
                           {
                               for (int p = 0; p < rel.numProp; ++p)
                               {
                                   prop[(offset + i) * rel.numProp + p] =
                                       glm::mix(rel.properties[prop0 * rel.numProp + p],
                                                rel.properties[prop1 * rel.numProp + p],
                                                (i + 1) * frac);
                               }
                           }
                       });

            ArrayIVec3 triProp(triVerts.size());
            for_each_n(policy, countAt(0), numTri,
                       [this, &triProp, &subTris, &edgeOffset, &half2Edge, &triOffset,
                        &interiorOffset, &faceHalfedges, propOffset,
                        addedVerts](const int tri)
                       {
                           const ivec4 _halfedges = faceHalfedges[tri];
                           if (_halfedges[0] < 0)
                               return;

                           auto& rel = _meshRelation;
                           ivec4 tri3;
                           ivec4 edgeOffsets;
                           bvec4 edgeFwd(true);
                           for (const int i : {0, 1, 2, 3})
                           {
                               if (_halfedges[i] < 0)
                               {
                                   tri3[i] = -1;
                                   continue;
                               }
                               const int       thisTri  = _halfedges[i] / 3;
                               const int       j        = _halfedges[i] % 3;
                               const Halfedge& halfedge = _halfedge[_halfedges[i]];
                               tri3[i]                  = rel.triProperties[thisTri][j];
                               edgeOffsets[i]           = edgeOffset[half2Edge[_halfedges[i]]];
                               if (!halfedge.isForward())
                               {
                                   const int pairTri = halfedge._pairedHalfedge / 3;
                                   const int k       = halfedge._pairedHalfedge % 3;
                                   if (rel.triProperties[pairTri][k] != rel.triProperties[thisTri][next3(j)] ||
                                       rel.triProperties[pairTri][next3(k)] != rel.triProperties[thisTri][j])
                                   {
                                       edgeOffsets[i] += addedVerts;
                                   }
                                   else
                                   {
                                       edgeFwd[i] = false;
                                   }
                               }
                           }

                           ArrayIVec3 newTris = subTris[tri].Reindex(tri3, edgeOffsets + propOffset, edgeFwd, interiorOffset[tri] + propOffset);
                           copy(newTris.begin(), newTris.end(), triProp.begin() + triOffset[tri]);
                       });

            _meshRelation.properties    = prop;
            _meshRelation.triProperties = triProp;
        }

        CreateHalfedges(triVerts);

        return vertBary;
    }

}