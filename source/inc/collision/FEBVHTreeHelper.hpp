#pragma once

#include "FEBVHTree.hpp"
#include "../node/FENode.hpp"
#include <atomic>
#include <functional>
#include <queue>
#include <mutex>
#include <unordered_map>
#include <numeric>
#include <execution>

namespace FE
{
    /// <summary>
    /// 需要排除检测的节点对
    /// </summary>
    struct NodeExclude
    {
        FENode* a = nullptr;
        FENode* b = nullptr;
    };
    /// <summary>
    /// BVH 树辅助算法:双树遍历求最近距离、碰撞检测
    /// </summary>
    class FEBVHTreeDistance
    {
    public:
        using BVHNode = FEBVHTree::BVHNode;

    public:
        /// <summary>
        /// 节点对:按包围盒距离排序
        /// </summary>
        struct NodePair
        {
            real     boxDist;
            BVHNode* a;
            BVHNode* b;
            /// <summary>
            /// 最小堆比较:距离越小优先级越高
            /// </summary>
            bool operator>(const NodePair& other) const
            {
                return boxDist > other.boxDist;
            }
        };
        using QueueNode = std::priority_queue<NodePair, std::vector<NodePair>, std::greater<NodePair>>;
        /// <summary>
        /// 距离/碰撞通知数据
        /// </summary>
        struct NotifyData
        {
            Node  _nodeA;
            Node  _nodeB;
            real3 _pointA;
            real3 _pointB;
        };
        /// <summary>
        /// 通知:返回 true 表示停止继续检测
        /// </summary>
        using Notify = std::function<bool(const NotifyData&)>;

