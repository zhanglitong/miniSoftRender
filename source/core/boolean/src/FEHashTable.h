#pragma     once
#include    <stdint.h>
#include    <atomic>
#include    "./FEUtils.h"
#include    "../include/FETArray.h"

namespace
{
    using Uint64 = unsigned long long int;
    typedef Uint64 (*hash_fun_t)(Uint64);
    inline constexpr Uint64 kOpen = std::numeric_limits<Uint64>::max();

    /// <summary>
    /// 原子比较交换:若 target 等于 compare 则写入 val
    /// </summary>
    /// <typeparam name="T">元素类型</typeparam>
    /// <param name="target">目标位置</param>
    /// <param name="compare">期望的旧值</param>
    /// <param name="val">要写入的新值</param>
    /// <returns>交换前的原值</returns>
    template<typename T>
    T atomicCAS(T& target, T compare, T val)
    {
        std::atomic<T>& tar = reinterpret_cast<std::atomic<T>&>(target);
        tar.compare_exchange_strong(compare, val, std::memory_order_acq_rel);
        return compare;
    }

    /// <summary>
    /// 原子写:以 release 语义向目标位置写入值
    /// </summary>
    /// <typeparam name="T">元素类型</typeparam>
    /// <param name="target">目标位置</param>
    /// <param name="val">要写入的值</param>
    template<typename T>
    void atomicStore(T& target, T val)
    {
        std::atomic<T>& tar = reinterpret_cast<std::atomic<T>&>(target);
        // release 语义已足够,虽然并不是很适合一般场合
        tar.store(val, std::memory_order_release);
    }

    /// <summary>
    /// 原子读:以 acquire 语义读取目标位置的值
    /// </summary>
    /// <typeparam name="T">元素类型</typeparam>
    /// <param name="target">目标位置</param>
    /// <returns>读取到的值</returns>
    template<typename T>
    T atomicLoad(const T& target)
    {
        const std::atomic<T>& tar = reinterpret_cast<const std::atomic<T>&>(target);
        // acquire 语义已足够,虽然并不通用
        return tar.load(std::memory_order_acquire);
    }

    // https://stackoverflow.com/questions/664014/what-integer-hash-function-are-good-that-accepts-an-integer-hash-key
    /// <summary>
    /// 64 位整数哈希函数(splitmix64 变体),用于哈希表索引
    /// </summary>
    /// <param name="x">输入值</param>
    /// <returns>混合后的哈希值</returns>
    inline Uint64 hash64bit(Uint64 x)
    {
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        x = x ^ (x >> 31);
        return x;
    }
}

namespace   FE
{
    /// <summary>
    /// 设备端(可并行调用)的开放寻址哈希表视图,基于外部提供的键值存储与计数
    /// </summary>
    /// <typeparam name="V">值类型</typeparam>
    /// <typeparam name="H">哈希函数,默认 hash64bit</typeparam>
    template<typename V, hash_fun_t H = hash64bit>
    class FEHashTableD
    {
    public:
        /// <summary>
        /// 用外部键值数组、已用槽位计数及探测步长构造哈希表视图
        /// </summary>
        /// <param name="keys">键数组(空槽为 kOpen)</param>
        /// <param name="values">值数组</param>
        /// <param name="used">已用槽位计数</param>
        /// <param name="step">冲突时的探测步长</param>
        FEHashTableD(FETArray<Uint64>& keys, FETArray<V>& values, std::atomic<size_t>& used,
                   uint32_t step = 1)
            : _step{step}, _keys{keys}, _values{values}, _used{used}
        {
        }

        /// <summary>
        /// 哈希表容量(槽位总数)
        /// </summary>
        /// <returns>槽位数量</returns>
        int size() const
        {
            return (int)_keys.size();
        }

        /// <summary>
        /// 判断哈希表是否已超过半满
        /// </summary>
        /// <returns>载荷因子超过 0.5 返回 true</returns>
        bool full() const
        {
            return _used.load(std::memory_order_relaxed) * 2 > static_cast<size_t>(size());
        }

        /// <summary>
        /// 插入一个键值对;键已存在或表已满时直接返回
        /// </summary>
        /// <param name="key">键</param>
        /// <param name="val">值</param>
        void insert(Uint64 key, const V& val)
        {
            uint32_t idx = H(key) & (size() - 1);
            while (1)
            {
                if (full())
                    return;
                Uint64&      k     = _keys[idx];
                const Uint64 found = atomicCAS(k, kOpen, key);
                if (found == kOpen)
                {
                    _used.fetch_add(1, std::memory_order_relaxed);
                    _values[idx] = val;
                    return;
                }
                if (found == key)
                    return;
                idx = (idx + _step) & (size() - 1);
            }
        }

        /// <summary>
        /// 按键查找值引用;键不存在时命中空槽并返回该槽位的默认值
        /// </summary>
        /// <param name="key">键</param>
        /// <returns>值引用</returns>
        V& operator[](Uint64 key)
        {
            uint32_t idx = H(key) & (size() - 1);
            while (1)
            {
                const Uint64 k = atomicLoad(_keys[idx]);
                if (k == key || k == kOpen)
                {
                    return _values[idx];
                }
                idx = (idx + _step) & (size() - 1);
            }
        }

