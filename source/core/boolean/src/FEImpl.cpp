
#include    <algorithm>
#include    <atomic>
#include    <map>
#include    <optional>
#include    "./FEImpl.h"
#include    "./FEHashTable.h"
#include    "./FEParallel.h"
#include    "./FESVDSet.h"

#ifdef MANIFOLD_EXPORT
    #include    <string.h>
    #include    <iostream>
#endif

namespace   FE
{
    constexpr uint64_t kRemove = std::numeric_limits<uint64_t>::max();
    using ArrayInt             = FETArray<int>;
    using ArrayUint            = FETArray<uint32_t>;
    using ArrayUint64          = FETArray<uint64_t>;
    using ViewVec3             = FETArrayView<vec3>;
    using CViewVec3            = FETArrayView<const vec3>;
    using CViewHalfedge        = FETArrayView<const Halfedge>;
    using ViewInt              = FETArrayView<int>;

    /// <summary>
    /// 以原子方式将向量逐分量累加到目标向量
    /// </summary>
    /// <param name="target">累加的目标向量</param>
    /// <param name="add">待累加的向量</param>
    void AtomicAddVec3(vec3& target, const vec3& add)
    {
        for (int i : {0, 1, 2})
        {
            std::atomic<double>& tar     = reinterpret_cast<std::atomic<double>&>(target[i]);
            double               old_val = tar.load(std::memory_order_relaxed);
            while (!tar.compare_exchange_weak(old_val, old_val + add[i], std::memory_order_relaxed))
            {
            }
        }
    }

    /// <summary>
    /// 使用 3x4 仿射矩阵变换点坐标的仿函数
    /// </summary>
    struct Transform4x3
    {
        const mat3x4 transform;

        /// <summary>
        /// 对单个坐标点应用仿射变换
        /// </summary>
        /// <param name="position">输入坐标</param>
        /// <returns>变换后的坐标</returns>
        vec3 operator()(vec3 position)
        {
            return transform * vec4(position, 1.0);
        }
    };

    /// <summary>
    /// 计算面法线以及按角度加权的顶点法线的并行仿函数
    /// </summary>
    /// <typeparam name="calculateTriNormal">是否同时重新计算三角形法线</typeparam>
    template<bool calculateTriNormal>
    struct AssignNormals
    {
        ViewVec3      faceNormal;
        ViewVec3      vertNormal;
        CViewVec3     vertPos;
        CViewHalfedge _halfedges;

        /// <summary>
        /// 累加该面各顶点处的角度加权法线，并在需要时计算面法线
        /// </summary>
        /// <param name="face">面索引</param>
        void operator()(size_t face)
        {
            vec3& triNormal = faceNormal[face];

            ivec3 triVerts;
            for (int i : {0, 1, 2})
                triVerts[i] = _halfedges[3 * face + i]._startVert;

            vec3 edge[3];
            for (int i : {0, 1, 2})
            {
                const int j = (i + 1) % 3;
                edge[i]     = glm::normalize(vertPos[triVerts[j]] - vertPos[triVerts[i]]);
            }

            if (calculateTriNormal)
            {
                triNormal = glm::normalize(glm::cross(edge[0], edge[1]));
                if (std::isnan(triNormal.x))
                    triNormal = vec3(0, 0, 1);
            }

            // 顶点夹角
            vec3   phi;
            double dot = -glm::dot(edge[2], edge[0]);
            phi[0]     = dot >= 1 ? 0 : (dot <= -1 ? kPi : std::acos(dot));
            dot        = -glm::dot(edge[0], edge[1]);
            phi[1]     = dot >= 1 ? 0 : (dot <= -1 ? kPi : std::acos(dot));
            phi[2]     = kPi - phi[0] - phi[1];

            // 累加加权和
            for (int i : {0, 1, 2})
            {
                AtomicAddVec3(vertNormal[triVerts[i]], phi[i] * triNormal);
            }
        }
    };

    /// <summary>
    /// 将三角形引用中的网格 ID 重映射为新 ID 的仿函数
    /// </summary>
    struct UpdateMeshID
    {
        const FEHashTableD<uint32_t> meshIDold2new;

        /// <summary>
        /// 重映射单个三角形引用中的网格 ID
        /// </summary>
        /// <param name="_ref">待更新的三角形引用</param>
        void operator()(TriRef& _ref)
        {
            _ref.meshID = meshIDold2new[_ref.meshID];
        }
    };

