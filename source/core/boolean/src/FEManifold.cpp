#include    <algorithm>
#include    <map>
#include    <numeric>

#include    "./FEBoolean3.h"
#include    "./FECsgNode.h"
#include    "./FEImpl.h"
#include    "./FEParallel.h"

namespace   FE
{
    ExecutionParams manifoldParams;

    using FuncProp = std::function<void(double*, vec3, const double*)>;
    /// <summary>
    /// 为每个三角形调用属性生成函数，写入新的属性数据的并行仿函数
    /// </summary>
    struct UpdateProperties
    {
        double*         _properties;
        const int       _numProp;
        const double*   _oldProperties;
        const int       _numOldProp;
        const vec3*     _vertPos;
        const ivec3*    _triProperties;
        const Halfedge* _halfedges;
        FuncProp        _propFunc;

        /// <summary>
        /// 对该三角形的三个属性顶点调用属性生成函数
        /// </summary>
        /// <param name="tri">三角形索引</param>
        void operator()(int tri)
        {
            for (int i : {0, 1, 2})
            {
                const int vert     = _halfedges[3 * tri + i]._startVert;
                const int propVert = _triProperties[tri][i];

                _propFunc(_properties + _numProp * propVert, _vertPos[vert], _oldProperties + _numOldProp * propVert);
            }
        }
    };

    /// <summary>
    /// 构造一个用于切割的半空间流形
    /// </summary>
    /// <param name="bBox">需要覆盖的包围盒</param>
    /// <param name="normal">切割平面的法线方向</param>
    /// <param name="originOffset">平面沿法线方向到原点的距离</param>
    /// <returns>表示半空间的流形</returns>
    /// <remarks>生成足够大的立方体并旋转，使其一个面恰好位于指定平面上</remarks>
    FEManifold Halfspace(Box bBox, vec3 normal, double originOffset)
    {
        normal          = glm::normalize(normal);
        FEManifold cutter = FEManifold::Cube(vec3(2.0), true).Translate({1.0, 0.0, 0.0});
        double   size   = glm::length(bBox.Center() - normal * originOffset) +
                      0.5 * glm::length(bBox.Size());
        cutter      = cutter.Scale(vec3(size)).Translate({originOffset, 0.0, 0.0});
        double yDeg = degrees(-std::asin(normal.z));
        double zDeg = degrees(std::atan2(normal.y, normal.x));
        return cutter.Rotate(0.0, yDeg, zDeg);
    }

