#include    "FEQuickHull.h"

#include    <algorithm>
#include    <limits>
#include    "./FEImpl.h"

namespace   FE
{

    double defaultEps()
    {
        return 0.0000001;
    }

    /// <summary>
    /// 计算点到射线的平方距离
    /// </summary>
    /// <param name="p">待计算的点</param>
    /// <param name="r">射线</param>
    /// <returns>点到射线的平方距离</returns>
    inline double getSquaredDistanceBetweenPointAndRay(const vec3& p, const Ray& r)
    {
        const vec3 s = p - r.S;
        double     t = glm::dot(s, r.V);
        return glm::dot(s, s) - t * t * r.VInvLengthSquared;
    }

    /// <summary>
    /// 计算两点之间的平方距离
    /// </summary>
    /// <param name="p1">第一个点</param>
    /// <param name="p2">第二个点</param>
    /// <returns>两点之间的平方距离</returns>
    inline double getSquaredDistance(const vec3& p1, const vec3& p2)
    {
        return glm::dot(p1 - p2, p1 - p2);
    }
    /// <summary>
    /// 计算点到平面的有符号距离
    /// </summary>
    /// <param name="v">待计算的点</param>
    /// <param name="p">目标平面</param>
    /// <returns>点到平面的有符号距离,位于正侧为正</returns>
    /// <remarks>返回值以平面法向量的长度为量纲;如需真实距离,可除以法向量的模长。</remarks>
    inline double getSignedDistanceToPlane(const vec3& v, const Plane& p)
    {
        return glm::dot(p.N, v) + p.D;
    }

    /// <summary>
    /// 计算三角形所在平面的单位法向量
    /// </summary>
    /// <param name="a">三角形顶点 A</param>
    /// <param name="b">三角形顶点 B</param>
    /// <param name="c">三角形顶点 C</param>
    /// <returns>归一化的三角形法向量</returns>
    /// <remarks>按 (a-c) 与 (b-c) 的叉积方向计算,并直接展开以避免构造临时向量。</remarks>
    inline vec3 getTriangleNormal(const vec3& a, const vec3& b, const vec3& c)
    {
        // 我们希望直接得到 (a-c) 与 (b-c) 的叉积，而不构造临时向量
        double x    = a.x - c.x;
        double y    = a.y - c.y;
        double z    = a.z - c.z;
        double rhsx = b.x - c.x;
        double rhsy = b.y - c.y;
        double rhsz = b.z - c.z;
        double px   = y * rhsz - z * rhsy;
        double py   = z * rhsx - x * rhsz;
        double pz   = x * rhsy - y * rhsx;
        return glm::normalize(vec3(px, py, pz));
    }

    size_t MeshBuilder::addFace()
    {
        if (_disabledFaces.size())
        {
            size_t index = _disabledFaces.back();
            auto&  f     = _faces[index];
            DEBUG_ASSERT(f.isDisabled(), logicErr, "f should be disabled");
            DEBUG_ASSERT(!f.pointsOnPositiveSide, logicErr,
                         "f should not be on the positive side");
            f.mostDistantPointDist = 0;
            _disabledFaces.pop_back();
            return index;
        }
        _faces.emplace_back();
        return _faces.size() - 1;
    }

    size_t MeshBuilder::addHalfedge()
    {
        if (_disabledHalfedges.size())
        {
            const size_t index = _disabledHalfedges.back();
            _disabledHalfedges.pop_back();
            return index;
        }
        _halfedges.push_back({});
        _halfedgeToFace.push_back(0);
        _halfedgeNext.push_back(0);
        return _halfedges.size() - 1;
    }

