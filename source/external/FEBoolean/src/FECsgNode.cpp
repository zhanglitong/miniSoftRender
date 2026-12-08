#include    <algorithm>

#include    "./FEBoolean3.h"
#include    "./FECsgNode.h"
#include    "./FEImpl.h"
#include    "./FEParallel.h"

namespace   FE
{
    /// <summary>
    /// 按网格顶点数比较叶节点的仿函数，用于构建最小堆
    /// </summary>
    struct MeshCompare
    {
        /// <summary>
        /// 判断左操作数的顶点数是否少于右操作数
        /// </summary>
        /// <param name="a">左操作数叶节点</param>
        /// <param name="b">右操作数叶节点</param>
        /// <returns>若 a 的顶点数少于 b 则返回 true</returns>
        bool operator()(const CsgLeafNodePtr& a, const CsgLeafNodePtr& b)
        {
            return a->GetImpl()->NumVert() < b->GetImpl()->NumVert();
        }
    };

    CsgNodePtr FECsgNode::Boolean(const CsgNodePtr& second, OpType op)
    {
        if (second->GetNodeType() != FECsgNodeType::Leaf)
        {
            // "this" 不是 FECsgOpNode(它会重写 Boolean),但如果 "second" 是,
            // 且该运算满足交换律,则让它来构建这棵树。
            if ((op == OpType::Add || op == OpType::Intersect))
            {
                return std::static_pointer_cast<FECsgOpNode>(second)->Boolean(shared_from_this(), op);
            }
        }
        CsgNodePtrs children({shared_from_this(), second});
        return std::make_shared<FECsgOpNode>(children, op);
    }

    CsgNodePtr FECsgNode::Translate(const vec3& t) const
    {
        mat3x4 transform = mat3x4(1.0);
        transform[3] += t;
        return Transform(transform);
    }

    CsgNodePtr FECsgNode::Scale(const vec3& v) const
    {
        mat3x4 transform;
        for (int i : {0, 1, 2})
            transform[i][i] = v[i];
        return Transform(transform);
    }

    CsgNodePtr FECsgNode::Rotate(double xDegrees, double yDegrees, double zDegrees) const
    {
        mat3d   rX({1.0, 0.0, 0.0},                       //
                  {0.0, cosd(xDegrees), sind(xDegrees)}, //
                  {0.0, -sind(xDegrees), cosd(xDegrees)});
        mat3d   rY({cosd(yDegrees), 0.0, -sind(yDegrees)}, //
                  {0.0, 1.0, 0.0},                        //
                  {sind(yDegrees), 0.0, cosd(yDegrees)});
        mat3d   rZ({cosd(zDegrees), sind(zDegrees), 0.0},  //
                  {-sind(zDegrees), cosd(zDegrees), 0.0}, //
                  {0.0, 0.0, 1.0});
        mat3x4 transform(rZ * rY * rX);
        transform[3] = vec3();
        return Transform(transform);
    }

    FECsgLeafNode::FECsgLeafNode()
        : _pImpl(std::make_shared<FEManifold::Impl>())
    {
    }

    FECsgLeafNode::FECsgLeafNode(CImplPtr pImpl)
        : _pImpl(pImpl)
    {
    }

    FECsgLeafNode::FECsgLeafNode(CImplPtr pImpl, mat3x4 transform)
        : _pImpl(pImpl), _transform(transform)
    {
    }

    CImplPtr FECsgLeafNode::GetImpl() const
    {
        if (_transform == mat3x4(1.0))
            return _pImpl;
        _pImpl     = std::make_shared<const FEManifold::Impl>(_pImpl->Transform(_transform));
        _transform = mat3x4(1.0);
        return _pImpl;
    }

    CsgLeafNodePtr FECsgLeafNode::ToLeafNode() const
    {
        return std::make_shared<FECsgLeafNode>(*this);
    }