    /// <summary>
    /// 识别同一网格内共面相邻边的并行仿函数
    /// </summary>
    struct CoplanarEdge
    {
        FETArrayView<std::pair<int, int>> face2face;
        FETArrayView<double>              triArea;
        CViewHalfedge                   halfedge;
        CViewVec3                       vertPos;
        FETArrayView<const TriRef>        triRef;
        FETArrayView<const ivec3>         triProp;
        const int                       numProp;
        const double                    epsilon;
        const double                    tolerance;

        /// <summary>
        /// 判断指定边两侧的三角形是否共面，并记录面对关系
        /// </summary>
        /// <param name="edgeIdx">半边索引</param>
        void operator()(const int edgeIdx)
        {
            const Halfedge edge     = halfedge[edgeIdx];
            const Halfedge pair     = halfedge[edge._pairedHalfedge];
            const int      edgeFace = edgeIdx / 3;
            const int      pairFace = edge._pairedHalfedge / 3;

            if (triRef[edgeFace].meshID != triRef[pairFace].meshID)
                return;

            const vec3 base     = vertPos[edge._startVert];
            const int  baseNum  = edgeIdx - 3 * edgeFace;
            const int  jointNum = edge._pairedHalfedge - 3 * pairFace;

            if (numProp > 0)
            {
                if (triProp[edgeFace][baseNum] != triProp[pairFace][next3(jointNum)] ||
                    triProp[edgeFace][next3(baseNum)] != triProp[pairFace][jointNum])
                    return;
            }

            if (!edge.isForward())
                return;

            const int  edgeNum  = baseNum == 0 ? 2 : baseNum - 1;
            const int  pairNum  = jointNum == 0 ? 2 : jointNum - 1;
            const vec3 jointVec = vertPos[pair._startVert] - base;
            const vec3 edgeVec  = vertPos[halfedge[3 * edgeFace + edgeNum]._startVert] - base;
            const vec3 pairVec  = vertPos[halfedge[3 * pairFace + pairNum]._startVert] - base;

            const double length     = std::max(glm::length(jointVec), glm::length(edgeVec));
            const double lengthPair = std::max(glm::length(jointVec), glm::length(pairVec));
            vec3         normal     = glm::cross(jointVec, edgeVec);
            const double area       = glm::length(normal);
            const double areaPair   = glm::length(glm::cross(pairVec, jointVec));

            // 确保这里只写入一次
            if (edgeIdx % 3 == 0)
                triArea[edgeFace] = area;
            // 不连接退化三角形
            if (area < length * epsilon || areaPair < lengthPair * epsilon)
                return;

            const double volume = std::abs(glm::dot(normal, pairVec));
            // 只处理共面三角形
            if (volume > std::max(area, areaPair) * tolerance)
                return;

            face2face[edgeIdx] = std::make_pair(edgeFace, pairFace);
        }
    };

    /// <summary>
    /// 校验同一连通分量内三角形是否共面的并行仿函数
    /// </summary>
    struct CheckCoplanarity
    {
        ViewInt           comp2tri;
        CViewHalfedge     halfedge;
        CViewVec3         vertPos;
        std::vector<int>* components;
        const double      tolerance;

        /// <summary>
        /// 检查三角形是否与其所在分量的参考三角形共面
        /// </summary>
        /// <param name="tri">三角形索引</param>
        void operator()(int tri)
        {
            const int component    = (*components)[tri];
            const int referenceTri = reinterpret_cast<std::atomic<int>*>(&comp2tri[component])->load(std::memory_order_relaxed);
            if (referenceTri < 0 || referenceTri == tri)
                return;

            const vec3 origin = vertPos[halfedge[3 * referenceTri]._startVert];
            const vec3 normal = glm::normalize(
                glm::cross(vertPos[halfedge[3 * referenceTri + 1]._startVert] - origin,
                           vertPos[halfedge[3 * referenceTri + 2]._startVert] - origin));

            for (const int i : {0, 1, 2})
            {
                const vec3 vert = vertPos[halfedge[3 * tri + i]._startVert];
                // 如果该分量的任一顶点与其参考三角形不共面，
                // 则取消整个分量的标记，使其所有三角形都不再
                // 被标记为共面。
                if (std::abs(glm::dot(normal, vert - origin)) > tolerance)
                {
                    reinterpret_cast<std::atomic<int>*>(&comp2tri[component])
                        ->store(-1, std::memory_order_relaxed);
                    break;
                }
            }
        }
    };