    void MeshBuilder::setup(int a, int b, int c, int d)
    {
        _faces.clear();
        _halfedges.clear();
        _halfedgeToFace.clear();
        _halfedgeNext.clear();
        _disabledFaces.clear();
        _disabledHalfedges.clear();

        _faces.reserve(4);
        _halfedges.reserve(12);

        // 创建半边
        // AB
        _halfedges.push_back({0, b, 6});
        _halfedgeToFace.push_back(0);
        _halfedgeNext.push_back(1);
        // BC
        _halfedges.push_back({0, c, 9});
        _halfedgeToFace.push_back(0);
        _halfedgeNext.push_back(2);
        // CA
        _halfedges.push_back({0, a, 3});
        _halfedgeToFace.push_back(0);
        _halfedgeNext.push_back(0);
        // AC
        _halfedges.push_back({0, c, 2});
        _halfedgeToFace.push_back(1);
        _halfedgeNext.push_back(4);
        // CD
        _halfedges.push_back({0, d, 11});
        _halfedgeToFace.push_back(1);
        _halfedgeNext.push_back(5);
        // DA
        _halfedges.push_back({0, a, 7});
        _halfedgeToFace.push_back(1);
        _halfedgeNext.push_back(3);
        // BA
        _halfedges.push_back({0, a, 0});
        _halfedgeToFace.push_back(2);
        _halfedgeNext.push_back(7);
        // AD
        _halfedges.push_back({0, d, 5});
        _halfedgeToFace.push_back(2);
        _halfedgeNext.push_back(8);
        // DB
        _halfedges.push_back({0, b, 10});
        _halfedgeToFace.push_back(2);
        _halfedgeNext.push_back(6);
        // CB
        _halfedges.push_back({0, b, 1});
        _halfedgeToFace.push_back(3);
        _halfedgeNext.push_back(10);
        // BD
        _halfedges.push_back({0, d, 8});
        _halfedgeToFace.push_back(3);
        _halfedgeNext.push_back(11);
        // DC
        _halfedges.push_back({0, c, 4});
        _halfedgeToFace.push_back(3);
        _halfedgeNext.push_back(9);

        // 创建面
        _faces.emplace_back(0);
        _faces.emplace_back(3);
        _faces.emplace_back(6);
        _faces.emplace_back(9);
    }

    std::array<int, 3> MeshBuilder::getVertexIndicesOfFace(const Face& f) const
    {
        std::array<int, 3> v;
        size_t             index = f.he;
        auto*              he    = &_halfedges[index];
        v[0]                     = he->_endVert;

        index = _halfedgeNext[index];
        he    = &_halfedges[index];
        v[1]  = he->_endVert;

        index = _halfedgeNext[index];
        he    = &_halfedges[index];
        v[2]  = he->_endVert;
        return v;
    }

    HalfEdgeMesh::HalfEdgeMesh(const MeshBuilder& builderObject,
                               const ViewVec3s&   vertexData)
    {
        std::unordered_map<size_t, size_t> faceMapping;
        std::unordered_map<size_t, size_t> halfEdgeMapping;
        std::unordered_map<size_t, size_t> vertexMapping;

        size_t i = 0;
        for (const auto& face : builderObject._faces)
        {
            if (!face.isDisabled())
            {
                _halfEdgeIndexFaces.emplace_back(static_cast<size_t>(face.he));
                faceMapping[i] = _halfEdgeIndexFaces.size() - 1;

                const auto heIndices = builderObject.getHalfEdgeIndicesOfFace(face);
                for (const auto heIndex : heIndices)
                {
                    const auto vertexIndex = builderObject._halfedges[heIndex]._endVert;
                    if (vertexMapping.count(vertexIndex) == 0)
                    {
                        _vertices.push_back(vertexData[vertexIndex]);
                        vertexMapping[vertexIndex] = _vertices.size() - 1;
                    }
                }
            }
            i++;
        }

        i = 0;
        for (const auto& halfEdge : builderObject._halfedges)
        {
            if (halfEdge._pairedHalfedge != -1)
            {
                _halfedges.push_back({halfEdge._endVert, halfEdge._pairedHalfedge, builderObject._halfedgeToFace[i]});
                _halfedgeToFace.push_back(builderObject._halfedgeToFace[i]);
                _halfedgeNext.push_back(builderObject._halfedgeNext[i]);
                halfEdgeMapping[i] = _halfedges.size() - 1;
            }
            i++;
        }

        for (auto& halfEdgeIndexFace : _halfEdgeIndexFaces)
        {
            DEBUG_ASSERT(halfEdgeMapping.count(halfEdgeIndexFace) == 1, logicErr, "invalid halfedge mapping");
            halfEdgeIndexFace = halfEdgeMapping[halfEdgeIndexFace];
        }

        for (size_t ii = 0; ii < _halfedges.size(); ii++)
        {
            auto& he            = _halfedges[ii];
            _halfedgeToFace[ii] = (int)faceMapping[_halfedgeToFace[ii]];
            he._pairedHalfedge  = (int)halfEdgeMapping[he._pairedHalfedge];
            _halfedgeNext[ii]   = (int)halfEdgeMapping[_halfedgeNext[ii]];
            he._endVert         = (int)vertexMapping[he._endVert];
        }
    }

