#pragma     once
#include    "./FEParallel.h"
#include    "./FESparseIndices.h"
#include    "./FEUtils.h"
#include    "FETArray.h"
#include    "FECommon.h"

#ifdef _MSC_VER
#include    <intrin.h>
#endif

namespace   FE
{
    using PairInts      = FETArray<std::pair<int, int>>;
    using Boxs          = FETArray<Box>;
    using Ints          = FETArray<int>;
    using ViewPairInts  = FETArrayView<std::pair<int, int>>;
    using ViewCPairInts = FETArrayView<const std::pair<int, int>>;
    namespace
    {

#ifdef _MSC_VER

#ifndef _WINDEF_
        typedef unsigned long DWORD;
#endif

        /// <summary>
        /// 计算 32 位整数的尾随零位数(MSVC 下使用 _BitScanForward)
        /// </summary>
        /// <param name="value">待检测的整数</param>
        /// <returns>尾随零位数,输入为 0 时返回 32</returns>
        uint32_t inline ctz(uint32_t value)
        {
            DWORD trailing_zero = 0;

            if (_BitScanForward(&trailing_zero, value))
            {
                return trailing_zero;
            }
            else
            {
                // 此情况未定义,选择 32 比 0 更合适
                return 32;
            }
        }

        /// <summary>
        /// 计算 32 位整数的前导零位数(MSVC 下使用 _BitScanReverse)
        /// </summary>
        /// <param name="value">待检测的整数</param>
        /// <returns>前导零位数,输入为 0 时返回 32</returns>
        uint32_t inline clz(uint32_t value)
        {
            DWORD leading_zero = 0;

            if (_BitScanReverse(&leading_zero, value))
            {
                return 31 - leading_zero;
            }
            else
            {
                // 同上
                return 32;
            }
        }
#endif

        /// <summary>
        /// 判断节点是否为叶节点(偶数节点)
        /// </summary>
        /// <param name="node">节点索引</param>
        /// <returns>是叶节点返回 true</returns>
        constexpr inline bool IsLeaf(int node)
        {
            return node % 2 == 0;
        }
        /// <summary>
        /// 判断节点是否为内部节点(奇数节点)
        /// </summary>
        /// <param name="node">节点索引</param>
        /// <returns>是内部节点返回 true</returns>
        constexpr inline bool IsInternal(int node)
        {
            return node % 2 == 1;
        }
        /// <summary>
        /// 将节点索引转换为对应的内部节点索引
        /// </summary>
        /// <param name="node">节点索引</param>
        /// <returns>内部节点索引 (node - 1) / 2</returns>
        constexpr inline int Node2Internal(int node)
        {
            return (node - 1) / 2;
        }
        /// <summary>
        /// 将内部节点索引转换为对应的节点索引
        /// </summary>
        /// <param name="internal">内部节点索引</param>
        /// <returns>节点索引 internal * 2 + 1</returns>
        constexpr inline int Internal2Node(int internal)
        {
            return internal * 2 + 1;
        }
        /// <summary>
        /// 将节点索引转换为对应的叶节点索引
        /// </summary>
        /// <param name="node">节点索引</param>
        /// <returns>叶节点索引 node / 2</returns>
        constexpr inline int Node2Leaf(int node)
        {
            return node / 2;
        }
        /// <summary>
        /// 将叶节点索引转换为对应的节点索引
        /// </summary>
        /// <param name="leaf">叶节点索引</param>
        /// <returns>节点索引 leaf * 2</returns>
        constexpr inline int Leaf2Node(int leaf)
        {
            return leaf * 2;
        }

        /// <summary>
        /// 根据 Morton code 构建基数树(radix tree)的并行仿函数:计算每个内部节点的子节点与父子关系
        /// </summary>
        struct CreateRadixTree
        {
            FETArrayView<int>                  _nodeParent;
            ViewPairInts                     _children;
            const FETArrayView<const uint32_t> _leafMorton;