    /// <summary>
    /// 根据顶点对关系计算连通分量标签
    /// </summary>
    /// <param name="components">输出的顶点到分量标签的映射</param>
    /// <param name="edges">需要合并的顶点对集合</param>
    /// <param name="numNodes">节点总数</param>
    /// <returns>连通分量的数量</returns>
    int GetLabels(std::vector<int>& components, const PairInts& edges, int numNodes)
    {
        UnionFind<> uf(numNodes);
        for (auto edge : edges)
        {
            if (edge.first == -1 || edge.second == -1)
                continue;
            uf.unionXY(edge.first, edge.second);
        }

        return uf.connectedComponents(components);
    }

    /// <summary>
    /// 合并属性值相同的属性顶点，并就地重写三角形的属性索引
    /// </summary>
    /// <param name="triProp">三角形属性索引数组，会被就地更新</param>
    /// <param name="vert2vert">需要合并的属性顶点对</param>
    /// <param name="numPropVert">属性顶点数量</param>
    void DedupePropVerts(FE::IVec3s& triProp,
                         const PairInts&   vert2vert,
                         size_t            numPropVert)
    {
        ZoneScoped;
        std::vector<int> vertLabels;
        const int        numLabels = GetLabels(vertLabels, vert2vert, (int)numPropVert);

        std::vector<int> label2vert(numLabels);
        for (size_t v = 0; v < numPropVert; ++v)
            label2vert[vertLabels[v]] = int(v);
        for (auto& prop : triProp)
            for (int i : {0, 1, 2})
                prop[i] = label2vert[vertLabels[prop[i]]];
    }

    std::atomic<uint32_t> FEManifold::Impl::_meshIDCounter(1);

    uint32_t FEManifold::Impl::ReserveIDs(uint32_t n)
    {
        return FEManifold::Impl::_meshIDCounter.fetch_add(n, std::memory_order_relaxed);
    }

    /// <summary>
    /// 创建单位四面体、立方体或八面体。其中立方体位于
    /// 第一卦限，其余形状关于原点对称。
    /// </summary>
    FEManifold::Impl::Impl(Shape shape, const mat3x4 m)
    {
        std::vector<vec3>  vertPos;
        std::vector<ivec3> triVerts;
        switch (shape)
        {
        case Shape::Tetrahedron:
            vertPos  = {{-1.0, -1.0, 1.0},
                        {-1.0, 1.0, -1.0},
                        {1.0, -1.0, -1.0},
                        {1.0, 1.0, 1.0}};
            triVerts = {{2, 0, 1}, {0, 3, 1}, {2, 3, 0}, {3, 2, 1}};
            break;
        case Shape::Cube:
            vertPos  = {{0.0, 0.0, 0.0}, //
                        {0.0, 0.0, 1.0}, //
                        {0.0, 1.0, 0.0}, //
                        {0.0, 1.0, 1.0}, //
                        {1.0, 0.0, 0.0}, //
                        {1.0, 0.0, 1.0}, //
                        {1.0, 1.0, 0.0}, //
                        {1.0, 1.0, 1.0}};
            triVerts = {{1, 0, 4}, {2, 4, 0}, //
                        {1, 3, 0},
                        {3, 1, 5}, //
                        {3, 2, 0},
                        {3, 7, 2}, //
                        {5, 4, 6},
                        {5, 1, 4}, //
                        {6, 4, 2},
                        {7, 6, 2}, //
                        {7, 3, 5},
                        {7, 5, 6}};
            break;
        case Shape::Octahedron:
            vertPos  = {{1.0, 0.0, 0.0},  //
                        {-1.0, 0.0, 0.0}, //
                        {0.0, 1.0, 0.0},  //
                        {0.0, -1.0, 0.0}, //
                        {0.0, 0.0, 1.0},  //
                        {0.0, 0.0, -1.0}};
            triVerts = {{0, 2, 4}, {1, 5, 3}, //
                        {2, 1, 4},
                        {3, 5, 0}, //
                        {1, 3, 4},
                        {0, 5, 2}, //
                        {3, 0, 4},
                        {2, 5, 1}};
            break;
        }
        _vertPos = vertPos;
        for (auto& v : _vertPos)
            v = m * vec4(v, 1.0);
        CreateHalfedges(triVerts);
        Finish();
        InitializeOriginal();
        CreateFaces();
    }