    CsgNodePtr FECsgLeafNode::Transform(const mat3x4& m) const
    {
        return std::make_shared<FECsgLeafNode>(_pImpl, m * Mat4(_transform));
    }

    FECsgNodeType FECsgLeafNode::GetNodeType() const
    {
        return FECsgNodeType::Leaf;
    }

    /// <summary>
    /// 将流形实现包装为叶节点
    /// </summary>
    /// <param name="_impl">待包装的流形实现</param>
    /// <returns>包含该实现的叶节点</returns>
    CsgLeafNodePtr ImplToLeaf(FEManifold::Impl&& _impl)
    {
        return std::make_shared<FECsgLeafNode>(std::make_shared<FEManifold::Impl>(_impl));
    }

    /// <summary>
    /// 对两个流形实现执行一次布尔运算并返回结果叶节点
    /// </summary>
    /// <param name="a">第一个流形实现</param>
    /// <param name="b">第二个流形实现</param>
    /// <param name="op">布尔运算类型</param>
    /// <returns>运算结果叶节点</returns>
    CsgLeafNodePtr SimpleBoolean(const FEManifold::Impl& a, const FEManifold::Impl& b, OpType op)
    {
        return ImplToLeaf(FEBoolean3(a, b, op).Result(op));
    }

    /// <summary>
    /// 对一组两两互不重叠的网格做高效并集。
    /// </summary>
    CsgLeafNodePtr FECsgLeafNode::Compose(const CsgLeafNodePtrs& nodes)
    {
        ZoneScoped;
        double           epsilon     = -1;
        double           tolerance   = -1;
        int              numVert     = 0;
        int              numEdge     = 0;
        int              numTri      = 0;
        int              numPropVert = 0;
        std::vector<int> vertIndices;
        std::vector<int> edgeIndices;
        std::vector<int> triIndices;
        std::vector<int> propVertIndices;
        int              numPropOut = 0;
        for (auto& node : nodes)
        {
            auto& impl = node->_pImpl;
            if (impl->_status != FEManifold::Error::NoError)
            {
                FEManifold::Impl _impl;
                _impl._status = impl->_status;
                return ImplToLeaf(std::move(_impl));
            }
            double nodeOldScale = impl->_bBox.Scale();
            double nodeNewScale = impl->_bBox.Transform(node->_transform).Scale();
            double nodeEpsilon  = impl->_epsilon;
            nodeEpsilon *= std::max(1.0, nodeNewScale / nodeOldScale);
            nodeEpsilon = std::max(nodeEpsilon, kPrecision * nodeNewScale);
            if (!std::isfinite(nodeEpsilon))
                nodeEpsilon = -1;
            epsilon   = std::max(epsilon, nodeEpsilon);
            tolerance = std::max(tolerance, impl->_tolerance);

            vertIndices.push_back(numVert);
            edgeIndices.push_back(numEdge * 2);
            triIndices.push_back(numTri);
            propVertIndices.push_back(numPropVert);
            numVert += (int)impl->NumVert();
            numEdge += (int)impl->NumEdge();
            numTri += (int)impl->NumTri();
            const int numProp = (int)impl->NumProp();
            numPropOut        = std::max(numPropOut, numProp);
            numPropVert += numProp == 0 ? 1 : int(impl->_meshRelation.properties.size() / numProp);
        }

        FEManifold::Impl combined;
        combined._epsilon   = epsilon;
        combined._tolerance = tolerance;
        combined._vertPos.resize(numVert);
        combined._halfedge.resize(2 * numEdge);
        combined._faceNormal.resize(numTri);
        combined._halfedgeTangent.resize(2 * numEdge);
        combined._meshRelation.triRef.resize(numTri);
        if (numPropOut > 0)
        {
            combined._meshRelation.numProp = numPropOut;
            combined._meshRelation.properties.resize(numPropOut * numPropVert, 0);
            combined._meshRelation.triProperties.resize(numTri);
        }
        auto policy = autoPolicy(numTri);

        // 如果已经针对每个节点做了并行,就不要再进行多线程复制,
        // 否则会略微损害性能
        if (nodes.size() > 1 && policy == ExecutionPolicy::Par)
            policy = ExecutionPolicy::Seq;

        for_each_n(nodes.size() > 1 ? ExecutionPolicy::Par : ExecutionPolicy::Seq, countAt(0), nodes.size(),
                   [&nodes, &vertIndices, &edgeIndices, &triIndices, &propVertIndices, numPropOut, &combined, policy](int i)
                   {
                       auto& node = nodes[i];
                       auto& impl = nodes[i]->_pImpl;

                       copy(impl->_halfedgeTangent.begin(), impl->_halfedgeTangent.end(), combined._halfedgeTangent.begin() + edgeIndices[i]);
                       const int nextVert = vertIndices[i];
                       const int nextEdge = edgeIndices[i];
                       const int nextFace = triIndices[i];
                       transform(impl->_halfedge.begin(),
                                 impl->_halfedge.end(),
                                 combined._halfedge.begin() + edgeIndices[i],
                                 [nextVert, nextEdge, nextFace](Halfedge edge)
                                 {
                                     edge._startVert += nextVert;
                                     edge._endVert += nextVert;
                                     edge._pairedHalfedge += nextEdge;
                                     return edge;
                                 });

                       if (numPropOut > 0)
                       {
                           auto start =
                               combined._meshRelation.triProperties.begin() + triIndices[i];
                           if (impl->NumProp() > 0)
                           {
                               auto&     triProp  = impl->_meshRelation.triProperties;
                               const int nextProp = propVertIndices[i];
                               transform(triProp.begin(), triProp.end(), start,
                                         [nextProp](ivec3 tri)
                                         {
                                             tri += nextProp;
                                             return tri;
                                         });

                               const int numProp = (int)impl->NumProp();
                               auto&     oldProp = impl->_meshRelation.properties;
                               auto&     newProp = combined._meshRelation.properties;
                               for (int p = 0; p < numProp; ++p)
                               {
                                   auto oldRange =
                                       StridedRange(oldProp.cbegin() + p, oldProp.cend(), numProp);
                                   auto newRange = StridedRange(
                                       newProp.begin() + numPropOut * propVertIndices[i] + p,
                                       newProp.end(), numPropOut);
                                   copy(oldRange.begin(), oldRange.end(), newRange.begin());
                               }
                           }
                           else
                           {
                               // 让所有三角形都指向同一个取值为零的新属性。
                               fill(start, start + impl->NumTri(),
                                    ivec3(propVertIndices[i]));
                           }
                       }

                       if (node->_transform == mat3x4(1.0))
                       {
                           copy(impl->_vertPos.begin(), impl->_vertPos.end(), combined._vertPos.begin() + vertIndices[i]);
                           copy(impl->_faceNormal.begin(), impl->_faceNormal.end(), combined._faceNormal.begin() + triIndices[i]);
                       }
                       else
                       {
                           // 无需对该节点直接应用变换,只需复制顶点
                           // 与面法线,并在遍历时即时应用变换
                           const mat3x4 transform    = node->_transform;
                           auto         vertPosBegin = TransformItr(
                               impl->_vertPos.begin(), [&transform](vec3 position)
                               { return transform * vec4(position, 1.0); });
                           mat3d normalTransform = glm::inverse(glm::transpose(mat3d(node->_transform)));
                           auto faceNormalBegin = TransformItr(impl->_faceNormal.begin(), TransformNormals({normalTransform}));
                           copy_n(vertPosBegin, impl->_vertPos.size(), combined._vertPos.begin() + vertIndices[i]);
                           copy_n(faceNormalBegin, impl->_faceNormal.size(), combined._faceNormal.begin() + triIndices[i]);

                           const bool invert = glm::determinant(mat3d(node->_transform)) < 0;
                           for_each_n(policy, countAt(0), impl->_halfedgeTangent.size(),
                                      TransformTangents{combined._halfedgeTangent,
                                                        edgeIndices[i], mat3d(node->_transform),
                                                        invert, impl->_halfedgeTangent,
                                                        impl->_halfedge});
                           if (invert)
                               for_each_n(policy, countAt(triIndices[i]), impl->NumTri(), FlipTris({combined._halfedge}));
                       }
                       // 由于这些节点可能是包含相同 meshID 的副本,因此
                       // 需要加上偏移量,使每个节点实例都获得
                       // 唯一的 meshID。
                       const int offset = i * FEManifold::Impl::_meshIDCounter;
                       transform(impl->_meshRelation.triRef.begin(),
                                 impl->_meshRelation.triRef.end(),
                                 combined._meshRelation.triRef.begin() + triIndices[i],
                                 [offset](TriRef _ref)
                                 {
                                     _ref.meshID += offset;
                                     return _ref;
                                 });
                   });

        for (size_t i = 0; i < nodes.size(); i++)
        {
            auto&     node   = nodes[i];
            auto&     impl   = node->_pImpl;
            const int offset = (int)i * FEManifold::Impl::_meshIDCounter;

            for (const auto& pair : impl->_meshRelation.meshIDtransform)
            {
                combined._meshRelation.meshIDtransform[pair.first + offset] = pair.second;
            }
        }

        // 需要移除小于容差的部件
        combined.SimplifyTopology();
        combined.Finish();
        combined.IncrementMeshIDs();
        return ImplToLeaf(std::move(combined));
    }

