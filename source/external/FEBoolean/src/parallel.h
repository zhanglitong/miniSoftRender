#pragma once

#include    <algorithm>
#include    <numeric>

#include    <iterator>
#include    <type_traits>

namespace   manifold
{
    /// <summary>
    /// 惰性变换迭代器:解引用时先对底层元素应用一元函数 F
    /// </summary>
    /// <remarks>赋值只复制底层迭代器,函数对象保持不变;用于 transform_reduce 等组合操作</remarks>
    /// <typeparam name="F">作用于元素的一元函数类型</typeparam>
    /// <typeparam name="Iter">底层随机访问迭代器类型</typeparam>
    template<typename F, typename Iter>
    struct TransformItr
    {
    private:
        Iter _iter;
        F    _f;

    public:
        using pointer           = void;
        using reference         = std::invoke_result_t<F, typename std::iterator_traits<std::remove_const_t<Iter>>::value_type>;
        using difference_type   = typename std::iterator_traits<std::remove_const_t<Iter>>::difference_type;
        using value_type        = reference;
        using iterator_category = typename std::iterator_traits<std::remove_const_t<Iter>>::iterator_category;

        /// <summary>
        /// 以底层迭代器与变换函数构造适配器
        /// </summary>
        /// <param name="_iter">底层迭代器</param>
        /// <param name="f">变换函数</param>
        constexpr TransformItr(Iter _iter, F f)
            : _iter(_iter), _f(f)
        {
        }

        /// <summary>
        /// 赋值运算:只复制底层迭代器,函数对象保持不变
        /// </summary>
        /// <param name="other">另一个变换迭代器</param>
        /// <returns>自身引用</returns>
        TransformItr& operator=(const TransformItr& other)
        {
            if (this == &other)
                return *this;
            // 不复制函数对象,两者应相同
            _iter = other._iter;
            return *this;
        }

        /// <summary>
        /// 解引用,返回对当前元素应用变换函数后的结果
        /// </summary>
        /// <returns>变换结果</returns>
        constexpr reference operator*() const
        {
            return _f(*_iter);
        }

        /// <summary>
        /// 按下标访问,返回对第 i 个元素应用变换函数后的结果
        /// </summary>
        /// <param name="i">相对下标</param>
        /// <returns>变换结果</returns>
        constexpr reference operator[](size_t i) const
        {
            return _f(_iter[i]);
        }

        /// <summary>
        /// 前置自增,底层迭代器后移一位
        /// </summary>
        /// <returns>自身引用</returns>
        TransformItr& operator++()
        {
            _iter += 1;
            return *this;
        }

        /// <summary>
        /// 后置自增,底层迭代器后移一位
        /// </summary>
        /// <returns>自增前的副本</returns>
        TransformItr operator++(int)
        {
            auto old = *this;
            operator++();
            return old;
        }

        /// <summary>
        /// 前置自减,底层迭代器前移一位
        /// </summary>
        /// <returns>自身引用</returns>
        TransformItr& operator--()
        {
            _iter -= 1;
            return *this;
        }

        /// <summary>
        /// 后置自减,底层迭代器前移一位
        /// </summary>
        /// <returns>自减前的副本</returns>
        TransformItr operator--(int)
        {
            auto old = *this;
            operator--();
            return old;
        }

        /// <summary>
        /// 底层迭代器后移 n 位,返回新的变换迭代器
        /// </summary>
        /// <param name="n">偏移量</param>
        /// <returns>新的变换迭代器</returns>
        constexpr TransformItr operator+(size_t n) const
        {
            return TransformItr(_iter + n, _f);
        }

        /// <summary>
        /// 底层迭代器后移 n 位
        /// </summary>
        /// <param name="n">偏移量</param>
        /// <returns>自身引用</returns>
        TransformItr& operator+=(size_t n)
        {
            _iter += n;
            return *this;
        }

        /// <summary>
        /// 底层迭代器前移 n 位,返回新的变换迭代器
        /// </summary>
        /// <param name="n">偏移量</param>
        /// <returns>新的变换迭代器</returns>
        constexpr TransformItr operator-(size_t n) const
        {
            return TransformItr(_iter - n, _f);
        }

        /// <summary>
        /// 底层迭代器前移 n 位
        /// </summary>
        /// <param name="n">偏移量</param>
        /// <returns>自身引用</returns>
        TransformItr& operator-=(size_t n)
        {
            _iter -= n;
            return *this;
        }

        /// <summary>
        /// 判断两个变换迭代器是否指向同一位置
        /// </summary>
        /// <param name="other">另一个变换迭代器</param>
        /// <returns>相等返回 true</returns>
        constexpr bool operator==(TransformItr other) const
        {
            return _iter == other._iter;
        }

        /// <summary>
        /// 判断两个变换迭代器是否指向不同位置
        /// </summary>
        /// <param name="other">另一个变换迭代器</param>
        /// <returns>不相等返回 true</returns>
        constexpr bool operator!=(TransformItr other) const
        {
            return !(_iter == other._iter);
        }

        /// <summary>
        /// 比较两个变换迭代器的先后顺序
        /// </summary>
        /// <param name="other">另一个变换迭代器</param>
        /// <returns>当前位置更靠前返回 true</returns>
        constexpr bool operator<(TransformItr other) const
        {
            return _iter < other._iter;
        }

        /// <summary>
        /// 计算两个变换迭代器之间的距离
        /// </summary>
        /// <param name="other">另一个变换迭代器</param>
        /// <returns>元素个数之差</returns>
        constexpr difference_type operator-(TransformItr other) const
        {
            return _iter - other._iter;
        }

        /// <summary>
        /// 隐式转换为底层迭代器带 const 的同类适配器
        /// </summary>
        /// <returns>转换结果</returns>
        constexpr operator TransformItr<F, const Iter>() const
        {
            return TransformItr(_f, _iter);
        }
    };