    void FEManifold::Impl::RemoveUnreferencedVerts()
    {
        ZoneScoped;
        const int numVert = (int)NumVert();
        ArrayInt  keep(numVert, 0);
        auto      policy = autoPolicy(numVert, (size_t)1e5);
        for_each(policy, _halfedge.cbegin(), _halfedge.cend(), [&keep](Halfedge h)
                 {
            if (h._startVert >= 0)
            {
                reinterpret_cast<std::atomic<int>*>(&keep[h._startVert])->store(1, std::memory_order_relaxed);
            } });

        for_each_n(policy, countAt(0), numVert, [&keep, this](size_t v)
                   {
            if (keep[v] == 0)
            {
                _vertPos[v] = vec3(NAN);
            } });
    }

    void FEManifold::Impl::InitializeOriginal(bool keepFaceID)
    {
        const int meshID         = ReserveIDs(1);
        _meshRelation.originalID = meshID;
        auto& triRef             = _meshRelation.triRef;
        triRef.resize(NumTri());
        for_each_n(autoPolicy(NumTri(), (size_t)1e5), countAt(0), NumTri(),
                   [meshID, keepFaceID, &triRef](const int tri)
                   {
                       triRef[tri] = {meshID, meshID, tri, keepFaceID ? triRef[tri].faceID : tri};
                   });
        _meshRelation.meshIDtransform.clear();
        _meshRelation.meshIDtransform[meshID] = {meshID};
    }

    void FEManifold::Impl::CreateFaces()
    {
        ZoneScoped;
        PairInts face2face(_halfedge.size(), {-1, -1});
        PairInts vert2vert(_halfedge.size(), {-1, -1});
        Doubes   triArea(NumTri());

        const size_t numProp = NumProp();
        if (numProp > 0)
        {
            for_each_n(
                autoPolicy(_halfedge.size(), (size_t)1e4), countAt(0), _halfedge.size(),
                [&vert2vert, numProp, this](const int edgeIdx)
                {
                    const Halfedge edge     = _halfedge[edgeIdx];
                    const Halfedge pair     = _halfedge[edge._pairedHalfedge];
                    const int      edgeFace = edgeIdx / 3;
                    const int      pairFace = edge._pairedHalfedge / 3;

                    if (_meshRelation.triRef[edgeFace].meshID !=
                        _meshRelation.triRef[pairFace].meshID)
                        return;

                    const int baseNum  = edgeIdx - 3 * edgeFace;
                    const int jointNum = edge._pairedHalfedge - 3 * pairFace;

                    const int prop0 = _meshRelation.triProperties[edgeFace][baseNum];
                    const int prop1 = _meshRelation.triProperties[pairFace][jointNum == 2 ? 0 : jointNum + 1];
                    if (prop0 == prop1)
                        return;

                    bool propEqual = true;
                    for (size_t p = 0; p < numProp; ++p)
                    {
                        if (_meshRelation.properties[numProp * prop0 + p] != _meshRelation.properties[numProp * prop1 + p])
                        {
                            propEqual = false;
                            break;
                        }
                    }
                    if (propEqual)
                    {
                        vert2vert[edgeIdx] = std::make_pair(prop0, prop1);
                    }
                });
            DedupePropVerts(_meshRelation.triProperties, vert2vert, NumPropVert());
        }

        for_each_n(autoPolicy(_halfedge.size(), (size_t)1e4), countAt(0), _halfedge.size(), CoplanarEdge({face2face, triArea, _halfedge, _vertPos, _meshRelation.triRef, _meshRelation.triProperties, _meshRelation.numProp, _epsilon, _tolerance}));

        std::vector<int> components;
        const int        numComponent = GetLabels(components, face2face, (int)NumTri());

        ArrayInt comp2tri(numComponent, -1);
        for (size_t tri = 0; tri < NumTri(); ++tri)
        {
            const int comp    = components[tri];
            const int current = comp2tri[comp];
            if (current < 0 || triArea[tri] > triArea[current])
            {
                comp2tri[comp] = (int)tri;
                triArea[comp]  = triArea[tri];
            }
        }

        for_each_n(autoPolicy(_halfedge.size(), (size_t)1e4), countAt(0), NumTri(), CheckCoplanarity({comp2tri, _halfedge, _vertPos, &components, _tolerance}));

        TriRefs& triRef = _meshRelation.triRef;
        for (size_t tri = 0; tri < NumTri(); ++tri)
        {
            const int referenceTri = comp2tri[components[tri]];
            if (referenceTri >= 0)
            {
                triRef[tri].faceID = referenceTri;
            }
        }
    }