    /// <summary>
    /// 利用运算的交换律对一组节点执行高效的批量布尔运算
    /// </summary>
    /// <param name="operation">布尔运算类型，仅支持并集与交集</param>
    /// <param name="results">参与运算的叶节点集合，运算过程中会被消耗</param>
    /// <returns>批量运算结果叶节点</returns>
    /// <remarks>从较小的网格开始运算，以减少数据复制与处理开销</remarks>
    CsgLeafNodePtr BatchBoolean(OpType operation, CsgLeafNodePtrs& results)
    {
        ZoneScoped;
        DEBUG_ASSERT(operation != OpType::Subtract, logicErr,
                     "BatchBoolean doesn't support Difference.");
        // 常见情形
        if (results.size() == 0)
            return std::make_shared<FECsgLeafNode>();
        if (results.size() == 1)
            return results.front();
        if (results.size() == 2)
            return SimpleBoolean(*results[0]->GetImpl(), *results[1]->GetImpl(), operation);

        // 从较小的网格开始应用布尔运算
        // 这里假设对较小网格做布尔运算更快,
        // 因为需要复制和处理的数据更少
        auto cmpFn = MeshCompare();
        std::make_heap(results.begin(), results.end(), cmpFn);
        while (results.size() > 1)
        {
            std::pop_heap(results.begin(), results.end(), cmpFn);
            auto a = std::move(results.back());
            results.pop_back();
            std::pop_heap(results.begin(), results.end(), cmpFn);
            auto b = std::move(results.back());
            results.pop_back();
            // 布尔运算
            auto result = SimpleBoolean(*a->GetImpl(), *b->GetImpl(), operation);
            if (results.size() == 0)
                return result;
            results.push_back(result);
            std::push_heap(results.begin(), results.end(), cmpFn);
        }
        return results.front();
    }