    /// <summary>
    /// 将流形实现转换为指定精度与索引类型的 MeshGL 数据
    /// </summary>
    /// <typeparam name="Precision">顶点属性的数值精度</typeparam>
    /// <typeparam name="I">索引类型</typeparam>
    /// <param name="_impl">待转换的流形实现</param>
    /// <param name="normalIdx">法线属性的起始通道，小于 0 时不更新法线</param>
    /// <returns>转换后的网格数据</returns>
    template<typename Precision, typename I>
    MeshGLP<Precision, I> GetMeshGLImpl(const FE::FEManifold::Impl& _impl, int normalIdx)
    {
        ZoneScoped;
        const int numProp = (int)_impl.NumProp();
        const int numVert = (int)_impl.NumPropVert();
        const int numTri  = (int)_impl.NumTri();

        const bool isOriginal    = _impl._meshRelation.originalID >= 0;
        const bool updateNormals = !isOriginal && normalIdx >= 0;

        MeshGLP<Precision, I> out;
        out.numProp   = 3 + numProp;
        out.tolerance = (Precision)_impl._tolerance;
        if (std::is_same<Precision, float>::value)
            out.tolerance = std::max(out.tolerance, static_cast<Precision>(std::numeric_limits<float>::epsilon() * _impl._bBox.Scale()));
        out.triVerts.resize(3 * numTri);

        const int numHalfedge = (int)_impl._halfedgeTangent.size();
        out.halfedgeTangent.resize(4 * numHalfedge);
        for (int i = 0; i < numHalfedge; ++i)
        {
            const vec4 t                   = _impl._halfedgeTangent[i];
            out.halfedgeTangent[4 * i + 0] = (float)t.x;
            out.halfedgeTangent[4 * i + 1] = (float)t.y;
            out.halfedgeTangent[4 * i + 2] = (float)t.z;
            out.halfedgeTangent[4 * i + 3] = (float)t.w;
        }
        // 将三角形排序分成若干连续段(run)
        out.faceID.resize(numTri);
        std::vector<int> triNew2Old(numTri);
        std::iota(triNew2Old.begin(), triNew2Old.end(), 0);
        FETArrayView<const TriRef> triRef = _impl._meshRelation.triRef;
        // 不要对原始网格排序 - 保持其原有顺序
        if (!isOriginal)
        {
            std::sort(triNew2Old.begin(), triNew2Old.end(), [triRef](int a, int b)
                      { return triRef[a].originalID == triRef[b].originalID
                                   ? triRef[a].meshID < triRef[b].meshID
                                   : triRef[a].originalID < triRef[b].originalID; });
        }

        std::vector<mat3d> runNormalTransform;
        auto              addRun = [updateNormals, isOriginal](
                          MeshGLP<Precision, I>& out,
                          std::vector<mat3d>& runNormalTransform, int tri,
                          const FE::FEManifold::Impl::Relation& rel)
        {
            out.runIndex.push_back(3 * tri);
            out.runOriginalID.push_back(rel.originalID);
            if (updateNormals)
            {
                runNormalTransform.push_back(NormalTransform(rel.transform) * (rel.backSide ? -1.0 : 1.0));
            }
            if (!isOriginal)
            {
                for (const int col : {0, 1, 2, 3})
                {
                    for (const int row : {0, 1, 2})
                    {
                        out.runTransform.push_back((float)rel.transform[col][row]);
                    }
                }
            }
        };

        auto meshIDtransform = _impl._meshRelation.meshIDtransform;
        int  lastID          = -1;
        for (int tri = 0; tri < numTri; ++tri)
        {
            const int  oldTri = triNew2Old[tri];
            const auto _ref   = triRef[oldTri];
            const int  meshID = _ref.meshID;
            out.faceID[tri]   = _ref.tri;
            for (const int i : {0, 1, 2})
                out.triVerts[3 * tri + i] = _impl._halfedge[3 * oldTri + i]._startVert;

            if (meshID != lastID)
            {
                FE::FEManifold::Impl::Relation rel;
                auto                               it = meshIDtransform.find(meshID);
                if (it != meshIDtransform.end())
                    rel = it->second;
                addRun(out, runNormalTransform, tri, rel);
                meshIDtransform.erase(meshID);
                lastID = meshID;
            }
        }
        // 为未对输出贡献任何面的原始网格补充对应的段
        for (const auto& pair : meshIDtransform)
        {
            addRun(out, runNormalTransform, numTri, pair.second);
        }
        out.runIndex.push_back(3 * numTri);

        // 无属性时提前返回
        if (numProp == 0)
        {
            out.vertProperties.resize(3 * numVert);
            for (int i = 0; i < numVert; ++i)
            {
                const vec3 v                  = _impl._vertPos[i];
                out.vertProperties[3 * i]     = (float)v.x;
                out.vertProperties[3 * i + 1] = (float)v.y;
                out.vertProperties[3 * i + 2] = (float)v.z;
            }
            return out;
        }
        // 拆分具有不同属性的重复顶点
        std::vector<int>                vert2idx(_impl.NumVert(), -1);
        std::vector<std::vector<ivec2>> vertPropPair(_impl.NumVert());
        out.vertProperties.reserve(numVert * static_cast<size_t>(out.numProp));

        for (size_t run = 0; run < out.runOriginalID.size(); ++run)
        {
            for (size_t tri = out.runIndex[run] / 3; tri < out.runIndex[run + 1] / 3; ++tri)
            {
                const ivec3 triProp = _impl._meshRelation.triProperties[triNew2Old[tri]];
                for (const int ii : {0, 1, 2})
                {
                    const int prop   = triProp[ii];
                    const int vert   = (int)out.triVerts[3 * tri + ii];
                    auto&     bin    = vertPropPair[vert];
                    bool      bFound = false;
                    for (const auto& b : bin)
                    {
                        if (b.x == prop)
                        {
                            bFound                     = true;
                            out.triVerts[3 * tri + ii] = b.y;
                            break;
                        }
                    }
                    if (bFound)
                        continue;
                    const int idx              = (int)(out.vertProperties.size() / out.numProp);
                    out.triVerts[3 * tri + ii] = idx;
                    bin.push_back({prop, idx});

                    for (int p : {0, 1, 2})
                    {
                        out.vertProperties.push_back((float)_impl._vertPos[vert][p]);
                    }
                    for (int p = 0; p < numProp; ++p)
                    {
                        out.vertProperties.push_back((float)_impl._meshRelation.properties[prop * numProp + p]);
                    }

                    if (updateNormals)
                    {
                        vec3      normal;
                        const int start = (int)(out.vertProperties.size() - out.numProp);
                        for (int i : {0, 1, 2})
                        {
                            normal[i] = out.vertProperties[start + 3 + normalIdx + i];
                        }
                        normal = glm::normalize(runNormalTransform[run] * normal);
                        for (int i : {0, 1, 2})
                        {
                            out.vertProperties[start + 3 + normalIdx + i] = (Precision)normal[i];
                        }
                    }

                    if (vert2idx[vert] == -1)
                    {
                        vert2idx[vert] = idx;
                    }
                    else
                    {
                        out.mergeFromVert.push_back(idx);
                        out.mergeToVert.push_back(vert2idx[vert]);
                    }
                }
            }
        }
        return out;
    }