    /// <summary>
    /// 计数迭代器:解引用返回计数器当前值,常用作生成整数索引序列的随机访问迭代器
    /// </summary>
    /// <typeparam name="T">计数器类型</typeparam>
    template<typename T>
    struct CountingItr
    {
    private:
        T _counter;

    public:
        using pointer           = void;
        using reference         = T;
        using difference_type   = std::make_signed_t<T>;
        using value_type        = T;
        using iterator_category = std::random_access_iterator_tag;

        /// <summary>
        /// 以初始计数值构造计数迭代器
        /// </summary>
        /// <param name="counter">初始计数值</param>
        constexpr CountingItr(T counter)
            : _counter(counter)
        {
        }

        /// <summary>
        /// 返回当前计数值
        /// </summary>
        /// <returns>当前计数</returns>
        constexpr value_type operator*() const
        {
            return _counter;
        }
        /// <summary>
        /// 返回计数加上偏移量 i 后的值
        /// </summary>
        /// <param name="i">相对偏移量</param>
        /// <returns>计数加偏移量的结果</returns>
        constexpr value_type operator[](T i) const
        {
            return _counter + i;
        }

        /// <summary>
        /// 前置自增,计数器加一
        /// </summary>
        /// <returns>自身引用</returns>
        CountingItr& operator++()
        {
            _counter += 1;
            return *this;
        }

        /// <summary>
        /// 后置自增,计数器加一
        /// </summary>
        /// <returns>自增前的副本</returns>
        CountingItr operator++(int)
        {
            auto old = *this;
            operator++();
            return old;
        }

        /// <summary>
        /// 前置自减,计数器减一
        /// </summary>
        /// <returns>自身引用</returns>
        CountingItr& operator--()
        {
            _counter -= 1;
            return *this;
        }

        /// <summary>
        /// 后置自减,计数器减一
        /// </summary>
        /// <returns>自减前的副本</returns>
        CountingItr operator--(int)
        {
            auto old = *this;
            operator--();
            return old;
        }

        /// <summary>
        /// 计数器增加 n,返回新的计数迭代器
        /// </summary>
        /// <param name="n">偏移量</param>
        /// <returns>新的计数迭代器</returns>
        constexpr CountingItr operator+(T n) const
        {
            return CountingItr(_counter + n);
        }

        /// <summary>
        /// 计数器增加 n
        /// </summary>
        /// <param name="n">偏移量</param>
        /// <returns>自身引用</returns>
        CountingItr& operator+=(T n)
        {
            _counter += n;
            return *this;
        }

        /// <summary>
        /// 计数器减少 n,返回新的计数迭代器
        /// </summary>
        /// <param name="n">偏移量</param>
        /// <returns>新的计数迭代器</returns>
        constexpr CountingItr operator-(T n) const
        {
            return CountingItr(_counter - n);
        }

        /// <summary>
        /// 计数器减少 n
        /// </summary>
        /// <param name="n">偏移量</param>
        /// <returns>自身引用</returns>
        CountingItr& operator-=(T n)
        {
            _counter -= n;
            return *this;
        }

        /// <summary>
        /// 判断两个计数迭代器的计数值是否相等
        /// </summary>
        /// <param name="a">第一个计数迭代器</param>
        /// <param name="b">第二个计数迭代器</param>
        /// <returns>相等返回 true</returns>
        constexpr friend bool operator==(CountingItr a, CountingItr b)
        {
            return a._counter == b._counter;
        }

        /// <summary>
        /// 判断两个计数迭代器的计数值是否不等
        /// </summary>
        /// <param name="a">第一个计数迭代器</param>
        /// <param name="b">第二个计数迭代器</param>
        /// <returns>不相等返回 true</returns>
        constexpr friend bool operator!=(CountingItr a, CountingItr b)
        {
            return a._counter != b._counter;
        }

        /// <summary>
        /// 比较两个计数迭代器的计数大小
        /// </summary>
        /// <param name="a">第一个计数迭代器</param>
        /// <param name="b">第二个计数迭代器</param>
        /// <returns>a 的计数更小返回 true</returns>
        constexpr friend bool operator<(CountingItr a, CountingItr b)
        {
            return a._counter < b._counter;
        }

        /// <summary>
        /// 计算两个计数迭代器的计数之差
        /// </summary>
        /// <param name="a">第一个计数迭代器</param>
        /// <param name="b">第二个计数迭代器</param>
        /// <returns>计数值之差</returns>
        constexpr friend difference_type operator-(CountingItr a, CountingItr b)
        {
            return a._counter - b._counter;
        }

        /// <summary>
        /// 隐式转换为计数类型带 const 的同类迭代器
        /// </summary>
        /// <returns>转换结果</returns>
        constexpr operator CountingItr<const T>() const
        {
            return CountingItr(_counter);
        }
    };

    /// <summary>
    /// 用整数 i 构造计数迭代器
    /// </summary>
    /// <param name="i">起始计数值</param>
    /// <returns>计数迭代器</returns>
    constexpr CountingItr<size_t> countAt(size_t i)
    {
        return CountingItr(i);
    }

    /// <summary>
    /// 步长范围适配器:以固定步长遍历底层区间
    /// </summary>
    /// <typeparam name="Iter">底层随机访问迭代器类型</typeparam>
    template<typename Iter>
    struct StridedRange
    {
    private:
        /// <summary>
        /// 带步长的随机访问迭代器:每次前进或后退跳过 _stride 个元素
        /// </summary>
        struct StridedRangeItr
        {
        private:
            Iter   _iter;
            size_t _stride;

        public:
            using pointer           = typename std::iterator_traits<std::remove_const_t<Iter>>::pointer;
            using reference         = typename std::iterator_traits<std::remove_const_t<Iter>>::reference;
            using difference_type   = typename std::iterator_traits<std::remove_const_t<Iter>>::difference_type;
            using value_type        = typename std::iterator_traits<std::remove_const_t<Iter>>::value_type;
            using iterator_category = typename std::iterator_traits<std::remove_const_t<Iter>>::iterator_category;