    /*
    * 算法实现
    */
    std::pair<FETArray<Halfedge>, FETArray<vec3>> FEQuickHull::buildMesh(double epsilon)
    {
        if (originalVertexData.size() == 0)
        {
            return {FETArray<Halfedge>(), FETArray<vec3>()};
        }

        // 首先：找出极值点，并用它们计算
        // 点云的尺度。
        extremeValues = getExtremeValues();
        scale         = getScale(extremeValues);

        // 使用的 epsilon 取决于尺度
        m_epsilon      = epsilon * scale;
        epsilonSquared = m_epsilon * m_epsilon;

        // 当所有点看起来都位于 R^3 的一个二维子空间上时，
        // 就属于平面情形。
        planar = false;
        createConvexHalfedgeMesh();
        if (planar)
        {
            const int extraPointIndex = (int)(planarPointCloudTemp.size() - 1);
            for (auto& he : mesh._halfedges)
            {
                if (he._endVert == extraPointIndex)
                {
                    he._endVert = 0;
                }
            }
            planarPointCloudTemp.clear();
        }

        // 重排半边
        FETArray<Halfedge> _halfedges(mesh._halfedges.size());
        FETArray<int>      _halfedgeToFace(mesh._halfedges.size());
        FETArray<int>      counts(mesh._halfedges.size(), 0);
        FETArray<int>      mapping(mesh._halfedges.size());
        FETArray<int>      faceMap(mesh._faces.size());

        // 有些面已被禁用，不应写入半边向量；我们可以在最后
        // 用 index/3 更新半边的面索引
        int j = 0;
        for_each(
            autoPolicy(mesh._halfedges.size()), countAt(0_uz),
            countAt(mesh._halfedges.size()), [&](size_t i)
            {
            if (mesh._halfedges[i]._pairedHalfedge < 0) return;
            if (mesh._faces[mesh._halfedgeToFace[i]].isDisabled()) return;
            if (atomicAdd(counts[mesh._halfedgeToFace[i]], 1) > 0) return;
            int currIndex = atomicAdd(j, 3);
            mapping[i] = currIndex;
            _halfedges[currIndex + 0] = mesh._halfedges[i];
            _halfedgeToFace[currIndex + 0] = mesh._halfedgeToFace[i];

            size_t k = mesh._halfedgeNext[i];
            mapping[k] = currIndex + 1;
            _halfedges[currIndex + 1] = mesh._halfedges[k];
            _halfedgeToFace[currIndex + 1] = mesh._halfedgeToFace[k];

            k = mesh._halfedgeNext[k];
            mapping[k] = currIndex + 2;
            _halfedges[currIndex + 2] = mesh._halfedges[k];
            _halfedgeToFace[currIndex + 2] = mesh._halfedgeToFace[k];
            _halfedges[currIndex + 0]._startVert = _halfedges[currIndex + 2]._endVert;
            _halfedges[currIndex + 1]._startVert = _halfedges[currIndex + 0]._endVert;
            _halfedges[currIndex + 2]._startVert = _halfedges[currIndex + 1]._endVert; });
        _halfedges.resize(j);
        _halfedgeToFace.resize(j);
        // 修正 _pairedHalfedge 编号
        for_each(
            autoPolicy(_halfedges.size()), _halfedges.begin(), _halfedges.end(),
            [&](Halfedge& he)
            {
                he._pairedHalfedge = mapping[he._pairedHalfedge];
            });
        counts.resize(originalVertexData.size() + 1);
        fill(counts.begin(), counts.end(), 0);

        // 移除未使用的顶点
        for_each(autoPolicy(_halfedges.size() / 3), countAt(0_uz),
                 countAt(_halfedges.size() / 3), [&](size_t i)
                 {
            atomicAdd(counts[_halfedges[3 * i]._startVert], 1);
            atomicAdd(counts[_halfedges[3 * i + 1]._startVert], 1);
            atomicAdd(counts[_halfedges[3 * i + 2]._startVert], 1); });
        auto saturate = [](int c)
        { return c > 0 ? 1 : 0; };
        exclusive_scan(TransformItr(counts.begin(), saturate), TransformItr(counts.end(), saturate), counts.begin(), 0);
        FETArray<vec3> _vertices(counts.back());
        for_each(autoPolicy(originalVertexData.size()), countAt(0_uz),
                 countAt(originalVertexData.size()), [&](size_t i)
                 {
            if (counts[i + 1] - counts[i] > 0)
            {
                _vertices[counts[i]] = originalVertexData[i];
            } });
        for_each(autoPolicy(_halfedges.size()), _halfedges.begin(), _halfedges.end(),
                 [&](Halfedge& he)
                 {
                     he._startVert = counts[he._startVert];
                     he._endVert   = counts[he._endVert];
                 });
        return {std::move(_halfedges), std::move(_vertices)};
    }