    FEManifold::FEManifold()
        : pNode_{std::make_shared<FECsgLeafNode>()}
    {
    }
    FEManifold::~FEManifold() = default;

    FEManifold::FEManifold(FEManifold&&) noexcept = default;

    FEManifold& FEManifold::operator=(FEManifold&&) noexcept = default;

    FEManifold::FEManifold(const FEManifold& other)
        : pNode_(other.pNode_)
    {
    }

    FEManifold::FEManifold(std::shared_ptr<FECsgNode> pNode)
        : pNode_(pNode)
    {
    }

    FEManifold::FEManifold(std::shared_ptr<Impl> _pImpl)
        : pNode_(std::make_shared<FECsgLeafNode>(_pImpl))
    {
    }

    FEManifold FEManifold::Invalid()
    {
        auto _pImpl     = std::make_shared<Impl>();
        _pImpl->_status = Error::InvalidConstruction;
        return FEManifold(_pImpl);
    }

    FEManifold& FEManifold::operator=(const FEManifold& other)
    {
        if (this != &other)
        {
            pNode_ = other.pNode_;
        }
        return *this;
    }

    FECsgLeafNode& FEManifold::GetCsgLeafNode() const
    {
        if (pNode_->GetNodeType() != FECsgNodeType::Leaf)
        {
            pNode_ = pNode_->ToLeafNode();
        }
        return *std::static_pointer_cast<FECsgLeafNode>(pNode_);
    }

    FEManifold::FEManifold(const MeshGL& meshGL)
        : pNode_(std::make_shared<FECsgLeafNode>(std::make_shared<Impl>(meshGL)))
    {
    }

    FEManifold::FEManifold(const MeshGL64& meshGL64)
        : pNode_(std::make_shared<FECsgLeafNode>(std::make_shared<Impl>(meshGL64)))
    {
    }

    MeshGL FEManifold::GetMeshGL(int normalIdx) const
    {
        const Impl& _impl = *GetCsgLeafNode().GetImpl();
        return GetMeshGLImpl<float, uint32_t>(_impl, normalIdx);
    }

    MeshGL64 FEManifold::GetMeshGL64(int normalIdx) const
    {
        const Impl& _impl = *GetCsgLeafNode().GetImpl();
        return GetMeshGLImpl<double, uint64_t>(_impl, normalIdx);
    }

    bool FEManifold::IsEmpty() const
    {
        return GetCsgLeafNode().GetImpl()->IsEmpty();
    }

    FEManifold::Error FEManifold::Status() const
    {
        return GetCsgLeafNode().GetImpl()->_status;
    }
    size_t FEManifold::NumVert() const
    {
        return GetCsgLeafNode().GetImpl()->NumVert();
    }
    size_t FEManifold::NumEdge() const
    {
        return GetCsgLeafNode().GetImpl()->NumEdge();
    }
    size_t FEManifold::NumTri() const
    {
        return GetCsgLeafNode().GetImpl()->NumTri();
    }

    size_t FEManifold::NumProp() const
    {
        return GetCsgLeafNode().GetImpl()->NumProp();
    }

    size_t FEManifold::NumPropVert() const
    {
        return GetCsgLeafNode().GetImpl()->NumPropVert();
    }

    Box FEManifold::BoundingBox() const
    {
        return GetCsgLeafNode().GetImpl()->_bBox;
    }

    /// <summary>
    /// 返回该流形顶点的 epsilon 值,它跟踪了导致当前状态的所有变换与运算
    /// 过程中累积的近似舍入误差。该值即定义
    /// [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid)
    /// 的 &epsilon;。
    /// </summary>
    double FEManifold::GetEpsilon() const
    {
        return GetCsgLeafNode().GetImpl()->_epsilon;
    }

    double FEManifold::GetTolerance() const
    {
        return GetCsgLeafNode().GetImpl()->_tolerance;
    }

    FEManifold FEManifold::SetTolerance(double tolerance) const
    {
        auto _impl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        if (tolerance > _impl->_tolerance)
        {
            _impl->_tolerance = tolerance;
            _impl->CreateFaces();
            _impl->SimplifyTopology();
            _impl->Finish();
        }
        else
        {
            // 减小容差时,需要确保它仍然至少
            // 等于 epsilon。
            _impl->_tolerance = std::max(_impl->_epsilon, tolerance);
        }
        return FEManifold(_impl);
    }

    int FEManifold::Genus() const
    {
        int chi = int(NumVert() - NumEdge() + NumTri());
        return 1 - chi / 2;
    }