    /// <summary>
    /// 由类似 Mesh 的 triVerts 数组构建半边数据结构。
    /// </summary>
    void FEManifold::Impl::CreateHalfedges(const IVec3s& triVerts)
    {
        ZoneScoped;
        const size_t numTri      = triVerts.size();
        const int    numHalfedge = (int)(3 * numTri);
        // 先释放旧值以避免拷贝
        _halfedge.resize(0);
        _halfedge.resize(numHalfedge);
        ArrayUint64 edge(numHalfedge);
        ArrayInt    ids(numHalfedge);
        auto        policy = autoPolicy(numTri, (size_t)1e5);
        sequence(ids.begin(), ids.end());
        for_each_n(policy, countAt(0), numTri, [this, &edge, &triVerts](const int tri)
        {
            const ivec3& verts = triVerts[tri];
            for (const int i : {0, 1, 2})
            {
                const int j    =   (i + 1) % 3;
                const int e    =   3 * tri + i;
                _halfedge[e]   =   {verts[i], verts[j], -1};
                // 通过设置最高位，把正向半边排在
                // 反向半边之前。
                edge[e]        =   uint64_t(verts[i] < verts[j] ? 1 : 0) << 63 | ((uint64_t)std::min(verts[i], verts[j])) << 32 | (uint64_t)std::max(verts[i], verts[j]);
            }
         });
        // 这里必须使用稳定排序，使同一面的半边能够
        // 成对相邻（三角形是按面顺序创建的）。在某些
        // 退化情形下，三角化器可能在两个不同的面中加入同一条内部边，
        // 导致该边不是 2-流形。这些问题会在 SimplifyTopology 中
        // 通过复制顶点来修复。
        stable_sort(ids.begin(), ids.end(), [&edge](const int& a, const int& b)
                    { return edge[a] < edge[b]; });

        // 标记相对的三角形以便移除——这可能会留下未被引用的顶点，
        // 它们稍后由 RemoveUnreferencedVerts() 和 Finish() 移除。
        const int numEdge = numHalfedge / 2;
        for (int i = 0; i < numEdge; ++i)
        {
            const int pair0 = ids[i];
            Halfedge  h0    = _halfedge[pair0];
            int       k     = i + numEdge;
            while (1)
            {
                const int pair1 = ids[k];
                Halfedge  h1    = _halfedge[pair1];
                if (h0._startVert != h1._endVert || h0._endVert != h1._startVert)
                    break;
                if (_halfedge[NextHalfedge(pair0)]._endVert == _halfedge[NextHalfedge(pair1)]._endVert)
                {
                    h0 = {-1, -1, -1};
                    h1 = {-1, -1, -1};
                    // 重新排序，使剩余的边成对配对
                    if (k != i + numEdge)
                        std::swap(ids[i + numEdge], ids[k]);
                    break;
                }
                ++k;
                if (k >= numHalfedge)
                    break;
            }
        }

        // 排序完成后，区间的前半部分是正向半边，它们与
        // 区间后半部分中相同偏移处的反向半边
        // 一一对应。
        for_each_n(policy, countAt(0), numEdge, [this, &ids, numEdge](int i)
                   {
            const int pair0 = ids[i];
            const int pair1 = ids[i + numEdge];
            if (_halfedge[pair0]._startVert >= 0)
            {
                _halfedge[pair0]._pairedHalfedge = pair1;
                _halfedge[pair1]._pairedHalfedge = pair0;
            } });
    }

    /// <summary>
    /// 完整重新计算各面的包围盒，包括更新
    /// 碰撞器，但不重新对面排序。
    /// </summary>
    void FEManifold::Impl::Update()
    {
        CalculateBBox();
        Boxs      faceBox;
        ArrayUint faceMorton;
        GetFaceBoxMorton(faceBox, faceMorton);
        _collider.UpdateBoxes(faceBox);
    }