    /// <summary>
    /// 尽可能通过 Compose 对一组节点执行高效的并集运算
    /// </summary>
    /// <param name="children">参与并集的叶节点集合，运算过程中会被消耗</param>
    /// <returns>并集运算结果叶节点</returns>
    /// <remarks>每轮最多处理 kMaxUnionSize 个节点，避免两两不重叠检测的平方级开销</remarks>
    CsgLeafNodePtr BatchUnion(CsgLeafNodePtrs& children)
    {
        ZoneScoped;
        // 不变式:children_ 是一个叶节点数组
        // kMaxUnionSize 是一个启发式上限,用于避免两两不重叠检测
        // 因 O(n^2) 复杂度而耗时过久。
        // 若子节点数量超过该上限,我们将按大小为
        // kMaxUnionSize 的块进行处理。
        constexpr size_t kMaxUnionSize = 1000;
        DEBUG_ASSERT(!children.empty(), logicErr,
                     "BatchUnion should not have empty children");
        while (children.size() > 1)
        {
            const size_t start = (children.size() > kMaxUnionSize)
                                     ? (children.size() - kMaxUnionSize)
                                     : 0;
            Boxs         boxes;
            boxes.reserve(children.size() - start);
            for (size_t i = start; i < children.size(); i++)
            {
                boxes.push_back(children[i]->GetImpl()->_bBox);
            }
            // 把子节点划分为若干互不相交的集合
            // 每个集合包含一组两两互不重叠的子节点
            std::vector<FETArray<size_t>> disjointSets;
            for (size_t i = 0; i < boxes.size(); i++)
            {
                auto lambda = [&boxes, i](const FETArray<size_t>& set)
                {
                    return std::find_if(set.begin(), set.end(), [&boxes, i](size_t j)
                                        { return boxes[i].DoesOverlap(boxes[j]); }) == set.end();
                };
                auto it = std::find_if(disjointSets.begin(), disjointSets.end(), lambda);
                if (it == disjointSets.end())
                {
                    disjointSets.push_back(std::vector<size_t>{i});
                }
                else
                {
                    it->push_back(i);
                }
            }
            // 对每个互不重叠的子节点集合执行 Compose
            CsgLeafNodePtrs impls;
            for (auto& set : disjointSets)
            {
                if (set.size() == 1)
                {
                    impls.push_back(children[start + set[0]]);
                }
                else
                {
                    CsgLeafNodePtrs tmp;
                    for (size_t j : set)
                    {
                        tmp.push_back(children[start + j]);
                    }
                    impls.push_back(FECsgLeafNode::Compose(tmp));
                }
            }

            children.erase(children.begin() + start, children.end());
            children.push_back(BatchBoolean(OpType::Add, impls));
            // 由于我们从后往前处理,应把它移到前面,而且新加入的
            // 子节点通常相当复杂
            std::swap(children.front(), children.back());
        }
        return children.front();
    }