            /// <summary>
            /// 以底层迭代器与步长构造带步长迭代器
            /// </summary>
            /// <param name="_iter">底层迭代器</param>
            /// <param name="_stride">每次移动跨越的元素个数</param>
            constexpr StridedRangeItr(Iter _iter, int _stride)
                : _iter(_iter), _stride(_stride)
            {
            }

            /// <summary>
            /// 解引用,返回底层迭代器当前指向的元素
            /// </summary>
            /// <returns>当前元素引用</returns>
            inline constexpr reference operator*()
            {
                return *_iter;
            }

            /// <summary>
            /// 常量解引用,返回底层迭代器当前指向的元素
            /// </summary>
            /// <returns>当前元素的常量引用</returns>
            inline constexpr std::add_const_t<reference> operator*() const
            {
                return *_iter;
            }

            /// <summary>
            /// 按下标访问,返回第 i 个步长位置处的元素
            /// </summary>
            /// <param name="i">步数</param>
            /// <returns>元素引用</returns>
            inline constexpr reference operator[](size_t i)
            {
                return _iter[i * _stride];
            }

            /// <summary>
            /// 常量下标访问,返回第 i 个步长位置处的元素
            /// </summary>
            /// <param name="i">步数</param>
            /// <returns>元素的常量引用</returns>
            inline constexpr std::add_const_t<reference> operator[](size_t i) const
            {
                return _iter[i * _stride];
            }

            /// <summary>
            /// 前置自增,前进一个步长
            /// </summary>
            /// <returns>自身引用</returns>
            inline StridedRangeItr& operator++()
            {
                _iter += _stride;
                return *this;
            }

            /// <summary>
            /// 后置自增,前进一个步长
            /// </summary>
            /// <returns>自增前的副本</returns>
            inline StridedRangeItr operator++(int)
            {
                auto old = *this;
                operator++();
                return old;
            }

            /// <summary>
            /// 前置自减,后退一个步长
            /// </summary>
            /// <returns>自身引用</returns>
            inline StridedRangeItr& operator--()
            {
                _iter -= _stride;
                return *this;
            }

            /// <summary>
            /// 后置自减,后退一个步长
            /// </summary>
            /// <returns>自减前的副本</returns>
            inline StridedRangeItr operator--(int)
            {
                auto old = *this;
                operator--();
                return old;
            }

            /// <summary>
            /// 前进 n 个步长,返回新的迭代器
            /// </summary>
            /// <param name="n">步数</param>
            /// <returns>新的带步长迭代器</returns>
            inline constexpr StridedRangeItr operator+(size_t n) const
            {
                return StridedRangeItr(_iter + n * _stride, (int)_stride);
            }

            /// <summary>
            /// 前进 n 个步长
            /// </summary>
            /// <param name="n">步数</param>
            /// <returns>自身引用</returns>
            inline StridedRangeItr& operator+=(size_t n)
            {
                _iter += n * _stride;
                return *this;
            }

            /// <summary>
            /// 后退 n 个步长,返回新的迭代器
            /// </summary>
            /// <param name="n">步数</param>
            /// <returns>新的带步长迭代器</returns>
            inline constexpr StridedRangeItr operator-(size_t n) const
            {
                return StridedRangeItr(_iter - n * _stride, _stride);
            }

            /// <summary>
            /// 后退 n 个步长
            /// </summary>
            /// <param name="n">步数</param>
            /// <returns>自身引用</returns>
            inline StridedRangeItr& operator-=(size_t n)
            {
                _iter -= n * _stride;
                return *this;
            }

            /// <summary>
            /// 判断两个带步长迭代器是否指向同一位置
            /// </summary>
            /// <param name="a">第一个迭代器</param>
            /// <param name="b">第二个迭代器</param>
            /// <returns>相等返回 true</returns>
            inline constexpr friend bool operator==(StridedRangeItr a, StridedRangeItr b)
            {
                return a._iter == b._iter;
            }

            /// <summary>
            /// 判断两个带步长迭代器是否指向不同位置
            /// </summary>
            /// <param name="a">第一个迭代器</param>
            /// <param name="b">第二个迭代器</param>
            /// <returns>不相等返回 true</returns>
            inline constexpr friend bool operator!=(StridedRangeItr a, StridedRangeItr b)
            {
                return !(a._iter == b._iter);
            }

            /// <summary>
            /// 比较两个带步长迭代器的先后顺序
            /// </summary>
            /// <param name="a">第一个迭代器</param>
            /// <param name="b">第二个迭代器</param>
            /// <returns>a 更靠前返回 true</returns>
            inline constexpr friend bool operator<(StridedRangeItr a, StridedRangeItr b)
            {
                return a._iter < b._iter;
            }

            /// <summary>
            /// 计算两个带步长迭代器之间相隔的步数
            /// </summary>
            /// <param name="a">第一个迭代器</param>
            /// <param name="b">第二个迭代器</param>
            /// <returns>步数之差</returns>
            inline constexpr friend difference_type operator-(StridedRangeItr a, StridedRangeItr b)
            {
                // 注意:若 a._stride != b._stride,则此结果并无良好定义……
                return (a._iter - b._iter) / a._stride;
            }
        };
        Iter         _start;
        Iter         _end;
        const size_t _stride;

    public:
        /// <summary>
        /// 以起始迭代器、结束迭代器与步长构造范围
        /// </summary>
        /// <param name="start">区间起始迭代器</param>
        /// <param name="end">区间结束迭代器</param>
        /// <param name="_stride">遍历步长</param>
        constexpr StridedRange(Iter start, Iter end, size_t _stride)
            : _start(start), _end(end), _stride(_stride)
        {
        }

        /// <summary>
        /// 返回指向起始位置的带步长迭代器
        /// </summary>
        /// <returns>起始迭代器</returns>
        constexpr StridedRangeItr begin() const
        {
            return StridedRangeItr(_start, (int)_stride);
        }