    void FEQuickHull::createConvexHalfedgeMesh()
    {
        visibleFaces.clear();
        horizonEdgesData.clear();
        possiblyVisibleFaces.clear();

        // 计算初始四面体
        setupInitialTetrahedron();
        DEBUG_ASSERT(mesh._faces.size() == 4, logicErr, "not a tetrahedron");

        // 用分配有顶点的面初始化面栈
        faceList.clear();
        for (int i = 0; i < 4; i++)
        {
            auto& f = mesh._faces[i];
            if (f.pointsOnPositiveSide && f.pointsOnPositiveSide->size() > 0)
            {
                faceList.push_back(i);
                f.inFaceStack = 1;
            }
        }

        // 处理面，直到面列表为空。
        size_t _iter = 0;
        while (!faceList.empty())
        {
            _iter++;
            if (_iter == std::numeric_limits<size_t>::max())
            {
                // 可见面遍历会用迭代计数器标记已访问的面（表示该面在
                // 本轮迭代中已被访问），最大值表示尚未访问的面。
                // 此时必须重置迭代计数器。在 64 位机器上
                // 这通常不会成为问题。
                _iter = 0;
            }

            const auto topFaceIndex = faceList.front();
            faceList.pop_front();

            auto& tf       = mesh._faces[topFaceIndex];
            tf.inFaceStack = 0;

            DEBUG_ASSERT(
                !tf.pointsOnPositiveSide || tf.pointsOnPositiveSide->size() > 0,
                logicErr, "there should be points on the positive side");
            if (!tf.pointsOnPositiveSide || tf.isDisabled())
            {
                continue;
            }

            // 选取距该三角形平面最远的点作为
            // 挤出的目标点
            const vec3&  activePoint      = originalVertexData[tf.mostDistantPoint];
            const size_t activePointIndex = tf.mostDistantPoint;

            // 找出所有使当前活动点位于其正侧的面
            // （即“可见面”）。栈顶的面当然也在其中。
            // 同时，我们建立地平线边的列表。
            horizonEdgesData.clear();
            possiblyVisibleFaces.clear();
            visibleFaces.clear();
            possiblyVisibleFaces.push_back({topFaceIndex, -1});
            while (possiblyVisibleFaces.size())
            {
                const auto faceData = possiblyVisibleFaces.back();
                possiblyVisibleFaces.pop_back();
                auto& pvf = mesh._faces[faceData.faceIndex];
                DEBUG_ASSERT(!pvf.isDisabled(), logicErr, "pvf should not be disabled");

                if (pvf.visibilityCheckedOnIteration == _iter)
                {
                    if (pvf.isVisibleFaceOnCurrentIteration)
                    {
                        continue;
                    }
                }
                else
                {
                    const Plane& P                   = pvf.P;
                    pvf.visibilityCheckedOnIteration = _iter;
                    const double d                   = glm::dot(P.N, activePoint) + P.D;
                    if (d > 0)
                    {
                        pvf.isVisibleFaceOnCurrentIteration = 1;
                        pvf.horizonEdgesOnCurrentIteration  = 0;
                        visibleFaces.push_back(faceData.faceIndex);
                        for (auto heIndex : mesh.getHalfEdgeIndicesOfFace(pvf))
                        {
                            if (mesh._halfedges[heIndex]._pairedHalfedge !=
                                faceData.enteredFromHalfedge)
                            {
                                possiblyVisibleFaces.push_back(
                                    {mesh._halfedgeToFace[mesh._halfedges[heIndex]._pairedHalfedge],
                                     heIndex});
                            }
                        }
                        continue;
                    }
                    DEBUG_ASSERT(faceData.faceIndex != topFaceIndex, logicErr,
                                 "face index invalid");
                }

                // 该面不可见。因此，我们进入该面时所经过的半边属于
                // 地平线边。
                pvf.isVisibleFaceOnCurrentIteration = 0;
                horizonEdgesData.push_back(faceData.enteredFromHalfedge);
                // 记录哪条半边是地平线边。该面的其他半边
                // 不会进入最终网格，因此它们的数据槽位可以
                // 回收再利用。
                const auto halfEdgesMesh = mesh.getHalfEdgeIndicesOfFace(
                    mesh._faces[mesh._halfedgeToFace[faceData.enteredFromHalfedge]]);
                const std::int8_t ind =
                    (halfEdgesMesh[0] == faceData.enteredFromHalfedge)
                        ? 0
                        : (halfEdgesMesh[1] == faceData.enteredFromHalfedge ? 1 : 2);
                mesh._faces[mesh._halfedgeToFace[faceData.enteredFromHalfedge]]
                    .horizonEdgesOnCurrentIteration |= (1 << ind);
            }
            const size_t horizonEdgeCount = horizonEdgesData.size();

            // 排列地平线边，使它们首尾相接构成一个环。这可能因
            // 数值不稳定而失败，此时放弃为该点求解地平线
            // 边，并接受凸包出现轻微退化。
            if (!reorderHorizonEdges(horizonEdgesData))
            {
                failedHorizonEdges++;
                int change_flag = 0;
                for (size_t index = 0; index < tf.pointsOnPositiveSide->size(); index++)
                {
                    if ((*tf.pointsOnPositiveSide)[index] == activePointIndex)
                    {
                        change_flag = 1;
                    }
                    else if (change_flag == 1)
                    {
                        change_flag = 2;
                        (*tf.pointsOnPositiveSide)[index - 1] =
                            (*tf.pointsOnPositiveSide)[index];
                    }
                }
                if (change_flag == 1)
                    tf.pointsOnPositiveSide->resize(tf.pointsOnPositiveSide->size() - 1);

                if (tf.pointsOnPositiveSide->size() == 0)
                {
                    reclaimToIndexVectorPool(tf.pointsOnPositiveSide);
                }
                continue;
            }

            // 除地平线边之外，可见面的所有半边都可以
            // 标记为已禁用，它们的数据槽位会被复用。这些面也将
            // 被禁用，但我们需要记住曾位于其正侧的点，
            // 因此保存指向这些点集的指针。
            newFaceIndices.clear();
            newHalfedgeIndices.clear();
            disabledFacePointVectors.clear();
            size_t disableCounter = 0;
            for (auto faceIndex : visibleFaces)
            {
                auto& disabledFace  = mesh._faces[faceIndex];
                auto  halfEdgesMesh = mesh.getHalfEdgeIndicesOfFace(disabledFace);
                for (size_t j = 0; j < 3; j++)
                {
                    if ((disabledFace.horizonEdgesOnCurrentIteration & (1 << j)) == 0)
                    {
                        if (disableCounter < horizonEdgeCount * 2)
                        {
                            // 本轮迭代中复用
                            newHalfedgeIndices.push_back(halfEdgesMesh[j]);
                            disableCounter++;
                        }
                        else
                        {
                            // 标记为在后续迭代步骤中复用
                            mesh.disableHalfedge(halfEdgesMesh[j]);
                        }
                    }
                }
                // 禁用该面，但保留指向曾位于其正侧的点的指针。
                // 稍后创建新面时，需要把这些点分配到
                // 这些新面上。
                auto t = mesh.disableFace(faceIndex);
                if (t)
                {
                    // 因为除非必要，不应把点向量分配给面……
                    DEBUG_ASSERT(t->size(), logicErr, "t should not be empty");
                    disabledFacePointVectors.push_back(std::move(t));
                }
            }
            if (disableCounter < horizonEdgeCount * 2)
            {
                const size_t newHalfEdgesNeeded = horizonEdgeCount * 2 - disableCounter;
                for (size_t i = 0; i < newHalfEdgesNeeded; i++)
                {
                    newHalfedgeIndices.push_back(mesh.addHalfedge());
                }
            }

            // 利用边环创建新的面
            for (size_t i = 0; i < horizonEdgeCount; i++)
            {
                const size_t AB = horizonEdgesData[i];

                auto horizonEdgeVertexIndices =
                    mesh.getVertexIndicesOfHalfEdge(mesh._halfedges[AB]);
                size_t A, B, C;
                A = horizonEdgeVertexIndices[0];
                B = horizonEdgeVertexIndices[1];
                C = activePointIndex;

                const size_t newFaceIndex = mesh.addFace();
                newFaceIndices.push_back(newFaceIndex);

                const size_t CA = newHalfedgeIndices[2 * i + 0];
                const size_t BC = newHalfedgeIndices[2 * i + 1];

                mesh._halfedgeNext[AB] = (int)BC;
                mesh._halfedgeNext[BC] = (int)CA;
                mesh._halfedgeNext[CA] = (int)AB;

                mesh._halfedgeToFace[BC] = (int)newFaceIndex;
                mesh._halfedgeToFace[CA] = (int)newFaceIndex;
                mesh._halfedgeToFace[AB] = (int)newFaceIndex;

                mesh._halfedges[CA]._endVert = (int)A;
                mesh._halfedges[BC]._endVert = (int)C;

                auto& newFace = mesh._faces[newFaceIndex];

                const vec3 planeNormal = getTriangleNormal(originalVertexData[A], originalVertexData[B], activePoint);
                newFace.P              = Plane(planeNormal, activePoint);
                newFace.he             = (int)AB;

                mesh._halfedges[CA]._pairedHalfedge = (int)newHalfedgeIndices[i > 0 ? i * 2 - 1 : 2 * horizonEdgeCount - 1];
                mesh._halfedges[BC]._pairedHalfedge = (int)newHalfedgeIndices[((i + 1) * 2) % (horizonEdgeCount * 2)];
            }

            // 把曾位于已禁用面正侧的点分配到
            // 新的面上。
            for (auto& disabledPoints : disabledFacePointVectors)
            {
                DEBUG_ASSERT(disabledPoints != nullptr, logicErr,
                             "disabledPoints should not be null");
                for (const auto& point : *(disabledPoints))
                {
                    if (point == activePointIndex)
                    {
                        continue;
                    }
                    for (size_t j = 0; j < horizonEdgeCount; j++)
                    {
                        if (addPointToFace(mesh._faces[newFaceIndices[j]], point))
                        {
                            break;
                        }
                    }
                }
                // 这些点已不再需要：可以把它们移入向量池
                // 以便复用。
                reclaimToIndexVectorPool(disabledPoints);
            }

            // 需要时扩大面栈
            for (const auto newFaceIndex : newFaceIndices)
            {
                auto& newFace = mesh._faces[newFaceIndex];
                if (newFace.pointsOnPositiveSide)
                {
                    DEBUG_ASSERT(newFace.pointsOnPositiveSide->size() > 0, logicErr, "there should be points on the positive side");
                    if (!newFace.inFaceStack)
                    {
                        faceList.push_back((int)newFaceIndex);
                        newFace.inFaceStack = 1;
                    }
                }
            }
        }

        // 清理
        indexVectorPool.clear();
    }