    FECsgOpNode::FECsgOpNode()
    {
    }

    FECsgOpNode::FECsgOpNode(const CsgNodePtrs& children, OpType op)
        : impl_(children), _op(op)
    {
    }

    FECsgOpNode::~FECsgOpNode()
    {
        if (impl_.UseCount() == 1)
        {
            auto                                    _impl = impl_.GetGuard();
            std::vector<std::shared_ptr<FECsgOpNode>> toProcess;
            auto                                    handleChildren =
                [&toProcess](CsgNodePtrs& children)
            {
                while (!children.empty())
                {
                    // 移动到外部,这样收缩数组时不会触发递归析构
                    auto movedChild = std::move(children.back());
                    children.pop_back();
                    if (movedChild->GetNodeType() != FECsgNodeType::Leaf)
                        toProcess.push_back(
                            std::static_pointer_cast<FECsgOpNode>(std::move(movedChild)));
                }
            };
            handleChildren(*_impl);
            while (!toProcess.empty())
            {
                auto child = std::move(toProcess.back());
                toProcess.pop_back();
                if (impl_.UseCount() == 1)
                {
                    auto childImpl = child->impl_.GetGuard();
                    handleChildren(*childImpl);
                }
            }
        }
    }

    CsgNodePtr FECsgOpNode::Boolean(const CsgNodePtr& second, OpType op)
    {
        CsgNodePtrs children;
        children.push_back(shared_from_this());
        children.push_back(second);

        return std::make_shared<FECsgOpNode>(children, op);
    }