    public:
        /// <summary>
        /// 判断两棵 BVH 树之间的最小距离是否小于等于阈值。
        /// bReturn 为 true 时一旦发现小于阈值的图元对即返回;否则继续求最小距离。
        /// </summary>
        /// <returns>存在小于等于阈值(或 bReturn=false 时的最终最小距离小于阈值)返回 true</returns>
        static bool checkDistance(FEBVHTree& treeA, BVHNode* rootA, FEBVHTree& treeB, BVHNode* rootB, const mat4r& matA, const mat4r& matB, real3& pt0, real3& pt1, real threshold = real(0.1), bool bReturn = true)
        {
            QueueNode pq;
            /// 初始节点对入堆
            const real dist = rootA->bounds.transformed(matA).distanceTo(rootB->bounds.transformed(matB));
            if (dist > threshold)
                return false;
            pq.push({dist, rootA, rootB});

            bool bHit = false;
            while (!pq.empty())
            {
                const NodePair current = pq.top();
                pq.pop();

                /// 剪枝:当前最小盒距已超过阈值
                if (current.boxDist >= threshold)
                    break;

                if (current.a->isLeaf() && current.b->isLeaf())
                {
                    real       minDist2 = threshold * threshold;
                    const real realDist = calcDist(treeA, *current.a, treeB, *current.b, matA, matB, pt0, pt1, minDist2);
                    if (realDist < threshold)
                    {
                        bHit = true;
                        if (bReturn)
                            return true;
                        threshold = realDist;
                    }
                }
                else
                {
                    BVHNode*     nodeA = current.a;
                    BVHNode*     nodeB = current.b;
                    const aabb3r boxA  = nodeA->bounds.transformed(matA);
                    const aabb3r boxB  = nodeB->bounds.transformed(matB);
                    /// A 是叶子则必须展开 B;否则展开体积大的
                    bool expandA = false;
                    if (nodeB->isLeaf())
                        expandA = true;
                    else if (!nodeA->isLeaf() && boxA.volume() > boxB.volume())
                        expandA = true;

                    if (expandA)
                    {
                        if (nodeA->leftChild != -1)
                        {
                            auto&      nodeALeft = treeA._nodes[size_t(nodeA->leftChild)];
                            const real d         = nodeALeft.bounds.transformed(matA).distanceTo(boxB);
                            if (d < threshold)
                                pq.push({d, &nodeALeft, nodeB});
                        }
                        if (nodeA->rightChild != -1)
                        {
                            auto&      nodeARight = treeA._nodes[size_t(nodeA->rightChild)];
                            const real d          = nodeARight.bounds.transformed(matA).distanceTo(boxB);
                            if (d < threshold)
                                pq.push({d, &nodeARight, nodeB});
                        }
                    }
                    else
                    {
                        if (nodeB->leftChild != -1)
                        {
                            auto&      nodeBLeft = treeB._nodes[size_t(nodeB->leftChild)];
                            const real d         = boxA.distanceTo(nodeBLeft.bounds.transformed(matB));
                            if (d < threshold)
                                pq.push({d, nodeA, &nodeBLeft});
                        }
                        if (nodeB->rightChild != -1)
                        {
                            auto&      nodeBRight = treeB._nodes[size_t(nodeB->rightChild)];
                            const real d          = boxA.distanceTo(nodeBRight.bounds.transformed(matB));
                            if (d < threshold)
                                pq.push({d, nodeA, &nodeBRight});
                        }
                    }
                }
            }
            return bHit;
        }
        /// <summary>
        /// 计算两棵 BVH 树之间的最小距离(相交返回 0)
        /// </summary>
        static real computeMinDistance(FEBVHTree& treeA, BVHNode* rootA, FEBVHTree& treeB, BVHNode* rootB, const mat4r& matB, real3& pt0, real3& pt1)
        {
            QueueNode pq;
            real      minDist = (std::numeric_limits<real>::max)();
            pq.push({rootA->bounds.distanceTo(rootB->bounds.transformed(matB)), rootA, rootB});
            while (!pq.empty())
            {
                const NodePair current = pq.top();
                pq.pop();

                if (current.boxDist >= minDist)
                    break;

                if (current.a->isLeaf() && current.b->isLeaf())
                {
                    real       minDist2 = minDist * minDist;
                    const real realDist = calcDist(treeA, *current.a, treeB, matB, *current.b, pt0, pt1, minDist2);
                    if (realDist < minDist)
                        minDist = realDist;
                }
                else
                {
                    BVHNode*     nodeA   = current.a;
                    BVHNode*     nodeB   = current.b;
                    const aabb3r boxA    = nodeA->bounds;
                    const aabb3r boxB    = nodeB->bounds.transformed(matB);
                    bool         expandA = false;
                    if (nodeB->isLeaf())
                        expandA = true;
                    else if (!nodeA->isLeaf() && boxA.volume() > boxB.volume())
                        expandA = true;

                    if (expandA)
                    {
                        if (nodeA->leftChild != -1)
                        {
                            auto&      nodeALeft = treeA._nodes[size_t(nodeA->leftChild)];
                            const real d         = nodeALeft.bounds.distanceTo(boxB);
                            if (d < minDist)
                                pq.push({d, &nodeALeft, nodeB});
                        }
                        if (nodeA->rightChild != -1)
                        {
                            auto&      nodeARight = treeA._nodes[size_t(nodeA->rightChild)];
                            const real d          = nodeARight.bounds.distanceTo(boxB);
                            if (d < minDist)
                                pq.push({d, &nodeARight, nodeB});
                        }
                    }
                    else
                    {
                        if (nodeB->leftChild != -1)
                        {
                            auto&      nodeBLeft = treeB._nodes[size_t(nodeB->leftChild)];
                            const real d         = boxA.distanceTo(nodeBLeft.bounds.transformed(matB));
                            if (d < minDist)
                                pq.push({d, nodeA, &nodeBLeft});
                        }
                        if (nodeB->rightChild != -1)
                        {
                            auto&      nodeBRight = treeB._nodes[size_t(nodeB->rightChild)];
                            const real d          = boxA.distanceTo(nodeBRight.bounds.transformed(matB));
                            if (d < minDist)
                                pq.push({d, nodeA, &nodeBRight});
                        }
                    }
                }
            }
            return minDist;
        }
        /// <summary>
        /// 基于两棵 BVH 树检测两个节点之间的碰撞,并逐条通知相交结果
        /// </summary>
        /// <returns>相交图元对数量</returns>
        static uint checkTreeCollision(FEBVHTree& treeA, BVHNode* rootA, FEBVHTree& treeB, BVHNode* rootB, const mat4r& matA, const mat4r& matB, Node srcA, Node srcB, const Notify& notify)
        {
            /// 将 B 变换到 A 的局部空间,后续节点盒比较都在 A 空间完成
            const mat4r  matB2A  = FE::inverse(matA) * matB;
            const aabb3r rootBox = rootB->bounds.transformed(matB2A);
            if (!rootA->bounds.intersects(rootBox))
                return 0;

            QueueNode pq;
            uint      nHit    = 0;
            bool      bBreak  = false;
            Notify    callFun = [&](const NotifyData& data) -> bool
            {
                if (notify)
                    bBreak = notify(data);
                return bBreak;
            };

            pq.push({real(0), rootA, rootB});
            while (!pq.empty() && !bBreak)
            {
                const NodePair current = pq.top();
                pq.pop();

                if (current.a->isLeaf() && current.b->isLeaf())
                {
                    nHit += checkNodeCollision(treeA, *current.a, treeB, *current.b, matA, matB2A, srcA, srcB, callFun);
                }
                else
                {
                    BVHNode*     nodeA   = current.a;
                    BVHNode*     nodeB   = current.b;
                    const aabb3r boxA    = nodeA->bounds;
                    const aabb3r boxB    = nodeB->bounds.transformed(matB2A);
                    bool         expandA = false;
                    if (nodeB->isLeaf())
                        expandA = true;
                    else if (!nodeA->isLeaf() && boxA.volume() > boxB.volume())
                        expandA = true;

                    if (expandA)
                    {
                        if (nodeA->leftChild != -1)
                        {
                            auto& child = treeA._nodes[size_t(nodeA->leftChild)];
                            if (child.bounds.intersects(boxB))
                                pq.push({real(0), &child, nodeB});
                        }
                        if (nodeA->rightChild != -1)
                        {
                            auto& child = treeA._nodes[size_t(nodeA->rightChild)];
                            if (child.bounds.intersects(boxB))
                                pq.push({real(0), &child, nodeB});
                        }
                    }
                    else
                    {
                        if (nodeB->leftChild != -1)
                        {
                            auto& child = treeB._nodes[size_t(nodeB->leftChild)];
                            if (child.bounds.transformed(matB2A).intersects(boxA))
                                pq.push({real(0), nodeA, &child});
                        }
                        if (nodeB->rightChild != -1)
                        {
                            auto& child = treeB._nodes[size_t(nodeB->rightChild)];
                            if (child.bounds.transformed(matB2A).intersects(boxA))
                                pq.push({real(0), nodeA, &child});
                        }
                    }
                }
            }
            return nHit;
        }
        /// <summary>
        /// 检测两个叶子节点内的三角形是否相交,返回相交图元对数
        /// </summary>
        static uint checkNodeCollision(FEBVHTree& bvhA, BVHNode& nodeA, FEBVHTree& bvhB, BVHNode& nodeB, const mat4r& matA, const mat4r& matB2A, Node srcA, Node srcB, const Notify& notify)
        {
            if (!nodeA.isLeaf() || !nodeB.isLeaf())
                return 0;
            const BVHSceneView& sceneA = *bvhA.scene();
            const BVHSceneView& sceneB = *bvhB.scene();
            uint                nPri   = 0;

            for (int i = 0; i < nodeA.primCount; ++i)
            {
                const int  primIdxA = int(bvhA._indices[size_t(nodeA.firstPrim + i)]);
                const auto primA    = sceneA.primitive(size_t(primIdxA));

                for (int j = 0; j < nodeB.primCount; ++j)
                {
                    const int primIdxB = int(bvhB._indices[size_t(nodeB.firstPrim + j)]);
                    auto      primB    = sceneB.primitive(size_t(primIdxB));
                    primB.tranform(matB2A);

                    real3 vA;
                    real3 vB;
                    if (!FE::intersect(primA, primB, &vA, &vB))
                        continue;

                    ++nPri;

                    if (notify)
                    {
                        NotifyData data;
                        data._nodeA  = srcA;
                        data._nodeB  = srcB;
                        data._pointA = real3(matA * real4(vA, real(1)));
                        data._pointB = real3(matA * real4(vB, real(1)));
                        if (notify(data))
                            return nPri;
                    }
                }
            }
            return nPri;
        }