    /*
    * 私有辅助函数
    */

    std::array<size_t, 6> FEQuickHull::getExtremeValues()
    {
        std::array<size_t, 6> outIndices{0, 0, 0, 0, 0, 0};
        double                extremeVals[6] = {originalVertexData[0].x, originalVertexData[0].x,
                                                originalVertexData[0].y, originalVertexData[0].y,
                                                originalVertexData[0].z, originalVertexData[0].z};
        const size_t          vCount         = originalVertexData.size();
        for (size_t i = 1; i < vCount; i++)
        {
            const vec3& pos = originalVertexData[i];
            if (pos.x > extremeVals[0])
            {
                extremeVals[0] = pos.x;
                outIndices[0]  = i;
            }
            else if (pos.x < extremeVals[1])
            {
                extremeVals[1] = pos.x;
                outIndices[1]  = i;
            }
            if (pos.y > extremeVals[2])
            {
                extremeVals[2] = pos.y;
                outIndices[2]  = i;
            }
            else if (pos.y < extremeVals[3])
            {
                extremeVals[3] = pos.y;
                outIndices[3]  = i;
            }
            if (pos.z > extremeVals[4])
            {
                extremeVals[4] = pos.z;
                outIndices[4]  = i;
            }
            else if (pos.z < extremeVals[5])
            {
                extremeVals[5] = pos.z;
                outIndices[5]  = i;
            }
        }
        return outIndices;
    }