        /// <summary>
        /// 按键查找常量值引用;键不存在时返回空槽位的默认值
        /// </summary>
        /// <param name="key">键</param>
        /// <returns>常量值引用</returns>
        const V& operator[](Uint64 key) const
        {
            uint32_t idx = H(key) & (size() - 1);
            while (1)
            {
                const Uint64 k = atomicLoad(_keys[idx]);
                if (k == key || k == kOpen)
                {
                    return _values[idx];
                }
                idx = (idx + _step) & (size() - 1);
            }
        }

        /// <summary>
        /// 读取指定槽位的键(原子读)
        /// </summary>
        /// <param name="idx">槽位下标</param>
        /// <returns>该槽位存储的键</returns>
        Uint64 keyAt(int idx) const
        {
            return atomicLoad(_keys[idx]);
        }
        /// <summary>
        /// 获取指定槽位的值引用
        /// </summary>
        /// <param name="idx">槽位下标</param>
        /// <returns>值引用</returns>
        V& at(int idx)
        {
            return _values[idx];
        }
        /// <summary>
        /// 获取指定槽位的常量值引用
        /// </summary>
        /// <param name="idx">槽位下标</param>
        /// <returns>常量值引用</returns>
        const V& at(int idx) const
        {
            return _values[idx];
        }

    private:
        uint32_t             _step;
        FETArrayView<Uint64>   _keys;
        FETArrayView<V>        _values;
        std::atomic<size_t>& _used;
    };

    /// <summary>
    /// 拥有存储的开放寻址哈希表,键为 64 位整数,支持复制与并行视图
    /// </summary>
    /// <typeparam name="V">值类型</typeparam>
    /// <typeparam name="H">哈希函数,默认 hash64bit</typeparam>
    template<typename V, hash_fun_t H = hash64bit>
    class FEHashTable
    {
    public:
        /// <summary>
        /// 构造哈希表,内部槽位数量向上取整为 2 的幂
        /// </summary>
        /// <param name="size">期望的最小槽位数量</param>
        /// <param name="step">冲突时的探测步长</param>
        FEHashTable(size_t size, uint32_t step = 1)
            : _keys{size == 0 ? 0 : 1_uz << (int)ceil(log2(size)), kOpen},
              _values{size == 0 ? 0 : 1_uz << (int)ceil(log2(size)), {}},
              _step(step)
        {
        }

        /// <summary>
        /// 拷贝构造:复制键值存储与已用计数
        /// </summary>
        /// <param name="other">被拷贝的哈希表</param>
        FEHashTable(const FEHashTable& other)
            : _keys(other._keys), _values(other._values), _step(other._step)
        {
            _used.store(other._used.load());
        }

        /// <summary>
        /// 拷贝赋值:复制键值存储、已用计数与探测步长
        /// </summary>
        /// <param name="other">被赋值的哈希表</param>
        /// <returns>自身引用</returns>
        FEHashTable& operator=(const FEHashTable& other)
        {
            if (this == &other)
                return *this;
            _keys   = other._keys;
            _values = other._values;
            _used.store(other._used.load());
            _step = other._step;
            return *this;
        }

        /// <summary>
        /// 创建可并行使用的设备端视图
        /// </summary>
        /// <returns>共享同一存储的 FEHashTableD 视图</returns>
        FEHashTableD<V, H> D()
        {
            return {_keys, _values, _used, _step};
        }

        /// <summary>
        /// 已插入的条目数量
        /// </summary>
        /// <returns>条目数</returns>
        int entries() const
        {
            return (int)_used.load(std::memory_order_relaxed);
        }

        /// <summary>
        /// 槽位总数
        /// </summary>
        /// <returns>槽位数量</returns>
        size_t size() const
        {
            return _keys.size();
        }

        /// <summary>
        /// 判断哈希表是否已超过半满
        /// </summary>
        /// <returns>载荷因子超过 0.5 返回 true</returns>
        bool full() const
        {
            return _used.load(std::memory_order_relaxed) * 2 > size();
        }

        /// <summary>
        /// 已用槽位占比
        /// </summary>
        /// <returns>填充比例(0 到 1)</returns>
        double filledFraction() const
        {
            return static_cast<double>(_used.load(std::memory_order_relaxed)) / size();
        }

        /// <summary>
        /// 获取内部值数组
        /// </summary>
        /// <returns>值数组引用</returns>
        FETArray<V>& getValueStore()
        {
            return _values;
        }

        /// <summary>
        /// 返回表示空槽的键值
        /// </summary>
        /// <returns>空槽标记 kOpen</returns>
        static Uint64 open()
        {
            return kOpen;
        }

    private:
        FETArray<Uint64>      _keys;
        FETArray<V>           _values;
        std::atomic<size_t> _used = 0;
        uint32_t            _step;
    };
}