    void FEManifold::Impl::MarkFailure(Error status)
    {
        _bBox = Box();
        _vertPos.resize(0);
        _halfedge.resize(0);
        _vertNormal.resize(0);
        _faceNormal.resize(0);
        _halfedgeTangent.resize(0);
        _meshRelation = MeshRelationD();
        /// 只记录首个错误:后续步骤(如 Finish() 的空 bbox 分支)不得把已发生的
        /// 非法输入错误覆盖成 NoError
        if (_status == Error::NoError)
            _status       = status;
    }

    void FEManifold::Impl::Warp(std::function<void(vec3&)> warpFunc)
    {
        WarpBatch([&warpFunc](ViewVec3 vecs)
                  { for_each(ExecutionPolicy::Seq, vecs.begin(), vecs.end(), warpFunc); });
    }

    void FEManifold::Impl::WarpBatch(std::function<void(ViewVec3)> warpFunc)
    {
        warpFunc(_vertPos.view());
        CalculateBBox();
        if (!IsFinite())
        {
            MarkFailure(Error::NonFiniteVertex);
            return;
        }
        Update();
        _faceNormal.resize(0); // 强制重新计算三角形法线
        CalculateNormals();
        SetEpsilon();
        Finish();
        CreateFaces();
        _meshRelation.originalID = -1;
    }

    FEManifold::Impl FEManifold::Impl::Transform(const mat3x4& _transform) const
    {
        ZoneScoped;
        if (_transform == mat3x4(1.0))
            return *this;
        auto policy = autoPolicy(NumVert());
        Impl result;
        if (_status != FEManifold::Error::NoError)
        {
            result._status = _status;
            return result;
        }
        if (!isfinite(_transform))
        {
            result.MarkFailure(Error::NonFiniteVertex);
            return result;
        }
        result._collider     = _collider;
        result._meshRelation = _meshRelation;
        result._epsilon      = _epsilon;
        result._tolerance    = _tolerance;
        result._bBox         = _bBox;
        result._halfedge     = _halfedge;
        result._halfedgeTangent.resize(_halfedgeTangent.size());

        result._meshRelation.originalID = -1;
        for (auto& m : result._meshRelation.meshIDtransform)
        {
            m.second.transform = _transform * Mat4(m.second.transform);
        }

        result._vertPos.resize(NumVert());
        result._faceNormal.resize(_faceNormal.size());
        result._vertNormal.resize(_vertNormal.size());
        transform(_vertPos.begin(), _vertPos.end(), result._vertPos.begin(),
                  Transform4x3({_transform}));

        mat3d normalTransform = NormalTransform(_transform);
        transform(_faceNormal.begin(), _faceNormal.end(), result._faceNormal.begin(), TransformNormals({normalTransform}));
        transform(_vertNormal.begin(), _vertNormal.end(), result._vertNormal.begin(), TransformNormals({normalTransform}));

        const bool invert = glm::determinant(mat3d(_transform)) < 0;

        if (_halfedgeTangent.size() > 0)
        {
            for_each_n(policy, countAt(0), _halfedgeTangent.size(), TransformTangents({result._halfedgeTangent, 0, mat3d(_transform), invert, _halfedgeTangent, _halfedge}));
        }

        if (invert)
        {
            for_each_n(policy, countAt(0), result.NumTri(), FlipTris({result._halfedge}));
        }

        // 该优化在变换为轴对齐时执行开销很小的
        // 碰撞器更新。
        if (!result._collider.Transform(_transform))
            result.Update();

        result.CalculateBBox();
        // 按变换矩阵 3x3 部分的范数缩放 epsilon。
        result._epsilon *= SpectralNorm(mat3d(_transform));
        // 取继承的 epsilon 损失与平移 epsilon 损失中的较大者。
        result.SetEpsilon(result._epsilon);
        return result;
    }

    /// <summary>
    /// 根据包围盒设置 epsilon，并通过可选输入
    /// 限制其最小值。
    /// </summary>
    void FEManifold::Impl::SetEpsilon(double minEpsilon, bool useSingle)
    {
        _epsilon      = MaxEpsilon(minEpsilon, _bBox);
        double minTol = _epsilon;
        if (useSingle)
            minTol = std::max(minTol, std::numeric_limits<float>::epsilon() * _bBox.Scale());
        _tolerance = std::max(_tolerance, minTol);
    }