    protected:
        /// <summary>
        /// 计算两个叶子节点内三角形的最小距离(不输出全局最近点)
        /// </summary>
        /// <param name="minDst2">距离平方阈值,小于该值才更新最近点</param>
        static real calcDist(FEBVHTree& bvhA, BVHNode& nodeA, FEBVHTree& bvhB, const mat4r& matB, BVHNode& nodeB, real3& pt0, real3& pt1, real minDst2)
        {
            if (!nodeA.isLeaf() || !nodeB.isLeaf())
                return (std::numeric_limits<real>::max)();
            const BVHSceneView& sceneA = *bvhA.scene();
            const BVHSceneView& sceneB = *bvhB.scene();

            for (int i = 0; i < nodeA.primCount; ++i)
            {
                const int  primIdxA = int(bvhA._indices[size_t(nodeA.firstPrim + i)]);
                const auto primA    = sceneA.primitive(size_t(primIdxA));
                for (int j = 0; j < nodeB.primCount; ++j)
                {
                    const int primIdxB = int(bvhB._indices[size_t(nodeB.firstPrim + j)]);
                    auto      primB    = sceneB.primitive(size_t(primIdxB));
                    primB.tranform(matB);

                    real3      v0;
                    real3      v1;
                    const real dist2 = FE::distance2(primA, primB, v0, v1);
                    if (dist2 < minDst2)
                    {
                        minDst2 = dist2;
                        pt0     = v0;
                        pt1     = v1;
                    }
                }
            }
            return std::sqrt(minDst2);
        }
        /// <summary>
        /// 计算两个叶子节点内三角形在全局坐标系下的最小距离
        /// </summary>
        static real calcDist(FEBVHTree& bvhA, BVHNode& nodeA, FEBVHTree& bvhB, BVHNode& nodeB, const mat4r& matA, const mat4r& matB, real3& pt0, real3& pt1, real minDst2)
        {
            if (!nodeA.isLeaf() || !nodeB.isLeaf())
                return (std::numeric_limits<real>::max)();
            const BVHSceneView& sceneA = *bvhA.scene();
            const BVHSceneView& sceneB = *bvhB.scene();

            for (int i = 0; i < nodeA.primCount; ++i)
            {
                const int primIdxA = int(bvhA._indices[size_t(nodeA.firstPrim + i)]);
                auto      primA    = sceneA.primitive(size_t(primIdxA));
                primA.tranform(matA);
                for (int j = 0; j < nodeB.primCount; ++j)
                {
                    const int primIdxB = int(bvhB._indices[size_t(nodeB.firstPrim + j)]);
                    auto      primB    = sceneB.primitive(size_t(primIdxB));
                    primB.tranform(matB);

                    real3      v0;
                    real3      v1;
                    const real dist2 = FE::distance2(primA, primB, v0, v1);
                    if (dist2 < minDst2)
                    {
                        minDst2 = dist2;
                        pt0     = v0;
                        pt1     = v1;
                    }
                }
            }
            return std::sqrt(minDst2);
        }
    };