    double FEManifold::SurfaceArea() const
    {
        return GetCsgLeafNode().GetImpl()->GetProperty(Impl::Property::SurfaceArea);
    }

    double FEManifold::Volume() const
    {
        return GetCsgLeafNode().GetImpl()->GetProperty(Impl::Property::Volume);
    }

    /// <summary>
    /// 若此网格是原始网格,则返回其 meshID,该 ID 可供
    /// 生成物流形的 MeshRelation 引用。若此流形是生成物,则
    /// 返回 -1。
    /// </summary>
    int FEManifold::OriginalID() const
    {
        return GetCsgLeafNode().GetImpl()->_meshRelation.originalID;
    }

    /// <summary>
    /// 这会移除指向祖先网格的所有关联(originalID、faceID、transform),
    /// 并将新流形标记为原始网格。它还会塌缩共线边
    /// - 在 originalID 发生变化的边界处这些边不会被塌缩,因此
    /// 重置后可能使平面进一步简化。
    /// </summary>
    FEManifold FEManifold::AsOriginal() const
    {
        auto oldImpl = GetCsgLeafNode().GetImpl();
        if (oldImpl->_status != Error::NoError)
        {
            auto newImpl     = std::make_shared<Impl>();
            newImpl->_status = oldImpl->_status;
            return FEManifold(std::make_shared<FECsgLeafNode>(newImpl));
        }
        auto newImpl = std::make_shared<Impl>(*oldImpl);
        newImpl->InitializeOriginal();
        newImpl->CreateFaces();
        newImpl->SimplifyTopology();
        newImpl->Finish();
        newImpl->InitializeOriginal(true);
        return FEManifold(std::make_shared<FECsgLeafNode>(newImpl));
    }

    /// <summary>
    /// 返回 n 个连续且唯一的新 mesh ID 中的第一个,用于标记一组
    /// 三角形,使其在后续运算后仍可被查到。将其赋值给
    /// MeshGL.runOriginalID 向量。
    /// </summary>
    uint32_t FEManifold::ReserveIDs(uint32_t n)
    {
        return FEManifold::Impl::ReserveIDs(n);
    }

    /// <summary>
    /// 三角形法向量在运算过程中会被保存而非重新计算,以避免舍入误差。
    /// 此函数检查三角形是否仍与其法向量在 Precision() 范围内
    /// 相匹配。
    /// </summary>
    bool FEManifold::MatchesTriNormals() const
    {
        return GetCsgLeafNode().GetImpl()->MatchesTriNormals();
    }

    size_t FEManifold::NumDegenerateTris() const
    {
        return GetCsgLeafNode().GetImpl()->NumDegenerateTris();
    }

    size_t FEManifold::NumOverlaps(const FEManifold& other) const
    {
        FESparseIndices overlaps     = GetCsgLeafNode().GetImpl()->EdgeCollisions(*other.GetCsgLeafNode().GetImpl());
        int           num_overlaps = (int)overlaps.size();

        overlaps = other.GetCsgLeafNode().GetImpl()->EdgeCollisions(*GetCsgLeafNode().GetImpl());
        return num_overlaps + overlaps.size();
    }

    /// <summary>
    /// 在空间中平移该流形。此操作可以链式调用。变换会被
    /// 合并并惰性应用。
    ///
    /// @param v 要加到每个顶点上的向量。
    /// </summary>
    FEManifold FEManifold::Translate(vec3 v) const
    {
        return FEManifold(pNode_->Translate(v));
    }

    /// <summary>
    /// 在空间中缩放该流形。此操作可以链式调用。变换会被
    /// 合并并惰性应用。
    ///
    /// @param v 每个顶点按分量分别乘以的向量。
    /// </summary>
    FEManifold FEManifold::Scale(vec3 v) const
    {
        return FEManifold(pNode_->Scale(v));
    }

    /// <summary>
    /// 对流形施加欧拉角旋转,先绕 X 轴,再绕 Y 轴,最后绕 Z 轴,单位为度。
    /// 使用度是为了尽量减小舍入误差,并对 90 度的整数倍
    /// 完全消除该误差。此外,当变换仅按 90 度整数倍旋转时,
    /// 会使用更高效的代码路径来更新流形。此操作可以链式调用,
    /// 且变换会被合并,
    /// 并在之后惰性应用。
    ///
    /// @param xDegrees 第一次旋转,绕 X 轴的度数。
    /// @param yDegrees 第二次旋转,绕 Y 轴的度数。
    /// @param zDegrees 第三次旋转,绕 Z 轴的度数。
    /// </summary>
    FEManifold FEManifold::Rotate(double xDegrees, double yDegrees,
                              double zDegrees) const
    {
        return FEManifold(pNode_->Rotate(xDegrees, yDegrees, zDegrees));
    }