    /// <summary>
    /// 如果面法线已经存在，本函数就用它们计算
    /// 顶点法线（角度加权伪法线）；否则同时计算
    /// 面法线。只有在需要时才计算面法线，因为
    /// 接近退化的面会累积舍入误差，而布尔运算可以
    /// 保留其原始法线，后者更精确，并有助于
    /// 合并共面的面。
    ///
    /// 如果面法线已被 Warp() 之类的操作置为无效，
    /// 请在调用本函数前执行 _faceNormal.resize(0)，以强制
    /// 重新计算。
    /// </summary>
    void FEManifold::Impl::CalculateNormals()
    {
        ZoneScoped;
        _vertNormal.resize(NumVert());
        auto policy = autoPolicy(NumTri(), (size_t)1e4);
        fill(_vertNormal.begin(), _vertNormal.end(), vec3(0.0));
        bool calculateTriNormal = false;
        if (_faceNormal.size() != NumTri())
        {
            _faceNormal.resize(NumTri());
            calculateTriNormal = true;
        }
        if (calculateTriNormal)
            for_each_n(
                policy, countAt(0), NumTri(),
                AssignNormals<true>({_faceNormal, _vertNormal, _vertPos, _halfedge}));
        else
            for_each_n(policy, countAt(0), NumTri(), AssignNormals<false>({_faceNormal, _vertNormal, _vertPos, _halfedge}));
        for_each(policy, _vertNormal.begin(), _vertNormal.end(), [](vec3& v)
                 { v = SafeNormalize(v); });
    }

    /// <summary>
    /// 把其中包含的所有 meshID 重映射为新的唯一值，以表示这些网格的
    /// 新实例。
    /// </summary>
    void FEManifold::Impl::IncrementMeshIDs()
    {
        FEHashTable<uint32_t> meshIDold2new(_meshRelation.meshIDtransform.size() * 2);
        // 更新变换映射的键
        std::map<int, Relation> oldTransforms;
        std::swap(_meshRelation.meshIDtransform, oldTransforms);
        const int numMeshIDs = (int)oldTransforms.size();
        int       nextMeshID = ReserveIDs(numMeshIDs);
        for (const auto& pair : oldTransforms)
        {
            meshIDold2new.D().insert(pair.first, nextMeshID);
            _meshRelation.meshIDtransform[nextMeshID++] = pair.second;
        }

        const size_t numTri = NumTri();
        for_each_n(
            autoPolicy(numTri, (size_t)1e5), _meshRelation.triRef.begin(), numTri, UpdateMeshID({meshIDold2new.D()}));
    }

    /// <summary>
    /// 返回一个稀疏数组，给出输入流形 Q 的边与本流形的面之间
    /// 包围盒重叠情况。返回的索引仅
    /// 指向正向半边。
    /// </summary>
    FESparseIndices FEManifold::Impl::EdgeCollisions(const Impl& Q, bool inverted) const
    {
        ZoneScoped;
        FETArray<TmpEdge> edges   = createTmpEdges(Q._halfedge);
        const size_t    numEdge = edges.size();
        Boxs            QedgeBB(numEdge);
        const auto&     vertPos = Q._vertPos;
        auto            policy  = autoPolicy(numEdge, (size_t)1e5);
        for_each_n(
            policy, countAt(0), numEdge, [&QedgeBB, &edges, &vertPos](const int e)
            { QedgeBB[e] = Box(vertPos[edges[e]._first], vertPos[edges[e]._second]); });

        FESparseIndices q1p2(0);
        if (inverted)
            q1p2 = _collider.Collisions<false, true>(QedgeBB.cview());
        else
            q1p2 = _collider.Collisions<false, false>(QedgeBB.cview());

        if (inverted)
            for_each(policy, countAt(0_uz), countAt(q1p2.size()),
                     ReindexEdge<true>({edges, q1p2}));
        else
            for_each(policy, countAt(0_uz), countAt(q1p2.size()),
                     ReindexEdge<false>({edges, q1p2}));
        return q1p2;
    }

    /// <summary>
    /// 返回一个稀疏数组，包含投影到本流形各面 XY
    /// 包围盒内部的输入顶点。
    /// </summary>
    FESparseIndices FEManifold::Impl::VertexCollisionsZ(CViewVec3 vertsIn, bool inverted) const
    {
        ZoneScoped;
        if (inverted)
            return _collider.Collisions<false, true>(vertsIn);
        else
            return _collider.Collisions<false, false>(vertsIn);
    }

}