    /// <summary>
    /// BVH 树辅助入口:维护网格到 BVH 的缓存,并提供节点级距离/碰撞检测。
    /// 缓存按网格裸指针索引并校验 objectId;未调用 destroy/clear 的条目会滞留,
    /// 网格几何变化后需调用 rebuild 或 destroy + create。
    /// 多线程接口下 notify 会被并发调用,调用方需自行保证线程安全。
    /// </summary>
    class FEBVHTreeHelper
    {
    public:
        using NotifyData = FEBVHTreeDistance::NotifyData;
        using Notify     = FEBVHTreeDistance::Notify;

        /// <summary>
        /// 节点级缓存:批量检测时一次性取用,避免逐对查询 BVH/变换/包围盒
        /// </summary>
        struct NodeInfo
        {
            Node   _node;
            BVHPtr _tree;
            mat4r  _transform;
            aabb3r _bounds;
        };
        using NodeInfos = std::vector<NodeInfo>;

    public:
        /// <summary>
        /// 为节点及其子孙建立并缓存 BVH 树
        /// </summary>
        static void create(Node node)
        {
            if (node == nullptr)
                return;
            Mesh mesh = node->mesh();
            if (mesh != nullptr)
                create(mesh);
            for (auto& var : node->children())
            {
                create(var);
            }
        }
        /// <summary>
        /// 获取网格的 BVH 树,缓存未命中时构建并缓存;空树不写入缓存
        /// </summary>
        static BVHPtr create(Mesh mesh)
        {
            if (mesh == nullptr)
                return nullptr;

            BVHPtr tree = find(mesh);
            if (tree != nullptr)
                return tree;

            BVHPtr built = makeBVHTree(mesh);
            if (built == nullptr)
                return nullptr;
            built->build();
            /// 空树不缓存,避免反复命中无意义结果
            if (built->empty())
                return built;

            Cache&                      c = cache();
            std::lock_guard<std::mutex> lock(c._mutex);
            /// 双检:构建期间可能已有其他线程写入
            auto itr = c._entries.find(mesh.get());
            if (itr != c._entries.end() && itr->second._id == mesh->objectId())
                return itr->second._tree;

            CacheEntry entry;
            entry._id              = mesh->objectId();
            entry._tree            = built;
            c._entries[mesh.get()] = entry;
            return built;
        }
        /// <summary>
        /// 查询网格已缓存的 BVH 树,缓存未命中或 objectId 不匹配时返回 nullptr
        /// </summary>
        static BVHPtr find(Mesh mesh)
        {
            if (mesh == nullptr)
                return nullptr;

            Cache&                      c = cache();
            std::lock_guard<std::mutex> lock(c._mutex);
            auto                        itr = c._entries.find(mesh.get());
            if (itr == c._entries.end())
                return nullptr;
            /// 地址复用检测:指针相同但对象已更换时丢弃旧条目
            if (itr->second._id != mesh->objectId())
            {
                c._entries.erase(itr);
                return nullptr;
            }
            return itr->second._tree;
        }
        /// <summary>
        /// 丢弃缓存并重建网格的 BVH 树
        /// </summary>
        static BVHPtr rebuild(Mesh mesh)
        {
            destroy(mesh);
            return create(mesh);
        }
        /// <summary>
        /// 释放节点及其子孙的 BVH 缓存
        /// </summary>
        static void destroy(Node node)
        {
            if (node == nullptr)
                return;
            Mesh mesh = node->mesh();
            if (mesh != nullptr)
                destroy(mesh);
            for (auto& var : node->children())
            {
                destroy(var);
            }
        }
        /// <summary>
        /// 释放单个网格的 BVH 缓存
        /// </summary>
        static void destroy(Mesh mesh)
        {
            if (mesh == nullptr)
                return;
            Cache&                      c = cache();
            std::lock_guard<std::mutex> lock(c._mutex);
            c._entries.erase(mesh.get());
        }
        /// <summary>
        /// 清空全部 BVH 缓存
        /// </summary>
        static void clear()
        {
            Cache&                      c = cache();
            std::lock_guard<std::mutex> lock(c._mutex);
            c._entries.clear();
        }
        /// <summary>
        /// 单线程碰撞检测
        /// </summary>
        /// <returns>相交图元对数量</returns>
        static uint checkCollisionST(FENode* groupA, FENode* groupB, const Notify& notify)
        {
            if (groupA == nullptr || groupB == nullptr || groupA == groupB)
                return 0;
            NodeInfo infoA;
            NodeInfo infoB;
            if (!makeNodeInfo(groupA, infoA) || !makeNodeInfo(groupB, infoB))
                return 0;
            return checkCollisionInfo(infoA, infoB, notify);
        }
        /// <summary>
        /// 多线程碰撞检测
        /// </summary>
        /// <returns>相交图元对数量</returns>
        static uint checkCollisionMT(FENode* groupA, FENode* groupB, const Notify& notify)
        {
            if (groupA == nullptr || groupB == nullptr)
                return 0;

            NodeInfos infosA;
            NodeInfos infosB;
            collectInfos(groupA, infosA);
            if (infosA.empty())
                return 0;

            const bool self = (groupA == groupB);
            if (!self)
            {
                collectInfos(groupB, infosB);
                if (infosB.empty())
                    return 0;
            }

            AtomicUint32 nCount  = 0;
            AtomicUint32 bStop   = 0;
            Notify       guarded = guardNotify(notify, bStop);

            uints order(infosA.size());
            std::iota(order.begin(), order.end(), 0u);
            if (self)
            {
                std::for_each(std::execution::par, order.begin(), order.end(), [&](uint i)
                              {
                    if (bStop.load() != 0)
                        return;
                    for (size_t j = size_t(i) + 1; j < infosA.size(); ++j)
                    {
                        if (bStop.load() != 0)
                            break;
                        if (infosA[i]._node == infosA[j]._node)
                            continue;
                        nCount += checkCollisionInfo(infosA[i], infosA[j], guarded);
                    } });
            }
            else
            {
                std::for_each(std::execution::par, order.begin(), order.end(), [&](uint i)
                              {
                    if (bStop.load() != 0)
                        return;
                    for (auto& infoB : infosB)
                    {
                        if (bStop.load() != 0)
                            break;
                        if (infosA[i]._node == infoB._node)
                            continue;
                        nCount += checkCollisionInfo(infosA[i], infoB, guarded);
                    } });
            }
            return nCount.load();
        }
        /// <summary>
        /// 单线程距离检测
        /// </summary>
        /// <returns>满足阈值的节点对返回 true</returns>
        static bool checkDistanceST(FENode* groupA, FENode* groupB, real minDist, bool bMinDist, const Notify& notify)
        {
            if (groupA == nullptr || groupB == nullptr || groupA == groupB)
                return false;
            NodeInfo infoA;
            NodeInfo infoB;
            if (!makeNodeInfo(groupA, infoA) || !makeNodeInfo(groupB, infoB))
                return false;
            return checkDistanceInfo(infoA, infoB, minDist, bMinDist, notify);
        }
        /// <summary>
        /// 多线程距离检测:返回满足条件的节点对数量
        /// </summary>
        static uint checkDistanceMT(FENode* groupA, FENode* groupB, NodeExclude* exclude, uint excludeCnt,
                                    real minDist, bool bMinDist, const Notify& notify)
        {
            if (groupA == nullptr || groupB == nullptr)
                return 0;

            NodeInfos infosA;
            NodeInfos infosB;
            collectInfos(groupA, infosA);
            if (infosA.empty())
                return 0;

            const bool self = (groupA == groupB);
            if (!self)
            {
                collectInfos(groupB, infosB);
                if (infosB.empty())
                    return 0;
            }

            AtomicUint32 nCount  = 0;
            AtomicUint32 bStop   = 0;
            Notify       guarded = guardNotify(notify, bStop);

            uints order(infosA.size());
            std::iota(order.begin(), order.end(), 0u);
            if (self)
            {
                std::for_each(std::execution::par, order.begin(), order.end(), [&](uint i)
                              {
                    if (bStop.load() != 0)
                        return;
                    for (size_t j = size_t(i) + 1; j < infosA.size(); ++j)
                    {
                        if (bStop.load() != 0)
                            break;
                        if (isExcluded(exclude, excludeCnt, infosA[i]._node.get(), infosA[j]._node.get()))
                            continue;
                        if (checkDistanceInfo(infosA[i], infosA[j], minDist, bMinDist, guarded))
                            nCount += 1;
                    } });
            }
            else
            {
                std::for_each(std::execution::par, order.begin(), order.end(), [&](uint i)
                              {
                    if (bStop.load() != 0)
                        return;
                    for (auto& infoB : infosB)
                    {
                        if (bStop.load() != 0)
                            break;
                        if (infosA[i]._node == infoB._node)
                            continue;
                        if (isExcluded(exclude, excludeCnt, infosA[i]._node.get(), infoB._node.get()))
                            continue;
                        if (checkDistanceInfo(infosA[i], infoB, minDist, bMinDist, guarded))
                            nCount += 1;
                    } });
            }
            return nCount.load();
        }