    bool FEQuickHull::reorderHorizonEdges(FETArrayView<size_t>& horizonEdges)
    {
        auto horizonEdgeCount = horizonEdges.size();
        for (size_t i = 0; i + 1 < horizonEdgeCount; i++)
        {
            auto endVertexCheck = mesh._halfedges[horizonEdges[i]]._endVert;
            bool foundNext      = false;
            for (size_t j = i + 1; j < horizonEdgeCount; j++)
            {
                auto beginVertex = mesh._halfedges[mesh._halfedges[horizonEdges[j]]._pairedHalfedge]._endVert;
                if (beginVertex == endVertexCheck)
                {
                    std::swap(horizonEdges[i + 1], horizonEdges[j]);
                    foundNext = true;
                    break;
                }
            }
            if (!foundNext)
            {
                return false;
            }
        }
        DEBUG_ASSERT(
            mesh._halfedges[horizonEdges[horizonEdges.size() - 1]]._endVert ==
                mesh._halfedges[mesh._halfedges[horizonEdges[0]]._pairedHalfedge]
                    ._endVert,
            logicErr, "invalid halfedge");
        return true;
    }

    double FEQuickHull::getScale(const std::array<size_t, 6>& extremeValuesInput)
    {
        double s = 0;
        for (size_t i = 0; i < 6; i++)
        {
            const double* v = (const double*)(&originalVertexData[extremeValuesInput[i]]);
            v += i / 2;
            auto a = std::abs(*v);
            if (a > s)
            {
                s = a;
            }
        }
        return s;
    }