    CsgNodePtr FECsgOpNode::Transform(const mat3x4& m) const
    {
        auto node        = std::make_shared<FECsgOpNode>();
        node->impl_      = impl_;
        node->_transform = m * Mat4(_transform);
        node->_op        = _op;
        return node;
    }

    /// <summary>
    /// 深度优先展开 CSG 树时使用的显式栈帧
    /// </summary>
    struct CsgStackFrame
    {
        using Nodes = CsgLeafNodePtrs;

        bool                             finalize;
        OpType                           parent_op;
        mat3x4                           transform;
        Nodes*                           positive_dest;
        Nodes*                           negative_dest;
        std::shared_ptr<const FECsgOpNode> op_node;
        Nodes                            positive_children;
        Nodes                            negative_children;

        /// <summary>
        /// 构造栈帧
        /// </summary>
        /// <param name="finalize">是否处于收尾阶段</param>
        /// <param name="parent_op">父节点的运算类型</param>
        /// <param name="transform">累积的变换矩阵</param>
        /// <param name="positive_dest">正向子节点的输出位置</param>
        /// <param name="negative_dest">负向子节点的输出位置</param>
        /// <param name="op_node">当前处理的运算节点</param>
        CsgStackFrame(bool finalize, OpType parent_op, mat3x4 transform,
                      Nodes* positive_dest, Nodes* negative_dest,
                      std::shared_ptr<const FECsgOpNode> op_node)
            : finalize(finalize),
              parent_op(parent_op),
              transform(transform),
              positive_dest(positive_dest),
              negative_dest(negative_dest),
              op_node(op_node)
        {
        }
    };