            /// <summary>
            /// 计算两个 Morton code 的公共前缀长度(相同高位比特数),基于前导零计数
            /// </summary>
            /// <param name="a">第一个 Morton code</param>
            /// <param name="b">第二个 Morton code</param>
            /// <returns>公共前缀长度</returns>
            int PrefixLength(uint32_t a, uint32_t b) const
            {
// 用前导零计数求出相同的高位比特位数
// 即从最高位开始连续相同的比特数
#ifdef _MSC_VER
                // return __lzcnt(a ^ b);
                return clz(a ^ b);
#else
                return __builtin_clz(a ^ b);
#endif
            }

            /// <summary>
            /// 计算第 i 与第 j 个叶子的公共前缀长度;j 越界时返回 -1,Morton code 相同时用下标区分
            /// </summary>
            /// <param name="i">第一个叶子的下标</param>
            /// <param name="j">第二个叶子的下标</param>
            /// <returns>公共前缀长度,越界时返回 -1</returns>
            int PrefixLength(int i, int j) const
            {
                if (j < 0 || j >= static_cast<int>(_leafMorton.size()))
                {
                    return -1;
                }
                else
                {
                    int out;
                    if (_leafMorton[i] == _leafMorton[j])
                        // 用下标来区分
                        out = 32 + PrefixLength(static_cast<uint32_t>(i), static_cast<uint32_t>(j));
                    else
                        out = PrefixLength(_leafMorton[i], _leafMorton[j]);
                    return out;
                }
            }

            /// <summary>
            /// 通过指数扩展与二分查找,求出与第 i 个叶子共享公共前缀的最远叶子范围终点
            /// </summary>
            /// <param name="i">起始叶子下标</param>
            /// <returns>范围终点下标</returns>
            int RangeEnd(int i) const
            {
                // 确定范围的方向(+1 或 -1)
                int dir = PrefixLength(i, i + 1) - PrefixLength(i, i - 1);
                dir     = (dir > 0) - (dir < 0);
                // 以指数增长的方式计算保守的范围长度
                int commonPrefix = PrefixLength(i, i - dir);
                int max_length   = kInitialLength;
                while (PrefixLength(i, i + dir * max_length) > commonPrefix)
                    max_length *= kLengthMultiple;
                // 用二分查找计算精确的范围长度
                int length = 0;
                for (int step = max_length / 2; step > 0; step /= 2)
                {
                    if (PrefixLength(i, i + dir * (length + step)) > commonPrefix)
                        length += step;
                }
                return i + dir * length;
            }

            /// <summary>
            /// 在 [first, last] 范围内用二分查找确定划分点,使划分点之前与 first 共享更多前缀
            /// </summary>
            /// <param name="first">范围起始下标</param>
            /// <param name="last">范围结束下标</param>
            /// <returns>划分点下标</returns>
            int FindSplit(int first, int last) const
            {
                int commonPrefix = PrefixLength(first, last);
                // 用二分查找找出与第一个对象共享
                // 超过 commonPrefix 位的那个最远对象。
                int split = first;
                int step  = last - first;
                do
                {
                    step         = (step + 1) >> 1; // 除以 2,向上取整
                    int newSplit = split + step;
                    if (newSplit < last)
                    {
                        int splitPrefix = PrefixLength(first, newSplit);
                        if (splitPrefix > commonPrefix)
                            split = newSplit;
                    }
                } while (step > 1);
                return split;
            }

            /// <summary>
            /// 处理一个内部节点:确定其两个子节点并记录父子关系
            /// </summary>
            /// <param name="internal">内部节点索引</param>
            void operator()(int internal)
            {
                int first = internal;
                // 找出具有公共前缀的对象范围
                int last = RangeEnd(first);
                if (first > last)
                    std::swap(first, last);
                // 确定次高位差异出现的位置
                int split  = FindSplit(first, last);
                int child1 = split == first ? Leaf2Node(split) : Internal2Node(split);
                ++split;
                int child2 = split == last ? Leaf2Node(split) : Internal2Node(split);
                // 记录父子关系。
                _children[internal].first  = child1;
                _children[internal].second = child2;
                int node                   = Internal2Node(internal);
                _nodeParent[child1]        = node;
                _nodeParent[child2]        = node;
            }
        };