        /// <summary>
        /// 返回尾部哨兵迭代器,按步长向上取整得到元素个数
        /// </summary>
        /// <returns>结束迭代器</returns>
        constexpr StridedRangeItr end() const
        {
            return StridedRangeItr(_start, (int)_stride) +
                   ((std::distance(_start, _end) + ((int)_stride - 1)) / (int)_stride);
        }
    };
}

namespace   manifold
{
    /// <summary>
    /// 串行与并行策略的默认元素数阈值:不超过该值时按串行处理
    /// </summary>
    constexpr size_t kSeqThreshold = (size_t)1e4;

    /// <summary>
    /// 执行策略:Par 表示并行,Seq 表示串行
    /// </summary>
    enum class ExecutionPolicy
    {
        Par,
        Seq,
    };

    /// <summary>
    /// 按元素数量选择执行策略:不超过阈值时串行,否则并行
    /// </summary>
    /// <param name="size">待处理的元素数量</param>
    /// <param name="threshold">串行阈值,默认取 kSeqThreshold</param>
    /// <returns>选定的执行策略</returns>
    inline constexpr ExecutionPolicy autoPolicy(size_t size, size_t threshold = kSeqThreshold)
    {
        if (size <= threshold)
        {
            return ExecutionPolicy::Seq;
        }
        return ExecutionPolicy::Par;
    }

    /// <summary>
    /// 按区间长度选择执行策略:不超过阈值时串行,否则并行
    /// </summary>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <param name="threshold">串行阈值,默认取 kSeqThreshold</param>
    /// <returns>选定的执行策略</returns>
    /// <typeparam name="Iter">迭代器类型</typeparam>
    /// <typeparam name="Dummy">用于排除整型实参的 SFINAE 占位类型</typeparam>
    template<typename Iter, typename Dummy = std::enable_if_t<!std::is_integral_v<Iter>>>
    inline constexpr ExecutionPolicy autoPolicy(Iter first, Iter last, size_t threshold = kSeqThreshold)
    {
        if (static_cast<size_t>(std::distance(first, last)) <= threshold)
        {
            return ExecutionPolicy::Seq;
        }
        return ExecutionPolicy::Par;
    }

    /// <summary>
    /// 按给定执行策略将区间 [first, last) 复制到以 d_first 起始的输出区间
    /// </summary>
    /// <param name="policy">执行策略</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    template<typename InputIter, typename OutputIter>
    void copy(ExecutionPolicy policy, InputIter first, InputIter last, OutputIter d_first);
    /// <summary>
    /// 按区间长度自动选择执行策略,将区间 [first, last) 复制到以 d_first 起始的输出区间
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    template<typename InputIter, typename OutputIter>
    void copy(InputIter first, InputIter last, OutputIter d_first);