    /// <summary>
    /// 在空间中变换该流形。前三列构成 3x3 的矩阵
    /// 变换,最后一列是平移向量。此操作可以
    /// 链式调用。变换会被合并并惰性应用。
    ///
    /// @param m 要应用到所有顶点的仿射变换矩阵。
    /// </summary>
    FEManifold FEManifold::Transform(const mat3x4& m) const
    {
        return FEManifold(pNode_->Transform(m));
    }

    /// <summary>
    /// 按给定法向量的单位形式所描述的平面镜像该流形。
    /// 若法向量长度为零,则返回一个空流形。
    /// 此操作可以链式调用。变换会被合并并
    /// 惰性应用。
    ///
    /// @param normal 用于镜像的平面法向量
    /// </summary>
    FEManifold FEManifold::Mirror(vec3 normal) const
    {
        if (glm::length(normal) == 0.)
        {
            return FEManifold();
        }
        auto   n = glm::normalize(normal);
        mat3x4 m(mat3d(1.0) - 2.0 * glm::outerProduct(n, n));
        m[3] = vec3();
        return FEManifold(pNode_->Transform(m));
    }

    /// <summary>
    /// 此函数不改变拓扑,但允许按照任意输入函数
    /// 移动顶点。很容易构造出把几何上合法的物体扭曲成
    /// 自相重叠物体的函数,但这里并不做检查,
    /// 因此需要用户自行判断,
    /// 谨慎选择其函数。
    ///
    /// @param warpFunc 修改给定顶点位置的函数。
    /// </summary>
    FEManifold FEManifold::Warp(std::function<void(vec3&)> warpFunc) const
    {
        auto oldImpl = GetCsgLeafNode().GetImpl();
        if (oldImpl->_status != Error::NoError)
        {
            auto pImpl     = std::make_shared<Impl>();
            pImpl->_status = oldImpl->_status;
            return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
        }
        auto pImpl = std::make_shared<Impl>(*oldImpl);
        pImpl->Warp(warpFunc);
        return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
    }

    /// <summary>
    /// 与 FEManifold::Warp 相同,但调用 warpFunc 时传入
    /// 一个 FETArrayView(大致等价于 std::span),
    /// 它指向所有需要原地修改的 vec3 元素
    ///
    /// @param warpFunc 修改多个顶点位置的函数。
    /// </summary>
    FEManifold FEManifold::WarpBatch(
        std::function<void(FETArrayView<vec3>)> warpFunc) const
    {
        auto oldImpl = GetCsgLeafNode().GetImpl();
        if (oldImpl->_status != Error::NoError)
        {
            auto pImpl     = std::make_shared<Impl>();
            pImpl->_status = oldImpl->_status;
            return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
        }
        auto pImpl = std::make_shared<Impl>(*oldImpl);
        pImpl->WarpBatch(warpFunc);
        return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
    }

    FEManifold FEManifold::SetProperties(int numProp, std::function<void(double* newProp, vec3 position, const double* oldProp)> propFunc) const
    {
        auto                 pImpl         = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        const int            oldNumProp    = (int)NumProp();
        const FETArray<double> oldProperties = pImpl->_meshRelation.properties;

        auto& triProperties = pImpl->_meshRelation.triProperties;
        if (numProp == 0)
        {
            triProperties.resize(0);
            pImpl->_meshRelation.properties.resize(0);
        }
        else
        {
            if (triProperties.size() == 0)
            {
                const int numTri = (int)NumTri();
                triProperties.resize(numTri);
                for (int i = 0; i < numTri; ++i)
                {
                    for (const int j : {0, 1, 2})
                    {
                        triProperties[i][j] = pImpl->_halfedge[3 * i + j]._startVert;
                    }
                }
                pImpl->_meshRelation.properties = FETArray<double>(numProp * NumVert(), 0);
            }
            else
            {
                pImpl->_meshRelation.properties = FETArray<double>(numProp * NumPropVert(), 0);
            }
            for_each_n(
                propFunc == nullptr ? ExecutionPolicy::Par : ExecutionPolicy::Seq,
                countAt(0), NumTri(),
                UpdateProperties(
                    {pImpl->_meshRelation.properties.data(), numProp, oldProperties.data(), oldNumProp, pImpl->_vertPos.data(), triProperties.data(), pImpl->_halfedge.data(), propFunc == nullptr ? [](double* newProp, vec3 position, const double* oldProp)
                                                                                                                                                                                   {
                                                                                                                                                                                       (void*)oldProp;
                                                                                                                                                                                       (void*)&position;
                                                                                                                                                                                       *newProp = 0;
                                                                                                                                                                                   }
                                                                                                                                                                                                   : propFunc}));
        }
        pImpl->_meshRelation.numProp = numProp;
        return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
    }