        /// <summary>
        /// 碰撞检测并行仿函数模板:在包围盒层次中深度优先搜索与查询包围盒相交的叶子
        /// </summary>
        /// <typeparam name="T">查询包围盒类型</typeparam>
        /// <typeparam name="selfCollision">是否检测自碰撞(跳过查询自身)</typeparam>
        /// <typeparam name="Recorder">碰撞记录器类型</typeparam>
        template<typename T, const bool selfCollision, typename Recorder>
        struct FindCollision
        {
            FETArrayView<const T>   _queries;
            FETArrayView<const Box> _nodeBBox;
            ViewCPairInts         _children;
            Recorder              _recorder;

            /// <summary>
            /// 检测节点包围盒与查询包围盒是否相交,命中叶子时记录碰撞
            /// </summary>
            /// <param name="node">当前节点索引</param>
            /// <param name="queryIdx">查询包围盒下标</param>
            /// <param name="ind">碰撞结果收集器</param>
            /// <returns>该节点为内部节点且相交时返回 true(需要继续遍历子节点)</returns>
            inline int RecordCollision(int node, const int queryIdx, FESparseIndices& ind)
            {
                bool overlaps = _nodeBBox[node].DoesOverlap(_queries[queryIdx]);
                if (overlaps && IsLeaf(node))
                {
                    int leafIdx = Node2Leaf(node);
                    if (!selfCollision || leafIdx != queryIdx)
                    {
                        _recorder.record(queryIdx, leafIdx, ind);
                    }
                }
                return overlaps && IsInternal(node); // 是否需要继续遍历进入该节点
            }

            /// <summary>
            /// 对单个查询包围盒执行深度优先遍历,记录所有相交的叶子
            /// </summary>
            /// <param name="queryIdx">查询包围盒下标</param>
            void operator()(const int queryIdx)
            {
                // 栈不会溢出,因为基数树的最大深度为 30(Morton code)+
                // 32(索引)。
                int stack[64];
                int top = -1;
                // 深度优先搜索
                int   node = kRoot;
                auto& ind  = _recorder.local();
                while (1)
                {
                    int internal = Node2Internal(node);
                    int child1   = _children[internal].first;
                    int child2   = _children[internal].second;

                    int traverse1 = RecordCollision(child1, queryIdx, ind);
                    int traverse2 = RecordCollision(child2, queryIdx, ind);

                    if (!traverse1 && !traverse2)
                    {
                        if (top < 0)
                            break;           // 完成
                        node = stack[top--]; // 取出保存的节点
                    }
                    else
                    {
                        node = traverse1 ? child1 : child2; // 下一步前往这里
                        if (traverse1 && traverse2)
                        {
                            stack[++top] = child2; // 保存另一个稍后处理
                        }
                    }
                }
            }
        };

        /// <summary>
        /// 串行碰撞记录器:按 inverted 决定写入 (query, leaf) 还是 (leaf, query)
        /// </summary>
        /// <typeparam name="inverted">是否交换写入的索引顺序</typeparam>
        template<const bool inverted>
        struct SeqCollisionRecorder
        {
            FESparseIndices& _queryTri;
            /// <summary>
            /// 记录一对碰撞索引
            /// </summary>
            /// <param name="queryIdx">查询包围盒下标</param>
            /// <param name="leafIdx">叶子包围盒下标</param>
            /// <param name="ind">碰撞结果收集器</param>
            inline void record(int queryIdx, int leafIdx, FESparseIndices& ind) const
            {
                if (inverted)
                    ind.add(leafIdx, queryIdx);
                else
                    ind.add(queryIdx, leafIdx);
            }
            /// <summary>
            /// 获取本地结果收集器(串行实现直接返回共享的 FESparseIndices)
            /// </summary>
            /// <returns>结果收集器引用</returns>
            FESparseIndices& local()
            {
                return _queryTri;
            }
        };