    void FEQuickHull::setupInitialTetrahedron()
    {
        const size_t vertexCount = originalVertexData.size();

        // 如果至多只有 4 个点，直接返回一个退化四面体：
        if (vertexCount <= 4)
        {
            size_t     v[4] = {0, std::min((size_t)1, vertexCount - 1),
                               std::min((size_t)2, vertexCount - 1),
                               std::min((size_t)3, vertexCount - 1)};
            const vec3 N =
                getTriangleNormal(originalVertexData[v[0]], originalVertexData[v[1]],
                                  originalVertexData[v[2]]);
            const Plane trianglePlane(N, originalVertexData[v[0]]);
            if (trianglePlane.isPointOnPositiveSide(originalVertexData[v[3]]))
            {
                std::swap(v[0], v[1]);
            }
            return mesh.setup((int)v[0], (int)v[1], (int)v[2], (int)v[3]);
        }

        // 找出距离最远的两个极值点。
        double                    maxD = epsilonSquared;
        std::pair<size_t, size_t> selectedPoints;
        for (size_t i = 0; i < 6; i++)
        {
            for (size_t j = i + 1; j < 6; j++)
            {
                // 我找到了一个用于平方距离的函数，但由于某些原因
                // 似乎无法这样包含它
                const double d = getSquaredDistance(originalVertexData[extremeValues[i]],
                                                    originalVertexData[extremeValues[j]]);
                if (d > maxD)
                {
                    maxD           = d;
                    selectedPoints = {extremeValues[i], extremeValues[j]};
                }
            }
        }
        if (maxD == epsilonSquared)
        {
            // 退化情形：点云似乎只包含一个点
            return mesh.setup(0, std::min(1, int(vertexCount - 1)),
                              std::min(2, int(vertexCount - 1)),
                              std::min(3, int(vertexCount - 1)));
        }
        DEBUG_ASSERT(selectedPoints.first != selectedPoints.second, logicErr,
                     "degenerate selectedPoints");

        // 找出距所选两个极值点连线最远的
        // 点。
        const Ray r(originalVertexData[selectedPoints.first],
                    (originalVertexData[selectedPoints.second] -
                     originalVertexData[selectedPoints.first]));
        maxD                = epsilonSquared;
        size_t       maxI   = std::numeric_limits<size_t>::max();
        const size_t vCount = originalVertexData.size();
        for (size_t i = 0; i < vCount; i++)
        {
            const double distToRay =
                getSquaredDistanceBetweenPointAndRay(originalVertexData[i], r);
            if (distToRay > maxD)
            {
                maxD = distToRay;
                maxI = i;
            }
        }
        if (maxD == epsilonSquared)
        {
            // 点云似乎属于 R^3 的一维子空间：凸包没有体积 =>
            // 返回一个薄三角形。任选一个不同于 selectedPoints.first 和
            // selectedPoints.second 的点作为三角形的第三个
            // 顶点
            auto it =
                std::find_if(originalVertexData.begin(), originalVertexData.end(),
                             [&](const vec3& ve)
                             {
                                 return ve != originalVertexData[selectedPoints.first] &&
                                        ve != originalVertexData[selectedPoints.second];
                             });
            const size_t thirdPoint =
                (it == originalVertexData.end())
                    ? selectedPoints.first
                    : std::distance(originalVertexData.begin(), it);
            it =
                std::find_if(originalVertexData.begin(), originalVertexData.end(),
                             [&](const vec3& ve)
                             {
                                 return ve != originalVertexData[selectedPoints.first] &&
                                        ve != originalVertexData[selectedPoints.second] &&
                                        ve != originalVertexData[thirdPoint];
                             });
            const size_t fourthPoint = (it == originalVertexData.end())
                                           ? selectedPoints.first
                                           : std::distance(originalVertexData.begin(), it);
            return mesh.setup((int)selectedPoints.first, (int)selectedPoints.second, (int)thirdPoint, (int)fourthPoint);
        }

        // 这三个点构成四面体的底面三角形。
        DEBUG_ASSERT(selectedPoints.first != maxI && selectedPoints.second != maxI,
                     logicErr, "degenerate selectedPoints");
        std::array<size_t, 3> baseTriangle{selectedPoints.first,
                                           selectedPoints.second, maxI};
        const vec3            baseTriangleVertices[] = {originalVertexData[baseTriangle[0]],
                                                        originalVertexData[baseTriangle[1]],
                                                        originalVertexData[baseTriangle[2]]};

        // 下一步是找出四面体的第 4 个顶点。自然的选择是
        // 距该三角形平面最远的点。
        maxD = m_epsilon;
        maxI = 0;
        const vec3 N =
            getTriangleNormal(baseTriangleVertices[0], baseTriangleVertices[1],
                              baseTriangleVertices[2]);
        Plane trianglePlane(N, baseTriangleVertices[0]);
        for (size_t i = 0; i < vCount; i++)
        {
            const double d = std::abs(
                getSignedDistanceToPlane(originalVertexData[i], trianglePlane));
            if (d > maxD)
            {
                maxD = d;
                maxI = i;
            }
        }
        if (maxD == m_epsilon)
        {
            // 所有点似乎都位于 R^3 的一个二维子空间上。该如何处理？
            // 那就往点云中额外添加一个点，使凸包
            // 具有体积。
            planar = true;
            const vec3 N1 =
                getTriangleNormal(baseTriangleVertices[1], baseTriangleVertices[2],
                                  baseTriangleVertices[0]);
            planarPointCloudTemp  = FETArray<vec3>(originalVertexData);
            const vec3 extraPoint = N1 + originalVertexData[0];
            planarPointCloudTemp.push_back(extraPoint);
            maxI               = planarPointCloudTemp.size() - 1;
            originalVertexData = planarPointCloudTemp;
        }

        // 强制采用逆时针（CCW）方向（如果用户偏好顺时针方向，可在
        // 生成最终网格时交换每个三角形中的两个顶点）
        const Plane triPlane(N, baseTriangleVertices[0]);
        if (triPlane.isPointOnPositiveSide(originalVertexData[maxI]))
        {
            std::swap(baseTriangle[0], baseTriangle[1]);
        }

        // 创建四面体的半边网格，并计算每个三角形
        // 所确定的平面
        mesh.setup((int)baseTriangle[0], (int)baseTriangle[1], (int)baseTriangle[2], (int)maxI);
        for (auto& f : mesh._faces)
        {
            auto       v = mesh.getVertexIndicesOfFace(f);
            const vec3 N1 =
                getTriangleNormal(originalVertexData[v[0]], originalVertexData[v[1]],
                                  originalVertexData[v[2]]);
            const Plane plane(N1, originalVertexData[v[0]]);
            f.P = plane;
        }

        // 最后，为四面体外的每个顶点分配一个面（四面体
        // 内部的顶点已不再起作用）
        for (size_t i = 0; i < vCount; i++)
        {
            for (auto& face : mesh._faces)
            {
                if (addPointToFace(face, i))
                {
                    break;
                }
            }
        }
    }