    /// <summary>
    /// 曲率是曲率半径的倒数,其符号规定为
    /// 正表示凸、负表示凹。流形上任意一点存在两个正交的
    /// 主曲率,分别取最大值和
    /// 最小值。高斯曲率是二者之积,而平均
    /// 曲率是二者之和。此处为每个顶点近似计算它们,并
    /// 作为顶点属性写入指定通道。
    ///
    /// @param gaussianIdx 用于存放高斯
    /// 曲率的属性通道索引。索引 < 0 时将被忽略(不写入任何内容)。属性集
    /// 会自动扩展以包含指定的通道索引。
    ///
    /// @param meanIdx 用于存放平均
    /// 曲率的属性通道索引。索引 < 0 时将被忽略(不写入任何内容)。属性集
    /// 会自动扩展以包含指定的通道索引。
    /// </summary>
    FEManifold FEManifold::CalculateCurvature(int gaussianIdx, int meanIdx) const
    {
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        pImpl->CalculateCurvature(gaussianIdx, meanIdx);
        return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
    }

    /// <summary>
    /// 填充由网格几何计算得到的法向量顶点属性。
    /// 由三个或更多三角形组成的平面将保持为平面。
    ///
    /// @param normalIdx 用于存放法向量 X 分量的属性通道。
    /// X、Y、Z 三个通道依次排列。属性集
    /// 会自动扩展,使 NumProp 至少
    /// 为 normalIdx + 3。
    ///
    /// @param minSharpAngle 夹角大于此值的任何边都
    /// 保持尖锐,即该边两侧获得不同的法向量
    /// 属性。默认没有尖锐边,所有法向量共享。若取值为
    /// 零,则模型呈多面体效果,所有法向量与其三角形法向量一致,
    /// 但此时更好的做法是完全不计算法向量。
    /// </summary>
    FEManifold FEManifold::CalculateNormals(int normalIdx, double minSharpAngle) const
    {
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        pImpl->SetNormals(normalIdx, minSharpAngle);
        return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
    }

    /// <summary>
    /// 通过填充半边切线向量来光顺流形。在调用 Refine 或
    /// RefineToLength 对曲面进行插值之前,几何形状保持不变。
    /// 此版本使用提供的顶点法向量属性来定义切线向量。
    /// 由两个共面三角形组成的面会被标记为四边形,
    /// 而由三个或更多三角形组成的面将保持平面。
    ///
    /// @param normalIdx 法向量的第一个属性通道。NumProp 必须
    /// 至少为 normalIdx + 3。若某顶点存在多个不一致的法向量,
    /// 则会形成尖锐边。
    /// </summary>
    FEManifold FEManifold::SmoothByNormals(int normalIdx) const
    {
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        if (!IsEmpty())
        {
            pImpl->CreateTangents(normalIdx);
        }
        return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
    }

    /// <summary>
    /// 通过填充半边切线向量来光顺流形。在调用 Refine 或
    /// RefineToLength 对曲面进行插值之前,几何形状保持不变。
    /// 此版本使用三角形几何与伪法向量
    /// 来定义切线向量。由两个共面三角形组成的面
    /// 会被标记为四边形。
    ///
    /// @param minSharpAngle 单位为度,默认 60。夹角大于
    /// 此值的边将保持尖锐。其余边会被光顺至 G1 连续,
    /// 但需注意由三个或更多三角形组成的平面始终
    /// 保持平整。取值为零时模型呈多面体效果,但此时
    /// 光顺没有意义。
    ///
    /// @param minSmoothness 取值范围:0 - 1,默认 0。应用到尖锐
    /// 角度上的光顺程度。默认给出硬边,而大于 0 的值会
    /// 在这些尖锐边上生成小圆角。取值为 1 等价于 minSharpAngle 取
    /// 180 - 此时所有边都会平滑。
    /// </summary>
    FEManifold FEManifold::SmoothOut(double minSharpAngle, double minSmoothness) const
    {
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        if (!IsEmpty())
        {
            if (minSmoothness == 0)
            {
                const int      numProp       = pImpl->_meshRelation.numProp;
                FETArray<double> properties    = pImpl->_meshRelation.properties;
                FETArray<ivec3>  triProperties = pImpl->_meshRelation.triProperties;
                pImpl->SetNormals(0, minSharpAngle);
                pImpl->CreateTangents(0);
                pImpl->_meshRelation.numProp = numProp;
                pImpl->_meshRelation.properties.swap(properties);
                pImpl->_meshRelation.triProperties.swap(triProperties);
            }
            else
            {
                pImpl->CreateTangents(pImpl->SharpenEdges(minSharpAngle, minSmoothness));
            }
        }
        return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
    }