        /// <summary>
        /// 自底向上合并子节点包围盒、构建内部节点包围盒的并行仿函数
        /// </summary>
        struct BuildInternalBoxes
        {
            FETArrayView<Box>       _nodeBBox;
            FETArrayView<int>       _counter;
            const FETArrayView<int> _nodeParent;
            const ViewPairInts    _children;

            /// <summary>
            /// 从叶节点向上更新各祖先内部节点的包围盒
            /// </summary>
            /// <param name="leaf">叶节点索引</param>
            void operator()(int leaf)
            {
                int node = Leaf2Node(leaf);
                do
                {
                    node         = _nodeParent[node];
                    int internal = Node2Internal(node);
                    if (atomicAdd(_counter[internal], 1) == 0)
                        return;
                    _nodeBBox[node] = _nodeBBox[_children[internal].first].Union(_nodeBBox[_children[internal].second]);
                } while (node != kRoot);
            }
        };

        /// <summary>
        /// 变换包围盒的仿函数:用仿射矩阵变换每个包围盒
        /// </summary>
        struct TransformBox
        {
            const mat3x4 transform;
            /// <summary>
            /// 对包围盒应用仿射变换
            /// </summary>
            /// <param name="box">待变换的包围盒</param>
            void operator()(Box& box)
            {
                box = box.Transform(transform);
            }
        };

        /// <summary>
        /// 将 10 位值按每 3 位间隔展开(spread),用于生成 Morton code
        /// </summary>
        /// <param name="v">待展开的值</param>
        /// <returns>展开后的交错位模式</returns>
        constexpr inline uint32_t spreadBits3(uint32_t v)
        {
            v = 0xFF0000FFu & (v * 0x00010001u);
            v = 0x0F00F00Fu & (v * 0x00000101u);
            v = 0xC30C30C3u & (v * 0x00000011u);
            v = 0x49249249u & (v * 0x00000005u);
            return v;
        }
    }

    /// <summary>
    /// 基于基数树(radix tree)的包围盒层次结构(BVH),支持并行碰撞查询
    /// </summary>
    class FECollider
    {
    public:
        /// <summary>
        /// 构造空碰撞器
        /// </summary>
        FECollider() {};

        /// <summary>
        /// 根据叶子包围盒及其 Morton code 构建碰撞层级树
        /// </summary>
        /// <param name="leafBB">叶子包围盒数组</param>
        /// <param name="leafMorton">与叶子一一对应的 Morton code 数组</param>
        FECollider(const FETArrayView<const Box>& leafBB, const FETArrayView<const uint32_t>& leafMorton)
        {
            ZoneScoped;
            DEBUG_ASSERT(leafBB.size() == leafMorton.size(), userErr, "vectors must be the same length");
            int num_nodes = int(2 * leafBB.size() - 1);
            // 分配并初始化成员
            _nodeBBox.resize(num_nodes);
            _nodeParent.resize(num_nodes, -1);
            _children.resize(leafBB.size() - 1, std::make_pair(-1, -1));
            // 组织树结构
            for_each_n(autoPolicy(NumInternal(), size_t(1e4)), countAt(0), NumInternal(),
                       CreateRadixTree(
                           {_nodeParent, _children, leafMorton}));
            UpdateBoxes(leafBB);
        }

        /// <summary>
        /// 尝试变换所有节点包围盒,仅当变换为轴对齐时执行
        /// </summary>
        /// <param name="transform">仿射变换矩阵</param>
        /// <returns>变换为轴对齐返回 true 并完成更新,否则返回 false</returns>
        bool Transform(mat3x4 transform)
        {
            ZoneScoped;
            bool axisAligned = true;
            for (int row : {0, 1, 2})
            {
                int count = 0;
                for (int col : {0, 1, 2})
                {
                    if (transform[col][row] == 0.0)
                        ++count;
                }
                if (count != 2)
                    axisAligned = false;
            }
            if (axisAligned)
            {
                for_each(autoPolicy(
                             _nodeBBox.size(), size_t(1e5)),
                         _nodeBBox.begin(), _nodeBBox.end(), [transform](Box& box)
                         { box = box.Transform(transform); });
            }
            return axisAligned;
        }