    protected:
        /// <summary>
        /// 缓存条目:记录对象 Id 用于地址复用校验
        /// </summary>
        struct CacheEntry
        {
            OBJId  _id;
            BVHPtr _tree;
        };
        /// <summary>
        /// 全局缓存:互斥保护,key 为网格裸指针
        /// </summary>
        struct Cache
        {
            std::mutex                                    _mutex;
            std::unordered_map<const FEMesh*, CacheEntry> _entries;
        };
        /// <summary>
        /// 获取全局缓存,函数内静态避免初始化顺序问题
        /// </summary>
        static Cache& cache()
        {
            static Cache s_cache;
            return s_cache;
        }
        /// <summary>
        /// 构建单节点缓存信息
        /// </summary>
        static bool makeNodeInfo(FENode* node, NodeInfo& info)
        {
            if (node == nullptr)
                return false;
            Mesh mesh = node->mesh();
            if (mesh == nullptr)
                return false;
            BVHPtr tree = create(mesh);
            if (tree == nullptr || tree->empty())
                return false;
            info._node      = node;
            info._tree      = tree;
            info._transform = node->globalTransform();
            info._bounds    = tree->root().bounds.transformed(info._transform);
            return true;
        }
        /// <summary>
        /// 递归收集节点及其子孙的缓存信息
        /// </summary>
        static void collectInfos(FENode* group, NodeInfos& infos)
        {
            if (group == nullptr)
                return;
            NodeInfo info;
            if (makeNodeInfo(group, info))
                infos.push_back(info);
            for (auto& var : group->children())
            {
                collectInfos(var.get(), infos);
            }
        }
        /// <summary>
        /// 判断节点对是否在排除列表中(双向匹配)
        /// </summary>
        static bool isExcluded(const NodeExclude* exclude, uint excludeCnt, const FENode* a, const FENode* b)
        {
            if (exclude == nullptr || excludeCnt == 0)
                return false;
            for (uint i = 0; i < excludeCnt; ++i)
            {
                if (exclude[i].a == a && exclude[i].b == b)
                    return true;
                if (exclude[i].a == b && exclude[i].b == a)
                    return true;
            }
            return false;
        }
        /// <summary>
        /// 包装通知:多线程下一旦要求停止则跳过后续通知
        /// </summary>
        static Notify guardNotify(const Notify& notify, AtomicUint32& bStop)
        {
            if (!notify)
                return Notify();
            return [&notify, &bStop](const NotifyData& data) -> bool
            {
                if (bStop.load() != 0)
                    return true;
                if (!notify(data))
                    return false;
                bStop.store(1);
                return true;
            };
        }
        /// <summary>
        /// 对两个已缓存节点做距离检测:先世界 AABB 宽相,再进入 BVH 双树遍历
        /// </summary>
        static bool checkDistanceInfo(NodeInfo& infoA, NodeInfo& infoB, real minDist, bool bMinDist, const Notify& notify)
        {
            /// 节点级宽相:AABB 距离是三角形距离的下界
            if (infoA._bounds.distanceTo(infoB._bounds) > minDist)
                return false;

            FEBVHTree& treeA = *infoA._tree;
            FEBVHTree& treeB = *infoB._tree;
            real3      pA;
            real3      pB;
            if (bMinDist)
            {
                const mat4r matA   = infoA._transform;
                const mat4r matB2A = FE::inverse(matA) * infoB._transform;
                FEBVHTreeDistance::computeMinDistance(treeA, &treeA.root(), treeB, &treeB.root(), matB2A, pA, pB);
                const real3 p0   = real3(matA * real4(pA, real(1)));
                const real3 p1   = real3(matA * real4(pB, real(1)));
                const real  dist = FE::length(p0 - p1);
                if (dist > minDist)
                    return false;
                if (notify)
                {
                    NotifyData data;
                    data._nodeA  = infoA._node;
                    data._nodeB  = infoB._node;
                    data._pointA = p0;
                    data._pointB = p1;
                    notify(data);
                }
                return true;
            }

            if (!FEBVHTreeDistance::checkDistance(treeA, &treeA.root(), treeB, &treeB.root(), infoA._transform, infoB._transform, pA, pB, minDist))
                return false;
            if (notify)
            {
                NotifyData data;
                data._nodeA  = infoA._node;
                data._nodeB  = infoB._node;
                data._pointA = pA;
                data._pointB = pB;
                notify(data);
            }
            return true;
        }
        /// <summary>
        /// 对两个已缓存节点做碰撞检测:先世界 AABB 宽相,再进入 BVH 双树遍历
        /// </summary>
        static uint checkCollisionInfo(NodeInfo& infoA, NodeInfo& infoB, const Notify& notify)
        {
            if (!infoA._bounds.intersects(infoB._bounds))
                return 0;
            FEBVHTree& treeA = *infoA._tree;
            FEBVHTree& treeB = *infoB._tree;
            return FEBVHTreeDistance::checkTreeCollision(treeA, &treeA.root(), treeB, &treeB.root(),
                                                         infoA._transform, infoB._transform,
                                                         infoA._node, infoB._node, notify);
        }
    };
}