    /// <summary>
    /// 对区间 [first, last) 中的每个元素应用函数 f
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <param name="f">作用于每个元素的一元函数</param>
    /// <typeparam name="Iter">随机访问迭代器类型</typeparam>
    /// <typeparam name="F">一元函数类型</typeparam>
    template<typename Iter, typename F>
    void for_each(ExecutionPolicy policy, Iter first, Iter last, F f)
    {
        (void*)&policy;
        static_assert(std::is_convertible_v<typename std::iterator_traits<Iter>::iterator_category, std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");

        std::for_each(first, last, f);
    }

    /// <summary>
    /// 对区间 [first, first + n) 中的每个元素应用函数 f
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="n">元素个数</param>
    /// <param name="f">作用于每个元素的一元函数</param>
    /// <typeparam name="Iter">随机访问迭代器类型</typeparam>
    /// <typeparam name="F">一元函数类型</typeparam>
    template<typename Iter, typename F>
    void for_each_n(ExecutionPolicy policy, Iter first, size_t n, F f)
    {
        static_assert(std::is_convertible_v<typename std::iterator_traits<Iter>::iterator_category, std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");
        for_each(policy, first, first + n, f);
    }

    /// <summary>
    /// 以初值 init 和二元运算 f 对区间 [first, last) 做归约
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="init">归约初始值</param>
    /// <param name="f">二元归约运算</param>
    /// <returns>归约结果</returns>
    /// <remarks>二元运算需满足交换律与结合律,否则结果不确定;只支持随机访问迭代器</remarks>
    template<typename InputIter, typename BinaryOp,
             typename T = typename std::iterator_traits<InputIter>::value_type>
    T reduce(ExecutionPolicy policy, InputIter first, InputIter last, T init, BinaryOp f)
    {
        (void*)&policy;
        static_assert(std::is_convertible_v<
                          typename std::iterator_traits<InputIter>::iterator_category,
                          std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");

        return std::reduce(first, last, init, f);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,以初值 init 和二元运算 f 对区间 [first, last) 做归约
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="init">归约初始值</param>
    /// <param name="f">二元归约运算</param>
    /// <returns>归约结果</returns>
    /// <remarks>二元运算需满足交换律与结合律,否则结果不确定;只支持随机访问迭代器</remarks>
    template<typename InputIter, typename BinaryOp, typename T = typename std::iterator_traits<InputIter>::value_type>
    T reduce(InputIter first, InputIter last, T init, BinaryOp f)
    {
        return reduce(autoPolicy(first, last, (size_t)1e5), first, last, init, f);
    }

    /// <summary>
    /// 先对区间 [first, last) 的每个元素应用一元函数 g,再用二元运算 f 从初值 init 开始合并结果
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="init">归约初始值</param>
    /// <param name="f">二元归约运算</param>
    /// <param name="g">作用于单个元素的一元函数</param>
    /// <returns>变换归约结果</returns>
    /// <remarks>二元运算需满足交换律与结合律,否则结果不确定</remarks>
    template<typename InputIter, typename BinaryOp, typename UnaryOp,
             typename T = std::invoke_result_t<UnaryOp, typename std::iterator_traits<InputIter>::value_type>>
    T transform_reduce(ExecutionPolicy policy, InputIter first, InputIter last, T init, BinaryOp f, UnaryOp g)
    {
        return reduce(policy, TransformItr(first, g), TransformItr(last, g), init, f);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,先对每个元素应用一元函数 g,再用二元运算 f 从初值 init 开始合并结果
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="init">归约初始值</param>
    /// <param name="f">二元归约运算</param>
    /// <param name="g">作用于单个元素的一元函数</param>
    /// <returns>变换归约结果</returns>
    /// <remarks>二元运算需满足交换律与结合律,否则结果不确定</remarks>
    template<typename InputIter, typename BinaryOp, typename UnaryOp,
             typename T = std::invoke_result_t<UnaryOp, typename std::iterator_traits<InputIter>::value_type>>
    T transform_reduce(InputIter first, InputIter last, T init, BinaryOp f, UnaryOp g)
    {
        return manifold::reduce(TransformItr(first, g), TransformItr(last, g), init, f);
    }

    /// <summary>
    /// 计算区间 [first, last) 的包含式前缀和(累加),结果写入以 d_first 起始的输出区间
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <remarks>输入区间与输出区间必须相等或互不重叠;只支持随机访问迭代器</remarks>
    template<typename InputIter, typename OutputIter,
             typename T = typename std::iterator_traits<InputIter>::value_type>
    void inclusive_scan(ExecutionPolicy policy, InputIter first, InputIter last, OutputIter d_first)
    {
        (void*)&policy;
        static_assert(std::is_convertible_v<
                          typename std::iterator_traits<InputIter>::iterator_category,
                          std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");

        static_assert(std::is_convertible_v<
                          typename std::iterator_traits<OutputIter>::iterator_category,
                          std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");

        std::inclusive_scan(first, last, d_first);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,计算包含式前缀和并写入以 d_first 起始的输出区间
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <remarks>输入区间与输出区间必须相等或互不重叠;只支持随机访问迭代器</remarks>
    template<typename InputIter, typename OutputIter, typename T = typename std::iterator_traits<InputIter>::value_type>
    void inclusive_scan(InputIter first, InputIter last, OutputIter d_first)
    {
        return inclusive_scan(autoPolicy(first, last, (size_t)1e5), first, last, d_first);
    }

    /// <summary>
    /// 以二元运算 f、初值 init 与单位元 identity 计算区间 [first, last) 的排除式前缀和,结果写入以 d_first 起始的输出区间
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <param name="init">前缀和初始值</param>
    /// <param name="f">二元运算</param>
    /// <param name="identity">二元运算的单位元</param>
    /// <remarks>与串行版不同,这里要求提供单位元 identity,以便分块并行扫描后再合并;输入区间与输出区间必须相等或互不重叠</remarks>
    template<typename InputIter, typename OutputIter,
             typename BinOp = decltype(std::plus<typename std::iterator_traits<
                                           InputIter>::value_type>()),
             typename T     = typename std::iterator_traits<InputIter>::value_type>
    void exclusive_scan(ExecutionPolicy policy, InputIter first, InputIter last, OutputIter d_first, T init = static_cast<T>(0), BinOp f = std::plus<T>(), T identity = static_cast<T>(0))
    {

        (void*)&policy;
        (void*)&identity;
        static_assert(std::is_convertible_v<typename std::iterator_traits<InputIter>::iterator_category, std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");
        static_assert(std::is_convertible_v<typename std::iterator_traits<OutputIter>::iterator_category, std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");

        std::exclusive_scan(first, last, d_first, init, f);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,以二元运算 f、初值 init 与单位元 identity 计算排除式前缀和
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <param name="init">前缀和初始值</param>
    /// <param name="f">二元运算</param>
    /// <param name="identity">二元运算的单位元</param>
    /// <remarks>与串行版不同,这里要求提供单位元 identity,以便分块并行扫描后再合并;输入区间与输出区间必须相等或互不重叠</remarks>
    template<typename InputIter, typename OutputIter,
             typename BinOp = decltype(std::plus<typename std::iterator_traits<
                                           InputIter>::value_type>()),
             typename T     = typename std::iterator_traits<InputIter>::value_type>
    void exclusive_scan(InputIter first, InputIter last, OutputIter d_first,
                        T init = static_cast<T>(0), BinOp f = std::plus<T>(),
                        T identity = static_cast<T>(0))
    {
        exclusive_scan(autoPolicy(first, last, (size_t)1e5), first, last, d_first, init, f,
                       identity);
    }

    /// <summary>
    /// 对区间 [first, last) 应用函数 f,结果写入以 d_first 起始的输出区间
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <param name="f">一元变换函数</param>
    /// <remarks>输入区间与输出区间必须相等或互不重叠;只支持随机访问迭代器</remarks>
    template<typename InputIter, typename OutputIter, typename F>
    void transform(ExecutionPolicy policy, InputIter first, InputIter last, OutputIter d_first, F f)
    {
        (void*)&policy;
        static_assert(std::is_convertible_v<
                          typename std::iterator_traits<InputIter>::iterator_category,
                          std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");
        static_assert(
            std::is_convertible_v<
                typename std::iterator_traits<OutputIter>::iterator_category,
                std::random_access_iterator_tag>,
            "You can only parallelize RandomAccessIterator.");

        std::transform(first, last, d_first, f);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,对区间 [first, last) 应用函数 f 并写入以 d_first 起始的输出区间
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <param name="f">一元变换函数</param>
    /// <remarks>输入区间与输出区间必须相等或互不重叠;只支持随机访问迭代器</remarks>
    template<typename InputIter, typename OutputIter, typename F>
    void transform(InputIter first, InputIter last, OutputIter d_first, F f)
    {
        transform(autoPolicy(first, last, (size_t)1e5), first, last, d_first, f);
    }

    /// <summary>
    /// 按指定执行策略将输入区间 [first, last) 复制到以 d_first 起始的输出区间
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <remarks>输入区间与输出区间不得重叠;只支持随机访问迭代器</remarks>
    template<typename InputIter, typename OutputIter>
    void copy(ExecutionPolicy policy, InputIter first, InputIter last, OutputIter d_first)
    {
        (void*)&policy;
        static_assert(std::is_convertible_v<
                          typename std::iterator_traits<InputIter>::iterator_category,
                          std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");
        static_assert(
            std::is_convertible_v<
                typename std::iterator_traits<OutputIter>::iterator_category,
                std::random_access_iterator_tag>,
            "You can only parallelize RandomAccessIterator.");

        std::copy(first, last, d_first);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,将输入区间 [first, last) 复制到以 d_first 起始的输出区间
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <remarks>输入区间与输出区间不得重叠;只支持随机访问迭代器</remarks>
    template<typename InputIter, typename OutputIter>
    void copy(InputIter first, InputIter last, OutputIter d_first)
    {
        copy(autoPolicy(first, last, (size_t)1e6), first, last, d_first);
    }

    /// <summary>
    /// 按指定执行策略将输入区间 [first, first + n) 复制到以 d_first 起始的输出区间
    /// </summary>
    /// <param name="policy">执行策略</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="n">元素个数</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <remarks>输入区间与输出区间不得重叠</remarks>
    template<typename InputIter, typename OutputIter>
    void copy_n(ExecutionPolicy policy, InputIter first, size_t n, OutputIter d_first)
    {
        copy(policy, first, first + n, d_first);
    }

    /// <summary>
    /// 按元素个数自动选择执行策略,将输入区间 [first, first + n) 复制到以 d_first 起始的输出区间
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="n">元素个数</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <remarks>输入区间与输出区间不得重叠</remarks>
    template<typename InputIter, typename OutputIter>
    void copy_n(InputIter first, size_t n, OutputIter d_first)
    {
        copy(autoPolicy(n, (size_t)1e6), first, first + n, d_first);
    }

    /// <summary>
    /// 按指定执行策略用 value 填充区间 [first, last)
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <param name="value">填充值</param>
    template<typename OutputIter, typename T>
    void fill(ExecutionPolicy policy, OutputIter first, OutputIter last, T value)
    {
        (void*)&policy;
        static_assert(
            std::is_convertible_v<typename std::iterator_traits<OutputIter>::iterator_category, std::random_access_iterator_tag>,
            "You can only parallelize RandomAccessIterator.");
        std::fill(first, last, value);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,用 value 填充区间 [first, last)
    /// </summary>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <param name="value">填充值</param>
    template<typename OutputIter, typename T>
    void fill(OutputIter first, OutputIter last, T value)
    {
        fill(autoPolicy(first, last, (size_t)5e5), first, last, value);
    }

    /// <summary>
    /// 按指定执行策略统计区间 [first, last) 中满足谓词 pred 的元素个数,即 pred(x) == true 的个数
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="pred">一元谓词</param>
    /// <returns>满足条件的元素个数</returns>
    template<typename InputIter, typename P>
    size_t count_if(ExecutionPolicy policy, InputIter first, InputIter last, P pred)
    {
        (void*)&policy;
        return std::count_if(first, last, pred);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,统计区间 [first, last) 中满足谓词 pred 的元素个数
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="pred">一元谓词</param>
    /// <returns>满足条件的元素个数</returns>
    template<typename InputIter, typename P>
    size_t count_if(InputIter first, InputIter last, P pred)
    {
        return count_if(autoPolicy(first, last, (size_t)1e4), first, last, pred);
    }

    /// <summary>
    /// 按指定执行策略判断区间 [first, last) 中的元素是否都满足谓词 pred,即 pred(x) == true
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="pred">一元谓词</param>
    /// <returns>全部满足返回 true</returns>
    template<typename InputIter, typename P>
    bool all_of(ExecutionPolicy policy, InputIter first, InputIter last, P pred)
    {
        (void*)&policy;
        static_assert(std::is_convertible_v<
                          typename std::iterator_traits<InputIter>::iterator_category,
                          std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");

        return std::all_of(first, last, pred);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,判断区间 [first, last) 中的元素是否都满足谓词 pred
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="pred">一元谓词</param>
    /// <returns>全部满足返回 true</returns>
    template<typename InputIter, typename P>
    bool all_of(InputIter first, InputIter last, P pred)
    {
        return all_of(autoPolicy(first, last, (size_t)1e5), first, last, pred);
    }

    /// <summary>
    /// 按指定执行策略将区间 [first, last) 中满足谓词 pred 的元素复制到以 d_first 起始的输出区间
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <param name="pred">一元谓词,为 true 的元素被复制</param>
    /// <returns>指向输出区间有效末尾之后位置的迭代器,即 d_first 加上被复制的元素个数</returns>
    /// <remarks>保持稳定:输出区间中元素的相对顺序不变;输入区间与输出区间不得重叠</remarks>
    template<typename InputIter, typename OutputIter, typename P>
    OutputIter copy_if(ExecutionPolicy policy, InputIter first, InputIter last, OutputIter d_first, P pred)
    {
        (void*)&policy;
        static_assert(std::is_convertible_v<
                          typename std::iterator_traits<InputIter>::iterator_category,
                          std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");
        static_assert(
            std::is_convertible_v<
                typename std::iterator_traits<OutputIter>::iterator_category,
                std::random_access_iterator_tag>,
            "You can only parallelize RandomAccessIterator.");

        return std::copy_if(first, last, d_first, pred);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,将区间 [first, last) 中满足谓词 pred 的元素复制到以 d_first 起始的输出区间
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="d_first">输出区间起始迭代器</param>
    /// <param name="pred">一元谓词,为 true 的元素被复制</param>
    /// <returns>指向输出区间有效末尾之后位置的迭代器,即 d_first 加上被复制的元素个数</returns>
    /// <remarks>保持稳定:输出区间中元素的相对顺序不变;输入区间与输出区间不得重叠</remarks>
    template<typename InputIter, typename OutputIter, typename P>
    OutputIter copy_if(InputIter first, InputIter last, OutputIter d_first, P pred)
    {
        return copy_if(autoPolicy(first, last, (size_t)1e5), first, last, d_first, pred);
    }

    /// <summary>
    /// 按指定执行策略移除区间 [first, last) 中满足谓词 pred 的元素,返回新的逻辑末尾
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <param name="pred">一元谓词,为 true 的元素被移除</param>
    /// <returns>新的逻辑末尾迭代器 first + n,n 为未被移除的元素个数</returns>
    /// <remarks>保持稳定:保留元素的相对顺序不变;仅支持可平凡析构的类型</remarks>
    template<typename Iter, typename P,
             typename T = typename std::iterator_traits<Iter>::value_type>
    Iter remove_if(ExecutionPolicy policy, Iter first, Iter last, P pred)
    {
        (void*)&policy;
        static_assert(std::is_convertible_v<
                          typename std::iterator_traits<Iter>::iterator_category,
                          std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");
        static_assert(std::is_trivially_destructible_v<T>,
                      "Our simple implementation does not support types that are "
                      "not trivially destructable.");

        return std::remove_if(first, last, pred);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,移除区间 [first, last) 中满足谓词 pred 的元素
    /// </summary>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <param name="pred">一元谓词,为 true 的元素被移除</param>
    /// <returns>新的逻辑末尾迭代器 first + n,n 为未被移除的元素个数</returns>
    /// <remarks>保持稳定:保留元素的相对顺序不变;仅支持可平凡析构的类型</remarks>
    template<typename Iter, typename P,
             typename T = typename std::iterator_traits<Iter>::value_type>
    Iter remove_if(Iter first, Iter last, P pred)
    {
        return remove_if(autoPolicy(first, last, (size_t)1e4), first, last, pred);
    }

    /// <summary>
    /// 按指定执行策略移除区间 [first, last) 中等于 value 的元素,返回新的逻辑末尾
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <param name="value">要移除的值</param>
    /// <returns>新的逻辑末尾迭代器 first + n,n 为不等于 value 的元素个数</returns>
    /// <remarks>保持稳定:保留元素的相对顺序不变;仅支持可平凡析构的类型</remarks>
    template<typename Iter,
             typename T = typename std::iterator_traits<Iter>::value_type>
    Iter remove(ExecutionPolicy policy, Iter first, Iter last, T value)
    {
        (void*)&policy;
        static_assert(std::is_convertible_v<
                          typename std::iterator_traits<Iter>::iterator_category,
                          std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");
        static_assert(std::is_trivially_destructible_v<T>,
                      "Our simple implementation does not support types that are "
                      "not trivially destructable.");

        return std::remove(first, last, value);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,移除区间 [first, last) 中等于 value 的元素
    /// </summary>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <param name="value">要移除的值</param>
    /// <returns>新的逻辑末尾迭代器 first + n,n 为不等于 value 的元素个数</returns>
    /// <remarks>保持稳定:保留元素的相对顺序不变;仅支持可平凡析构的类型</remarks>
    template<typename Iter,
             typename T = typename std::iterator_traits<Iter>::value_type>
    Iter remove(Iter first, Iter last, T value)
    {
        return remove(autoPolicy(first, last, (size_t)1e4), first, last, value);
    }

    /// <summary>
    /// 按指定执行策略去除区间 [first, last) 中相邻的重复元素,每组只保留第一个
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <returns>新的逻辑末尾迭代器 new_last,区间 [first, new_last) 内没有相邻相等元素</returns>
    /// <remarks>保持稳定:保留元素的相对顺序不变;仅支持可平凡析构的类型</remarks>
    template<typename Iter,
             typename T = typename std::iterator_traits<Iter>::value_type>
    Iter unique(ExecutionPolicy policy, Iter first, Iter last)
    {
        (void*)&policy;
        static_assert(std::is_convertible_v<
                          typename std::iterator_traits<Iter>::iterator_category,
                          std::random_access_iterator_tag>,
                      "You can only parallelize RandomAccessIterator.");
        static_assert(std::is_trivially_destructible_v<T>,
                      "Our simple implementation does not support types that are "
                      "not trivially destructable.");

        return std::unique(first, last);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,去除区间 [first, last) 中相邻的重复元素
    /// </summary>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <returns>新的逻辑末尾迭代器 new_last,区间 [first, new_last) 内没有相邻相等元素</returns>
    /// <remarks>保持稳定:保留元素的相对顺序不变;仅支持可平凡析构的类型</remarks>
    template<typename Iter, typename T = typename std::iterator_traits<Iter>::value_type>
    Iter unique(Iter first, Iter last)
    {
        return unique(autoPolicy(first, last, (size_t)1e4), first, last);
    }

    /// <summary>
    /// 按指定执行策略将区间 [first, last) 升序排序
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <remarks>稳定排序:不可比较元素的相对顺序保持不变;仅支持可平凡析构的类型</remarks>
    template<typename Iterator, typename T = typename std::iterator_traits<Iterator>::value_type>
    void stable_sort(ExecutionPolicy policy, Iterator first, Iterator last)
    {
        (void*)&policy;
        std::stable_sort(first, last);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,将区间 [first, last) 升序排序
    /// </summary>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <remarks>稳定排序:不可比较元素的相对顺序保持不变;仅支持可平凡析构的类型</remarks>
    template<typename Iterator, typename T = typename std::iterator_traits<Iterator>::value_type>
    void stable_sort(Iterator first, Iterator last)
    {
        stable_sort(autoPolicy(first, last, (size_t)1e4), first, last);
    }

    /// <summary>
    /// 按指定执行策略使用比较函数 comp 对区间 [first, last) 排序
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <param name="comp">比较函数,返回 true 表示第一个参数应排在前面</param>
    /// <remarks>稳定排序:不可比较元素的相对顺序保持不变;仅支持可平凡析构的类型</remarks>
    template<typename Iterator,
             typename T    = typename std::iterator_traits<Iterator>::value_type,
             typename Comp = decltype(std::less<T>())>
    void stable_sort(ExecutionPolicy policy, Iterator first, Iterator last, Comp comp)
    {
        (void*)&policy;
        std::stable_sort(first, last, comp);
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,使用比较函数 comp 对区间 [first, last) 排序
    /// </summary>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    /// <param name="comp">比较函数,返回 true 表示第一个参数应排在前面</param>
    /// <remarks>稳定排序:不可比较元素的相对顺序保持不变;仅支持可平凡析构的类型</remarks>
    template<typename Iterator,
             typename T    = typename std::iterator_traits<Iterator>::value_type,
             typename Comp = decltype(std::less<T>())>
    void stable_sort(Iterator first, Iterator last, Comp comp)
    {
        stable_sort(autoPolicy(first, last, (size_t)1e4), first, last, comp);
    }

    /// <summary>
    /// 按映射把源区间元素散射到输出数组:对区间 [first, last) 中的下标 i,把第 i 个元素写入 outputFirst[mapFirst[i]]
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="mapFirst">映射区间起始迭代器,给出每个元素的目标下标</param>
    /// <param name="outputFirst">输出数组起始迭代器</param>
    /// <remarks>同一索引在映射区间中重复出现时结果未定义;映射区间、输入区间与输出区间不得重叠</remarks>
    template<typename InputIterator1, typename InputIterator2,
             typename OutputIterator>
    void scatter(ExecutionPolicy policy, InputIterator1 first, InputIterator1 last, InputIterator2 mapFirst, OutputIterator outputFirst)
    {
        for_each(policy, countAt(0),
                 countAt(static_cast<size_t>(std::distance(first, last))),
                 [first, mapFirst, outputFirst](size_t i)
                 {
                     using Type               = std::remove_reference_t<decltype(outputFirst[mapFirst[i]])>;
                     using NonConst           = std::remove_const_t<Type>;
                     outputFirst[mapFirst[i]] = (NonConst)first[i];
                 });
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,按映射把源区间元素散射到输出数组
    /// </summary>
    /// <param name="first">输入区间起始迭代器</param>
    /// <param name="last">输入区间结束迭代器</param>
    /// <param name="mapFirst">映射区间起始迭代器,给出每个元素的目标下标</param>
    /// <param name="outputFirst">输出数组起始迭代器</param>
    /// <remarks>同一索引在映射区间中重复出现时结果未定义;映射区间、输入区间与输出区间不得重叠</remarks>
    template<typename InputIterator1, typename InputIterator2, typename OutputIterator>
    void scatter(InputIterator1 first, InputIterator1 last, InputIterator2 mapFirst, OutputIterator outputFirst)
    {
        scatter(autoPolicy(first, last, (size_t)1e5), first, last, mapFirst, outputFirst);
    }

    /// <summary>
    /// 按映射从源数组收集元素到目标区间:对映射区间 [mapFirst, mapLast) 中的下标 i,把 inputFirst[*i] 写入 outputFirst[i]
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="mapFirst">映射区间起始迭代器,给出源数组下标</param>
    /// <param name="mapLast">映射区间结束迭代器</param>
    /// <param name="inputFirst">源数组起始迭代器</param>
    /// <param name="outputFirst">目标区间起始迭代器</param>
    /// <remarks>映射区间、输入区间与输出区间不得重叠</remarks>
    template<typename InputIterator, typename RandomAccessIterator,
             typename OutputIterator>
    void gather(ExecutionPolicy policy, InputIterator mapFirst, InputIterator mapLast, RandomAccessIterator inputFirst, OutputIterator outputFirst)
    {
        for_each(policy, countAt(0),
                 countAt(static_cast<size_t>(std::distance(mapFirst, mapLast))),
                 [mapFirst, inputFirst, outputFirst](size_t i)
                 {
                     using Type     = std::remove_reference_t<decltype(outputFirst[i])>;
                     using NonConst = std::remove_const_t<Type>;
                     outputFirst[i] = (NonConst)inputFirst[mapFirst[i]];
                 });
    }

    /// <summary>
    /// 按映射长度自动选择执行策略,按映射从源数组收集元素到目标区间
    /// </summary>
    /// <param name="mapFirst">映射区间起始迭代器,给出源数组下标</param>
    /// <param name="mapLast">映射区间结束迭代器</param>
    /// <param name="inputFirst">源数组起始迭代器</param>
    /// <param name="outputFirst">目标区间起始迭代器</param>
    /// <remarks>映射区间、输入区间与输出区间不得重叠</remarks>
    template<typename InputIterator, typename RandomAccessIterator, typename OutputIterator>
    void gather(InputIterator mapFirst, InputIterator mapLast, RandomAccessIterator inputFirst, OutputIterator outputFirst)
    {
        gather(autoPolicy(std::distance(mapFirst, mapLast), (size_t)1e5), mapFirst, mapLast, inputFirst, outputFirst);
    }

    /// <summary>
    /// 按指定执行策略把 [0, last - first) 依次写入区间 [first, last)
    /// </summary>
    /// <param name="policy">执行策略(当前实现始终串行)</param>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    template<typename Iterator>
    void sequence(ExecutionPolicy policy, Iterator first, Iterator last)
    {
        for_each(policy, countAt(0), countAt(static_cast<size_t>(std::distance(first, last))), [first](size_t i)
                 { first[i] = decltype(first[i])(i); });
    }

    /// <summary>
    /// 按区间长度自动选择执行策略,把 [0, last - first) 依次写入区间 [first, last)
    /// </summary>
    /// <param name="first">区间起始迭代器</param>
    /// <param name="last">区间结束迭代器</param>
    template<typename Iterator>
    void sequence(Iterator first, Iterator last)
    {
        sequence(autoPolicy(first, last, (size_t)1e5), first, last);
    }

}