        /// <summary>
        /// 用新的叶子包围盒更新整棵树内部节点的包围盒
        /// </summary>
        /// <param name="leafBB">新的叶子包围盒数组</param>
        void UpdateBoxes(const FETArrayView<const Box>& leafBB)
        {
            ZoneScoped;
            DEBUG_ASSERT(leafBB.size() == NumLeaves(), userErr, "must have the same number of updated boxes as original");
            // 拷贝叶节点包围盒
            auto leaves = StridedRange(_nodeBBox.begin(), _nodeBBox.end(), 2);
            copy(leafBB.cbegin(), leafBB.cend(), leaves.begin());
            // 创建全局计数器
            Ints counter(NumInternal(), 0);
            // 对叶子并行执行,以保存内部节点的包围盒
            for_each_n(autoPolicy(NumInternal(), size_t(1e3)), countAt(0), NumLeaves(),
                       BuildInternalBoxes({_nodeBBox, counter, _nodeParent, _children}));
        }

        /// <summary>
        /// 用查询包围盒执行碰撞检测,结果写入给定的 FESparseIndices
        /// </summary>
        /// <typeparam name="selfCollision">是否检测自碰撞</typeparam>
        /// <typeparam name="inverted">是否交换写入的索引顺序</typeparam>
        /// <typeparam name="T">查询包围盒类型</typeparam>
        /// <param name="queriesIn">查询包围盒数组</param>
        /// <param name="queryTri">碰撞结果输出</param>
        template<const bool selfCollision = false, const bool inverted = false, typename T>
        void Collisions(const FETArrayView<const T>& queriesIn, FESparseIndices& queryTri) const
        {
            for_each_n(ExecutionPolicy::Seq, countAt(0), queriesIn.size(), FindCollision<T, selfCollision, SeqCollisionRecorder<inverted>>{queriesIn, _nodeBBox, _children, {queryTri}});
        }

        /// <summary>
        /// 用查询包围盒执行碰撞检测并返回结果
        /// </summary>
        /// <typeparam name="selfCollision">是否检测自碰撞</typeparam>
        /// <typeparam name="inverted">是否交换写入的索引顺序</typeparam>
        /// <typeparam name="T">查询包围盒类型</typeparam>
        /// <param name="queriesIn">查询包围盒数组</param>
        /// <returns>碰撞索引对集合</returns>
        template<const bool selfCollision = false, const bool inverted = false, typename T>
        FESparseIndices Collisions(const FETArrayView<const T>& queriesIn) const
        {
            FESparseIndices result;
            Collisions<selfCollision, inverted, T>(queriesIn, result);
            return result;
        }

        /// <summary>
        /// 根据位置与包围盒计算 30 位 Morton code
        /// </summary>
        /// <param name="position">空间位置</param>
        /// <param name="bBox">参考包围盒</param>
        /// <returns>Morton code</returns>
        static uint32_t MortonCode(vec3 position, Box bBox)
        {
            vec3 xyz   = (position - bBox.min) / (bBox.max - bBox.min);
            xyz        = glm::min(vec3(1023.0), glm::max(vec3(0.0), 1024.0 * xyz));
            uint32_t x = spreadBits3(static_cast<uint32_t>(xyz.x));
            uint32_t y = spreadBits3(static_cast<uint32_t>(xyz.y));
            uint32_t z = spreadBits3(static_cast<uint32_t>(xyz.z));
            return x * 4 + y * 2 + z;
        }

    private:
        Boxs _nodeBBox;
        Ints _nodeParent;
        // 偶数节点为叶子,奇数节点为内部节点,根节点为 1
        PairInts _children;

        /// <summary>
        /// 内部节点数量,即子节点对数组的长度
        /// </summary>
        /// <returns>内部节点数</returns>
        size_t NumInternal() const
        {
            return _children.size();
        };
        /// <summary>
        /// 叶节点数量,空树时为 0
        /// </summary>
        /// <returns>叶节点数</returns>
        size_t NumLeaves() const
        {
            return _children.empty() ? 0 : (NumInternal() + 1);
        };
    };

}
