#pragma     once
#include    <atomic>
#include    <memory>
#include    <mutex>
#include    <unordered_map>
#include    <iterator>
#include    <type_traits>
#include    "../include/FETArray.h"
#include    "../include/FECommon.h"
#include    "../include/FEOptionalAssert.h"

namespace   FE
{
    /// <summary>
    /// 按 new2Old 映射重排 FETArray 的元素
    /// </summary>
    /// <typeparam name="T">元素类型</typeparam>
    /// <typeparam name="T1">下标类型</typeparam>
    /// <param name="inOut">待重排的数组</param>
    /// <param name="new2Old">新下标到旧下标的映射</param>
    template<typename T, typename T1>
    inline void permute(FETArray<T>& inOut, const FETArray<T1>& new2Old)
    {
        FETArray<T> tmp(std::move(inOut));
        inOut.resize(new2Old.size());
        gather(new2Old.begin(), new2Old.end(), tmp.begin(), inOut.begin());
    }

    /// <summary>
    /// 按 new2Old 映射重排 std::vector 的元素
    /// </summary>
    /// <typeparam name="T">元素类型</typeparam>
    /// <typeparam name="T1">下标类型</typeparam>
    /// <param name="inOut">待重排的向量</param>
    /// <param name="new2Old">新下标到旧下标的映射</param>
    template<typename T, typename T1>
    inline void permute(std::vector<T>& inOut, const FETArray<T1>& new2Old)
    {
        std::vector<T> tmp(std::move(inOut));
        inOut.resize(new2Old.size());
        gather(new2Old.begin(), new2Old.end(), tmp.begin(), inOut.begin());
    }

    /// <summary>
    /// 原子加法:将 add 加到 target 上
    /// </summary>
    /// <typeparam name="T">数值类型</typeparam>
    /// <param name="target">目标变量</param>
    /// <param name="add">加数</param>
    /// <returns>加法执行前的旧值</returns>
    template<typename T>
    inline T atomicAdd(T& target, T add)
    {
        std::atomic<T>& tar     = reinterpret_cast<std::atomic<T>&>(target);
        T               old_val = tar.load();
        while (!tar.compare_exchange_weak(old_val, old_val + add, std::memory_order_seq_cst))
        {
        }
        return old_val;
    }

    /// <summary>
    /// int 特化:用 fetch_add 实现原子加法
    /// </summary>
    /// <param name="target">目标变量</param>
    /// <param name="add">加数</param>
    /// <returns>加法执行前的旧值</returns>
    template<>
    inline int atomicAdd(int& target, int add)
    {
        std::atomic<int>& tar     = reinterpret_cast<std::atomic<int>&>(target);
        int               old_val = tar.fetch_add(add, std::memory_order_seq_cst);
        return old_val;
    }

    /// <summary>
    /// 线程安全的共享指针包装:通过带锁的守卫对象访问内部值
    /// </summary>
    /// <typeparam name="T">被管理对象的类型</typeparam>
    template<typename T>
    class ConcurrentSharedPtr
    {
    public:
        /// <summary>
        /// 用给定值构造共享对象
        /// </summary>
        /// <param name="value">初始值</param>
        ConcurrentSharedPtr(T value)
            : _impl(std::make_shared<T>(value))
        {
        }
        /// <summary>
        /// 拷贝构造:共享同一内部对象与互斥锁
        /// </summary>
        /// <param name="other">被拷贝的对象</param>
        ConcurrentSharedPtr(const ConcurrentSharedPtr<T>& other)
            : _impl(other._impl), _mutex(other.mutex)
        {
        }
        /// <summary>
        /// 访问守卫:构造时加锁、析构时解锁,提供对内部值的访问
        /// </summary>
        class SharedPtrGuard
        {
        public:
            /// <summary>
            /// 构造守卫并立即加锁
            /// </summary>
            /// <param name="mutex">递归互斥锁</param>
            /// <param name="content">受保护的内容指针</param>
            SharedPtrGuard(std::recursive_mutex* mutex, T* content)
                : _mutex(mutex), _content(content)
            {
                mutex->lock();
            }
            /// <summary>
            /// 析构守卫并解锁
            /// </summary>
            ~SharedPtrGuard()
            {
                _mutex->unlock();
            }

            /// <summary>
            /// 解引用获取内部值
            /// </summary>
            /// <returns>内部值的引用</returns>
            T& operator*()
            {
                return *_content;
            }
            /// <summary>
            /// 通过指针访问内部成员
            /// </summary>
            /// <returns>内部内容指针</returns>
            T* operator->()
            {
                return _content;
            }

        private:
            std::recursive_mutex* _mutex;
            T*                    _content;
        };
        /// <summary>
        /// 获取已加锁的访问守卫
        /// </summary>
        /// <returns>守卫对象</returns>
        SharedPtrGuard GetGuard()
        {
            return SharedPtrGuard(_mutex.get(), _impl.get());
        };
        /// <summary>
        /// 当前共享指针的引用计数
        /// </summary>
        /// <returns>引用计数</returns>
        unsigned int UseCount()
        {
            return _impl.use_count();
        };

    private:
        std::shared_ptr<T>                    _impl;
        std::shared_ptr<std::recursive_mutex> _mutex = std::make_shared<std::recursive_mutex>();
    };