    /// <summary>
    /// 通过将每条边均分为 n 段来提高网格密度。
    /// 例如,n = 2 时每个三角形会被分成 4 个三角形。四边形
    /// 会忽略其内部三角形的角平分线。除非 Mesh/FEManifold 指定了
    /// halfedgeTangents(例如由 Smooth() 构造函数生成),否则这些顶点都共面
    /// (并且不会被立即塌缩);在指定了切线的情况下,
    /// 新顶点会按照其重心坐标移动到
    /// 插值曲面上。
    ///
    /// @param n 每条边要分成的段数。必须 > 1。
    /// </summary>
    FEManifold FEManifold::Refine(int n) const
    {
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        if (n > 1)
        {
            pImpl->Refine([n](vec3, vec4, vec4)
                          { return n - 1; });
        }
        return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
    }

    /// <summary>
    /// 通过将每条边拆成大致等于输入长度的若干段来提高网格
    /// 密度。还会添加内部顶点,以使三角剖分的其余边
    /// 也保持大致相同的长度。若存在 halfedgeTangents
    /// (例如由 Smooth() 构造函数生成),新顶点会按照其重心坐标
    /// 移动到插值曲面上。四边形
    /// 会忽略其内部三角形的角平分线。
    ///
    /// @param length 边将被拆分成的长度。
    /// </summary>
    FEManifold FEManifold::RefineToLength(double length) const
    {
        length     = std::abs(length);
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        pImpl->Refine([length](vec3 edge, vec4, vec4)
                      { return static_cast<int>(glm::length(edge) / length); });
        return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
    }

    /// <summary>
    /// 通过将每条边拆成若干段来提高网格密度,使得
    /// 结果三角形上的任意一点大致都在由切线向量定义的
    /// 光滑曲面容差范围内。这意味着曲率大的
    /// 区域会比更平滑的区域划分得更细。若
    /// 不存在 halfedgeTangents,结果就只是原网格的
    /// 副本。四边形会忽略其内部三角形的角平分线。
    ///
    /// @param tolerance 所生成的多面体网格与精确光滑曲面之间
    /// 期望的最大距离。所有顶点都精确位于
    /// 曲面上,仅存在舍入误差。
    /// </summary>
    FEManifold FEManifold::RefineToTolerance(double tolerance) const
    {
        tolerance  = std::abs(tolerance);
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        if (!pImpl->_halfedgeTangent.empty())
        {
            pImpl->Refine(
                [tolerance](vec3 edge, vec4 tangentStart, vec4 tangentEnd)
                {
                    const vec3 edgeNorm = glm::normalize(edge);
                    // 权重启发式
                    const vec3 tStart = vec3(tangentStart);
                    const vec3 tEnd   = vec3(tangentEnd);
                    // 垂直于边
                    const vec3 start = tStart - edgeNorm * glm::dot(edgeNorm, tStart);
                    const vec3 end   = tEnd - edgeNorm * glm::dot(edgeNorm, tEnd);
                    // 圆弧结果,外加针对非圆弧曲线的启发式项
                    const double d = 0.5 * (glm::length(start) + glm::length(end)) +
                                     glm::length(start - end);
                    return static_cast<int>(std::sqrt(3 * d / (4 * tolerance)));
                },
                true);
        }
        return FEManifold(std::make_shared<FECsgLeafNode>(pImpl));
    }

    /// <summary>
    /// 本库的核心操作:布尔运算通过计算两个流形的交集并移除
    /// 未使用的部分,把两个流形合并为另一个流形。
    /// [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid)
    /// 的输入将产生 &epsilon;-valid 的输出。
    /// &epsilon;-invalid 的输入可能导致
    /// 三角剖分失败。
    ///
    /// 若任一输入为空或其包围盒互不重叠,这些操作
    /// 会优化为近乎瞬时返回结果。
    ///
    /// @param second 另一个流形。
    /// @param op 要执行的运算类型。
    /// </summary>
    FEManifold FEManifold::Boolean(const FEManifold& second, OpType op) const
    {
        return FEManifold(pNode_->Boolean(second.pNode_, op));
    }

    /// <summary>
    /// 对一组流形执行指定的布尔运算。若为
    /// Subtract,则把尾部所有流形从头部流形中减去。
    /// </summary>
    FEManifold FEManifold::BatchBoolean(const std::vector<FEManifold>& manifolds, OpType op)
    {
        if (manifolds.size() == 0)
            return FEManifold();
        else if (manifolds.size() == 1)
            return manifolds[0];
        std::vector<std::shared_ptr<FECsgNode>> children;
        children.reserve(manifolds.size());
        for (const auto& m : manifolds)
            children.push_back(m.pNode_);
        return FEManifold(std::make_shared<FECsgOpNode>(children, op));
    }