    CsgLeafNodePtr FECsgOpNode::ToLeafNode() const
    {
        if (_cache != nullptr)
            return _cache;

        // 注意:这里确实需要指针,以避免在向显式栈压入元素后
        // 数组内的指针失效。
        // 使用 `shared_ptr` 是因为我们可能希望在仍引用旧栈帧
        // 内部某些元素时丢弃该栈帧。
        // 也可以改用 `unique_ptr`,在将栈帧从栈中移除时延长其生命周期,
        // 但实现会稍复杂,
        // 而且这里用 `shared_ptr` 并没有可测量的额外开销……
        std::vector<std::shared_ptr<CsgStackFrame>> stack;
        // 初始节点,positive_dest 为 nullptr,因为我们不需要把
        // 结果放到别处(除了放进 _cache)。
        stack.push_back(std::make_shared<CsgStackFrame>(
            false, _op, mat3x4(1.0), nullptr, nullptr,
            std::static_pointer_cast<const FECsgOpNode>(shared_from_this())));

        // 算法中并不真正使用递归,而是使用一个显式
        // 栈做 DFS,并把中间状态存入 `CsgStackFrame`,以
        // 避免栈溢出。
        //
        // 执行布尔运算前,应确保所有子节点
        // 都是 `CsgLeafNodes`,即可以参与运算的实际网格。因此,
        // 我们分两步完成:
        // 1. 填充 `children`(`positive_children` 与 `negative_children`)
        //    若子节点是 `FECsgOpNode`,则要么将其塌缩,要么计算其
        //    布尔运算结果。
        // 2. 在填充 `children` 集合之后执行布尔运算。
        //    一次布尔运算完成后,把结果放回其
        //    父节点的 `children` 集合。
        //
        // 填充 `children` 时,我们即时进行塌缩。
        // 例如,我们希望把 `(Union a (Union b c))` 变成 `(Union a b c)`。
        // 这样可以支持更高效的 `BatchBoolean`/`BatchUnion` 调用。
        // 当子节点的运算与父节点运算相同
        // 时便可这样做,但运算为 `Subtract` 时除外(见下文)。
        // 注意,为避免重复劳动,我们不会塌缩那些被
        // 复用的节点。另外,在子节点集合只包含一个
        // 元素的特殊情况下,不需要任何运算,因此也可以将其塌缩。
        // 我们并不把 `b` 和 `c` 移入父节点、再把塌缩
        // 检查执行到不动点,而是记住应把 `FECsgLeafNode` 放入的
        // `positive_dest`。通常,`positive_dest` 指针指向
        // 父节点的 `children` 集合。不过,当某个子节点被塌缩时,
        // 我们会继续为其孙节点使用旧的 `positive_dest` 指针。因此,
        // 通过塌缩移除一个节点只需 O(1) 时间。我们还需要保存
        // 父节点运算类型,以判断该节点是否可塌缩,
        // 以及变换矩阵,因为需要把变换重新应用到
        // 子节点上。
        //
        // `Subtract` 的处理方式与 `Add`、`Intersect` 不同。
        // 对第一个操作数,按普通减法处理。该操作数中的负向子节点
        // 会向上传播到父节点,这等价于把
        // `(a - b) - c` 塌缩为 `a - (b + c)`。
        // 对其余操作数,它们被视作一个嵌套的 `Add` 节点,即把
        // `a - (b + (c + d))` 塌缩为 `a - (b + c + d)`。
        //
        // `impl` 应始终包含原始子节点集合,或
        // 未经变换的结果,而 `cache_` 应包含经过变换的
        // 结果。这是因为 `impl` 可在 `transform_` 不同的 `FECsgOpNode` 之间
        // 共享,因此我们希望它能共享该结果。
        // ===========================================================================
        // 递归版本(仅作伪代码示意):
        //
        // void f(FECsgOpNode node, OpType parent_op, mat3x4 transform,
        //        Nodes *positive_dest, Nodes *negative_dest) {
        //   auto _impl = node->impl_.GetGuard();
        //   // 当运算与父节点相同且该节点唯一,或只有一个子节点时,
        //   // 即可塌缩。
        //   const OpType op = node->_op;
        //   const bool canCollapse = (op == parent_op && IsUnique(node)) ||
        //                            _impl->size() == 1;
        //   const mat3x4 transform2 = canCollapse ? transform * node->_transform
        //                                         : mat3x4(1.0);
        //   Nodes positive_children, negative_children;
        //   Nodes* pos_dest = canCollapse ? positive_dest : &positive_children;
        //   Nodes* neg_dest = canCollapse ? negative_dest : &negative_children;
        //   for (size_t i = 0; i < _impl->size(); i++) {
        //     auto child = (*_impl)[i];
        //     const bool negative = op == OpType::Subtract && i != 0;
        //     Nodes *dest1 = negative ? neg_dest : pos_dest;
        //     Nodes *dest2 = (op == OpType::Subtract && i == 0) ?
        //                      neg_dest : nullptr;
        //     if (child->GetNodeType() == FECsgNodeType::Leaf)
        //       dest1.push_back(child);
        //     else
        //       f(child, op, transform2, dest1, dest2);
        //   }
        //   if (canCollapse) return;
        //   if (node->_op == OpType::Add)
        //     *_impl = {BatchUnion(positive_children)};
        //   else if (node->_op == OpType::Intersect)
        //     *_impl = {BatchBoolean(Intersect, positive_children)};
        //   else // subtract
        //     *_impl = { BatchUnion(positive_children) -
        //                         BatchUnion(negative_children)};
        //   // 节点自身的变换
        //   node->_cache = (*_impl)[0].Transform(node.transform);
        //   // 已塌缩节点的变换
        //   if (destination)
        //     destination->push_back(node->_cache->Transform(transform));
        // }
        while (!stack.empty())
        {
            std::shared_ptr<CsgStackFrame> frame = stack.back();
            auto                           _impl = frame->op_node->impl_.GetGuard();
            if (frame->finalize)
            {
                switch (frame->op_node->_op)
                {
                case OpType::Add:
                    *_impl = {BatchUnion(frame->positive_children)};
                    break;
                case OpType::Intersect:
                {
                    *_impl = {BatchBoolean(OpType::Intersect, frame->positive_children)};
                    break;
                };
                case OpType::Subtract:
                    if (frame->positive_children.empty())
                    {
                        // 没有可供减去的对象,因此结果为空。
                        *_impl = {std::make_shared<FECsgLeafNode>()};
                    }
                    else
                    {
                        auto positive = BatchUnion(frame->positive_children);
                        if (frame->negative_children.empty())
                        {
                            // 没有要减去的对象,结果等于左操作数。
                            *_impl = {frame->positive_children[0]};
                        }
                        else
                        {
                            auto negative = BatchUnion(frame->negative_children);
                            *_impl        = {SimpleBoolean(*positive->GetImpl(), *negative->GetImpl(),
                                                           OpType::Subtract)};
                        }
                    }
                    break;
                }
                frame->op_node->_cache = std::static_pointer_cast<FECsgLeafNode>(
                    (*_impl)[0]->Transform(frame->op_node->_transform));
                if (frame->positive_dest != nullptr)
                    frame->positive_dest->push_back(std::static_pointer_cast<FECsgLeafNode>(
                        frame->op_node->_cache->Transform(frame->transform)));
                stack.pop_back();
            }
            else
            {
                auto add_children =
                    [&stack](CsgNodePtr& node, OpType op, mat3x4 transform,
                             CsgStackFrame::Nodes* dest1, CsgStackFrame::Nodes* dest2)
                {
                    if (node->GetNodeType() == FECsgNodeType::Leaf)
                        dest1->push_back(std::static_pointer_cast<FECsgLeafNode>(
                            node->Transform(transform)));
                    else
                        stack.push_back(std::make_shared<CsgStackFrame>(
                            false, op, transform, dest1, dest2,
                            std::static_pointer_cast<const FECsgOpNode>(node)));
                };
                // op_node 的 use_count == 2,因为它既在一个 FECsgOpNode 内部,
                // 又存在于我们的栈中。
                // 若只有一个子节点,同样可以塌缩。
                const OpType op = frame->op_node->_op;
                const bool   canCollapse =
                    frame->positive_dest != nullptr &&
                    ((op == frame->parent_op && frame->op_node.use_count() <= 2 &&
                      frame->op_node->impl_.UseCount() == 1) ||
                     _impl->size() == 1);
                if (canCollapse)
                    stack.pop_back();
                else
                    frame->finalize = true;

                const mat3x4 transform =
                    canCollapse ? (frame->transform * Mat4(frame->op_node->_transform))
                                : mat3x4(1.0);
                CsgStackFrame::Nodes* pos_dest =
                    canCollapse ? frame->positive_dest : &frame->positive_children;
                CsgStackFrame::Nodes* neg_dest =
                    canCollapse ? frame->negative_dest : &frame->negative_children;
                for (size_t i = 0; i < _impl->size(); i++)
                {
                    const bool            negative = op == OpType::Subtract && i != 0;
                    CsgStackFrame::Nodes* dest1    = negative ? neg_dest : pos_dest;
                    CsgStackFrame::Nodes* dest2 =
                        (op == OpType::Subtract && i == 0) ? neg_dest : nullptr;
                    add_children((*_impl)[i], negative ? OpType::Add : op, transform, dest1,
                                 dest2);
                }
            }
        }
        return _cache;
    }

    FECsgNodeType FECsgOpNode::GetNodeType() const
    {
        switch (_op)
        {
        case OpType::Add:
            return FECsgNodeType::Union;
        case OpType::Subtract:
            return FECsgNodeType::Difference;
        case OpType::Intersect:
            return FECsgNodeType::Intersection;
        }
        // 不可达……
        return FECsgNodeType::Leaf;
    }

}