    /// <summary>
    /// 并查集(union-find):按秩合并,用于求连通分量
    /// </summary>
    /// <typeparam name="I">下标类型</typeparam>
    /// <typeparam name="R">秩类型</typeparam>
    template<typename I = int, typename R = unsigned char>
    struct UnionFind
    {
        using IType = I;
        using RType = R;
        FETArray<I> _parents;
        // 我们采用按秩合并
        // 注意秩被整体偏移了 1,秩为 0 表示它不与任何
        // 其他节点连通
        FETArray<R> _ranks;

        /// <summary>
        /// 构造含 numNodes 个独立节点的并查集
        /// </summary>
        /// <param name="numNodes">节点数量</param>
        UnionFind(I numNodes)
            : _parents(numNodes), _ranks(numNodes, 0)
        {
            sequence(_parents.begin(), _parents.end());
        }

        /// <summary>
        /// 查找元素所在集合的代表元,带路径压缩
        /// </summary>
        /// <param name="x">元素下标</param>
        /// <returns>代表元下标</returns>
        inline I find(I x)
        {
            while (_parents[x] != x)
            {
                _parents[x] = _parents[_parents[x]];
                x           = _parents[x];
            }
            return x;
        }

        /// <summary>
        /// 按秩合并两个元素所在的集合
        /// </summary>
        /// <param name="x">第一个元素下标</param>
        /// <param name="y">第二个元素下标</param>
        inline void unionXY(I x, I y)
        {
            if (x == y)
                return;
            if (_ranks[x] == 0)
                _ranks[x] = 1;
            if (_ranks[y] == 0)
                _ranks[y] = 1;
            x = find(x);
            y = find(y);
            if (x == y)
                return;
            if (_ranks[x] < _ranks[y])
                std::swap(x, y);
            if (_ranks[x] == _ranks[y])
                _ranks[x]++;
            _parents[y] = x;
        }

        /// <summary>
        /// 计算所有连通分量,并给出每个节点所属的分量编号
        /// </summary>
        /// <param name="components">输出:每个节点所属的分量编号</param>
        /// <returns>连通分量数量</returns>
        inline I connectedComponents(std::vector<I>& components)
        {
            components.resize(_parents.size());
            I                        lonelyNodes = 0;
            std::unordered_map<I, I> toLabel;
            for (size_t i = 0; i < _parents.size(); ++i)
            {
                // 对大小为 1 的连通分量做了优化
                // 无需将它们放入哈希表
                if (_ranks[i] == 0)
                {
                    components[i] = static_cast<I>(toLabel.size()) + lonelyNodes++;
                    continue;
                }
                _parents[i] = find(static_cast<I>(i));
                auto iter   = toLabel.find(_parents[i]);
                if (iter == toLabel.end())
                {
                    I s = static_cast<I>(toLabel.size()) + lonelyNodes;
                    toLabel.insert(std::make_pair(_parents[i], s));
                    components[i] = s;
                }
                else
                {
                    components[i] = iter->second;
                }
            }
            return (int)toLabel.size() + lonelyNodes;
        }
    };

    /// <summary>
    /// 恒等仿函数,原样返回输入值
    /// </summary>
    /// <typeparam name="T">输入与输出类型</typeparam>
    template<typename T>
    struct Identity
    {
        /// <summary>
        /// 返回输入值本身
        /// </summary>
        /// <param name="v">输入值</param>
        /// <returns>输入值</returns>
        inline T operator()(T v) const
        {
            return v;
        }
    };

    /// <summary>
    /// 取反仿函数
    /// </summary>
    /// <typeparam name="T">数值类型</typeparam>
    template<typename T>
    struct Negate
    {
        /// <summary>
        /// 返回输入值的相反数
        /// </summary>
        /// <param name="v">输入值</param>
        /// <returns>相反数</returns>
        inline T operator()(T v) const
        {
            return -v;
        }
    };

    /// <summary>
    /// 判断三个点的绕向:逆时针、顺时针或在容差内共线
    /// </summary>
    /// <param name="p0">第一个点</param>
    /// <param name="p1">第二个点</param>
    /// <param name="p2">第三个点</param>
    /// <param name="tol">判断共线的容差</param>
    /// <returns>逆时针返回 1,顺时针返回 -1,在容差内共线返回 0</returns>
    inline int isCCW(vec2 p0, vec2 p1, vec2 p2, double tol)
    {
        vec2   v1    = p1 - p0;
        vec2   v2    = p2 - p0;
        double area  = fma(v1.x, v2.y, -v1.y * v2.x);
        double base2 = glm::max(glm::dot(v1, v1), glm::dot(v2, v2));
        if (area * area * 4 <= base2 * tol * tol)
            return 0;
        else
            return area > 0 ? 1 : -1;
    }

    /// <summary>
    /// 将 3x4 仿射矩阵扩展为 4x4 齐次矩阵
    /// </summary>
    /// <param name="a">3x4 仿射矩阵</param>
    /// <returns>4x4 齐次矩阵</returns>
    inline mat4d Mat4(mat3x4 a)
    {
        return mat4d({a[0], 0}, {a[1], 0}, {a[2], 0}, {a[3], 1});
    }
    /// <summary>
    /// 将 2x3 仿射矩阵扩展为 3x3 齐次矩阵
    /// </summary>
    /// <param name="a">2x3 仿射矩阵</param>
    /// <returns>3x3 齐次矩阵</returns>
    inline mat3d Mat3(mat2x3 a)
    {
        return mat3d({a[0], 0}, {a[1], 0}, {a[2], 1});
    }
}