    /// <summary>
    /// 布尔并集的简写。
    /// </summary>
    FEManifold FEManifold::operator+(const FEManifold& Q) const
    {
        return Boolean(Q, OpType::Add);
    }

    /// <summary>
    /// 布尔并集赋值的简写。
    /// </summary>
    FEManifold& FEManifold::operator+=(const FEManifold& Q)
    {
        *this = *this + Q;
        return *this;
    }

    /// <summary>
    /// 布尔差集的简写。
    /// </summary>
    FEManifold FEManifold::operator-(const FEManifold& Q) const
    {
        return Boolean(Q, OpType::Subtract);
    }

    /// <summary>
    /// 布尔差集赋值的简写。
    /// </summary>
    FEManifold& FEManifold::operator-=(const FEManifold& Q)
    {
        *this = *this - Q;
        return *this;
    }

    /// <summary>
    /// 布尔交集的简写。
    /// </summary>
    FEManifold FEManifold::operator^(const FEManifold& Q) const
    {
        return Boolean(Q, OpType::Intersect);
    }

    /// <summary>
    /// 布尔交集赋值的简写。
    /// </summary>
    FEManifold& FEManifold::operator^=(const FEManifold& Q)
    {
        *this = *this ^ Q;
        return *this;
    }

    /// <summary>
    /// Split 使用切割流形把该流形切成两部分。
    /// 第一个结果是交集,第二个是差集。
    /// 这比分别执行二者更高效。
    ///
    /// @param cutter
    /// </summary>
    std::pair<FEManifold, FEManifold> FEManifold::Split(const FEManifold& cutter) const
    {
        auto impl1 = GetCsgLeafNode().GetImpl();
        auto impl2 = cutter.GetCsgLeafNode().GetImpl();

        FEBoolean3 boolean(*impl1, *impl2, OpType::Subtract);
        auto     result1 = std::make_shared<FECsgLeafNode>(
            std::make_unique<Impl>(boolean.Result(OpType::Intersect)));
        auto result2 = std::make_shared<FECsgLeafNode>(
            std::make_unique<Impl>(boolean.Result(OpType::Subtract)));
        return std::make_pair(FEManifold(result1), FEManifold(result2));
    }

    /// <summary>
    /// Split() 针对半空间的便捷版本。
    ///
    /// @param normal 该向量垂直于切割平面,其长度
    /// 无关紧要。第一个结果位于该向量方向一侧,第二个
    /// 结果位于相反一侧。
    /// @param originOffset 平面沿法向量方向到
    /// 原点的距离。
    /// </summary>
    std::pair<FEManifold, FEManifold> FEManifold::SplitByPlane(vec3 normal, double originOffset) const
    {
        return Split(Halfspace(BoundingBox(), normal, originOffset));
    }

    /// <summary>
    /// 与 SplitByPlane() 相同,但只计算并返回第一个
    /// 结果。
    ///
    /// @param normal 该向量垂直于切割平面,其长度
    /// 无关紧要。结果位于从平面出发沿该向量方向的一侧。
    /// @param originOffset 平面沿法向量方向到
    /// 原点的距离。
    /// </summary>
    FEManifold FEManifold::TrimByPlane(vec3 normal, double originOffset) const
    {
        return *this ^ Halfspace(BoundingBox(), normal, originOffset);
    }

    Polygons FEManifold::Slice(double height) const
    {
        return GetCsgLeafNode().GetImpl()->Slice(height);
    }

    Polygons FEManifold::Project() const
    {
        return GetCsgLeafNode().GetImpl()->Project();
    }

    ExecutionParams& ManifoldParams()
    {
        return manifoldParams;
    }

    FEManifold FEManifold::Hull(const std::vector<vec3>& pts)
    {
        std::shared_ptr<Impl> _impl = std::make_shared<Impl>();
        _impl->Hull(FETArray<vec3>(pts));
        return FEManifold(std::make_shared<FECsgLeafNode>(_impl));
    }

    FEManifold FEManifold::Hull() const
    {
        std::shared_ptr<Impl> _impl = std::make_shared<Impl>();
        _impl->Hull(GetCsgLeafNode().GetImpl()->_vertPos);
        return FEManifold(std::make_shared<FECsgLeafNode>(_impl));
    }

    FEManifold FEManifold::Hull(const std::vector<FEManifold>& manifolds)
    {
        return Compose(manifolds).Hull();
    }

    double FEManifold::MinGap(const FEManifold& other, double searchLength) const
    {
        auto intersect = *this ^ other;
        if (!intersect.IsEmpty())
            return 0.0;

        return GetCsgLeafNode().GetImpl()->MinGap(*other.GetCsgLeafNode().GetImpl(), searchLength);
    }
}