    std::unique_ptr<FETArray<size_t>> FEQuickHull::getIndexVectorFromPool()
    {
        auto r = indexVectorPool.get();
        r->resize(0);
        return r;
    }

    void FEQuickHull::reclaimToIndexVectorPool(std::unique_ptr<FETArray<size_t>>& ptr)
    {
        const size_t oldSize = ptr->size();
        if ((oldSize + 1) * 128 < ptr->capacity())
        {
            // 降低内存占用！迭代初期、面在正侧拥有大量点时
            // 需要很大的向量；到了后期，
            // 较小的向量就足够了。
            ptr.reset(nullptr);
            return;
        }
        indexVectorPool.reclaim(ptr);
    }

    bool FEQuickHull::addPointToFace(typename MeshBuilder::Face& f, size_t pointIndex)
    {
        const double D =
            getSignedDistanceToPlane(originalVertexData[pointIndex], f.P);
        if (D > 0 && D * D > epsilonSquared * f.P.sqrNLength)
        {
            if (!f.pointsOnPositiveSide)
            {
                f.pointsOnPositiveSide = getIndexVectorFromPool();
            }
            f.pointsOnPositiveSide->push_back(pointIndex);
            if (D > f.mostDistantPointDist)
            {
                f.mostDistantPointDist = D;
                f.mostDistantPoint     = pointIndex;
            }
            return true;
        }
        return false;
    }

    // 封装：用给定的顶点数据调用 FEQuickHull 算法来构建
    // Impl
    void FEManifold::Impl::Hull(ViewVec3s vertPos)
    {
        size_t numVert = vertPos.size();
        if (numVert < 4)
        {
            _status = Error::InvalidConstruction;
            return;
        }

        FEQuickHull qh(vertPos);
        std::tie(_halfedge, _vertPos) = qh.buildMesh();
        CalculateBBox();
        SetEpsilon();
        CalculateNormals();
        InitializeOriginal();
        Finish();
        CreateFaces();
    }

}