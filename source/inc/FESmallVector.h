#pragma     once

namespace   FE
{
    /// <summary>
    /// 栈内对齐缓冲区:以字节数组形式提供 N 个 T 对象所需的原始存储,避免小容器堆分配
    /// </summary>
    /// <typeparam name="T">元素类型</typeparam>
    /// <typeparam name="N">元素个数</typeparam>
    template <typename T, size_t N>
    class   AlignedBuffer
    {
    public:
        /// <summary>
        /// 获取原始存储的首地址
        /// </summary>
        /// <returns>按 T 对齐的存储指针</returns>
        T*    data()
        {
            return reinterpret_cast<T*>(_data);
        }

    private:
        /// <summary>
        /// 按 T 对齐的原始存储,可容纳 N 个元素
        /// </summary>
        alignas(T) char _data[sizeof(T) * N];
    };
    /// <summary>
    /// 零元素特化:不占用存储,data() 恒为空
    /// </summary>
    /// <typeparam name="T">元素类型</typeparam>
    template <typename T>
    class   AlignedBuffer<T, 0>
    {
    public:
        /// <summary>
        /// 获取存储首地址(零容量时恒为 nullptr)
        /// </summary>
        /// <returns>总是 nullptr</returns>
        T*  data()
        {
            return nullptr;
        }
    };
    /// <summary>
    /// 向量只读视图:包装外部连续内存的指针与大小,不拥有存储
    /// </summary>
    /// <typeparam name="T">元素类型</typeparam>
    template <typename T>
    class   TVectorView
    {
    public:
        /// <summary>
        /// 按下标访问元素
        /// </summary>
        /// <param name="i">元素下标</param>
        /// <returns>元素引用</returns>
        inline  T&  operator[](size_t i)
        {
            return _ptr[i];
        }

        /// <summary>
        /// 按下标只读访问元素
        /// </summary>
        /// <param name="i">元素下标</param>
        /// <returns>元素常量引用</returns>
        const   T&  operator[](size_t i) const
        {
            return _ptr[i];
        }

        /// <summary>
        /// 判断是否为空
        /// </summary>
        /// <returns>元素个数为 0 返回 true</returns>
        inline  bool    empty() const
        {
            return _size == 0;
        }

        /// <summary>
        /// 获取元素个数
        /// </summary>
        /// <returns>元素个数</returns>
        inline  size_t  size() const
        {
            return _size;
        }

        /// <summary>
        /// 获取元素存储首地址
        /// </summary>
        /// <returns>元素指针</returns>
        inline  T*      data()
        {
            return _ptr;
        }

        /// <summary>
        /// 获取元素存储首地址(只读)
        /// </summary>
        /// <returns>元素常量指针</returns>
        const   T*      data() const
        {
            return _ptr;
        }

        /// <summary>
        /// 获取首元素迭代器
        /// </summary>
        /// <returns>指向首元素的指针</returns>
        inline  T*      begin()
        {
            return _ptr;
        }

        /// <summary>
        /// 获取尾后迭代器
        /// </summary>
        /// <returns>指向末元素之后的指针</returns>
        inline  T*      end()
        {
            return _ptr + _size;
        }

        /// <summary>
        /// 获取首元素只读迭代器
        /// </summary>
        /// <returns>指向首元素的常量指针</returns>
        const   T*      begin() const
        {
            return _ptr;
        }

        /// <summary>
        /// 获取尾后只读迭代器
        /// </summary>
        /// <returns>指向末元素之后的常量指针</returns>
        const   T*      end() const
        {
            return _ptr + _size;
        }

        /// <summary>
        /// 访问首元素
        /// </summary>
        /// <returns>首元素引用</returns>
        inline  T&      front()
        {
            return _ptr[0];
        }

        /// <summary>
        /// 只读访问首元素
        /// </summary>
        /// <returns>首元素常量引用</returns>
        const   T&      front() const
        {
            return _ptr[0];
        }

        /// <summary>
        /// 访问末元素
        /// </summary>
        /// <returns>末元素引用</returns>
        inline  T&      back()
        {
            return _ptr[_size - 1];
        }

        /// <summary>
        /// 只读访问末元素
        /// </summary>
        /// <returns>末元素常量引用</returns>
        const   T&      back() const
        {
            return _ptr[_size - 1];
        }

        /// <summary>
        /// 转换为 std::vector 拷贝(左值时复制元素)
        /// </summary>
        /// <returns>包含全部元素副本的 vector</returns>
        explicit operator std::vector<T>() const &
        {
            return std::vector<T>(_ptr, _ptr + _size);
        }

        // If we are converting as an r-value, we can pilfer our elements.
        /// <summary>
        /// 转换为 std::vector(右值时移动元素,可窃取存储)
        /// </summary>
        /// <returns>接管元素所有权的 vector</returns>
        explicit operator std::vector<T>() &&
        {
            return std::vector<T>(std::make_move_iterator(_ptr), std::make_move_iterator(_ptr + _size));
        }

        // Avoid sliced copies. Base class should only be read as a reference.
        /// <summary>
        /// 禁止拷贝构造,避免通过基类发生切片拷贝
        /// </summary>
        TVectorView(const TVectorView &)    =    delete;
        /// <summary>
        /// 禁止拷贝赋值,避免通过基类发生切片拷贝
        /// </summary>
        void operator=(const TVectorView &) =    delete;
    protected:
        /// <summary>
        /// 仅供派生类构造,视图初始为空
        /// </summary>
        TVectorView()           =    default;
        /// <summary>
        /// 元素存储指针,指向外部内存
        /// </summary>
        T*          _ptr        =    nullptr;
        /// <summary>
        /// 元素个数
        /// </summary>
        size_t      _size       =    0;

    };

    /// <summary>
    /// 小向量容器:元素数不超过 N 时使用栈内缓冲区,超出后再分配堆内存
    /// </summary>
    /// <typeparam name="T">元素类型</typeparam>
    /// <typeparam name="N">栈内预留的元素个数</typeparam>
    template <typename T, size_t N = 8>
    class   TSmallVector :public TVectorView<T>
    {
    public:
        /// <summary>
        /// 构造空向量,存储指向栈内缓冲区
        /// </summary>
        TSmallVector()
        {
            _ptr  =   _memory.data();
            _capacity   =   N;
        }

        /// <summary>
        /// 由区间构造:先预分配,再逐个拷贝构造元素
        /// </summary>
        /// <typeparam name="U">源元素类型</typeparam>
        /// <param name="arg_list_begin">区间起始指针</param>
        /// <param name="arg_list_end">区间结束指针</param>
        template <typename U>
        TSmallVector(const U *arg_list_begin, const U *arg_list_end)
            : TSmallVector()
        {
            auto    count   =   size_t(arg_list_end - arg_list_begin);
            reserve(count);
            for (size_t i = 0; i < count; i++, arg_list_begin++)
                new (&_ptr[i]) T(*arg_list_begin);
            _size   =   count;
        }

        /// <summary>
        /// 由初始化列表构造
        /// </summary>
        /// <param name="init">初始元素列表</param>
        TSmallVector(std::initializer_list<T> init)
            : TSmallVector(init.begin(), init.end())
        {}

        /// <summary>
        /// 由 C 数组构造,数组长度 M 由模板自动推导
        /// </summary>
        /// <typeparam name="U">数组元素类型</typeparam>
        /// <param name="init">源数组</param>
        template <typename U, size_t M>
        explicit TSmallVector(const U (&init)[M])  : TSmallVector(init, init + M)
        {
        }

        /// <summary>
        /// 移动构造:先构造空向量,再接管 other 的存储
        /// </summary>
        /// <param name="other">被移动的向量</param>
        TSmallVector(TSmallVector &&other)
            : TSmallVector()
        {
            *this   =   std::move(other);
        }

        /// <summary>
        /// 移动赋值:释放自身存储后接管 other 的存储或其他元素
        /// </summary>
        /// <param name="other">被移动的向量</param>
        /// <returns>自身引用</returns>
        TSmallVector &operator=(TSmallVector &&other)
        {
            clear();
            if (other._ptr != other._memory.data())
            {
                // Pilfer allocated pointer.
                if (_ptr != _memory.data())
                    free(_ptr);
                _ptr          =   other._ptr;
                _size   =   other._size;
                _capacity           =   other._capacity;
                other._ptr          =   nullptr;
                other._size         =   0;
                other._capacity     =   0;
            }
            else
            {
                // Need to move the stack contents individually.
                reserve(other._size);
                for (size_t i = 0; i < other._size; i++)
                {
                    new (&_ptr[i]) T(std::move(other._ptr[i]));
                    other._ptr[i].~T();
                }
                _size   =   other._size;
                other._size   =   0;
            }
            return *this;
        }

        /// <summary>
        /// 拷贝构造:先构造空向量,再逐元素拷贝
        /// </summary>
        /// <param name="other">被拷贝的向量</param>
        TSmallVector(const TSmallVector &other)  : TSmallVector()
        {
            *this   =   other;
        }

        /// <summary>
        /// 拷贝赋值:清空自身后逐元素拷贝 other
        /// </summary>
        /// <param name="other">被拷贝的向量</param>
        /// <returns>自身引用</returns>
        TSmallVector &operator=(const TSmallVector &other)
        {
            if (this == &other)
                return *this;

            clear();
            reserve(other._size);
            for (size_t i = 0; i < other._size; i++)
                new (&_ptr[i]) T(other._ptr[i]);
            _size = other._size;
            return *this;
        }

        /// <summary>
        /// 由初始化列表赋值
        /// </summary>
        /// <param name="init">初始元素列表</param>
        /// <returns>自身引用</returns>
        TSmallVector &operator=(std::initializer_list<T> init)
        {
            *this   =   TSmallVector(init.begin(), init.end());
            return  *this;
        }

        /// <summary>
        /// 构造指定数量的元素(值初始化)
        /// </summary>
        /// <param name="count">元素个数</param>
        explicit TSmallVector(size_t count)  : TSmallVector()
        {
            resize(count);
        }

        /// <summary>
        /// 析构:销毁全部元素,必要时释放堆内存
        /// </summary>
        ~TSmallVector()
        {
            clear();
            if (_ptr != _memory.data())
                free(_ptr);
        }
        /// <summary>
        /// 销毁全部元素,不释放已分配的存储
        /// </summary>
        void    clear()
        {
            for (size_t i = 0; i < _size; i++)
                _ptr[i].~T();
            _size   =   0;
        }

        /// <summary>
        /// 尾部追加元素副本
        /// </summary>
        /// <param name="t">待追加的元素</param>
        void    push_back(const T &t)
        {
            reserve(_size + 1);
            new (&_ptr[_size]) T(t);
            _size++;
        }

        /// <summary>
        /// 尾部追加元素(移动)
        /// </summary>
        /// <param name="t">待追加的元素</param>
        void    push_back(T &&t)
        {
            reserve(_size + 1);
            new (&_ptr[_size]) T(std::move(t));
            _size++;
        }

        /// <summary>
        /// 弹出末元素
        /// </summary>
        void    pop_back()
        {
            // Work around false positive warning on GCC 8.3.
            // Calling pop_back on empty vector is undefined.
            if (!empty())
                resize(_size - 1);
        }

        /// <summary>
        /// 尾部就地构造元素
        /// </summary>
        /// <typeparam name="Ts">构造参数类型包</typeparam>
        /// <param name="ts">转发给元素构造函数的参数</param>
        template <typename... Ts>
        void    emplace_back(Ts &&... ts)
        {
            reserve(_size + 1);
            new (&_ptr[_size]) T(std::forward<Ts>(ts)...);
            _size++;
        }

        /// <summary>
        /// 确保至少可容纳 count 个元素,容量不足时按 2 的幂扩容
        /// </summary>
        /// <param name="count">需要的元素容量</param>
        void    reserve(size_t count)
        {
            if ((count > (std::numeric_limits<size_t>::max)() / sizeof(T)) ||
                (count > (std::numeric_limits<size_t>::max)() / 2))
            {
                // Only way this should ever happen is with garbage input, terminate.
                std::terminate();
            }

            if (count > _capacity)
            {
                size_t target_capacity = _capacity;
                if (target_capacity == 0)
                    target_capacity = 1;

                // Weird parens works around macro issues on Windows if NOMINMAX is not used.
                target_capacity = (std::max)(target_capacity, N);

                // Need to ensure there is a POT value of target capacity which is larger than count,
                // otherwise this will overflow.
                while (target_capacity < count)
                    target_capacity <<= 1u;

                T*  new_buffer = target_capacity > N ? static_cast<T *>(malloc(target_capacity * sizeof(T))) : _memory.data();

                // If we actually fail this malloc, we are hosed anyways, there is no reason to attempt recovery.
                if (!new_buffer)
                    std::terminate();

                // In case for some reason two allocations both come from same stack.
                if (new_buffer != _ptr)
                {
                    // We don't deal with types which can throw in move constructor.
                    for (size_t i = 0; i < _size; i++)
                    {
                        new (&new_buffer[i]) T(std::move(_ptr[i]));
                        _ptr[i].~T();
                    }
                }

                if (_ptr != _memory.data())
                    free(_ptr);
                _ptr  =   new_buffer;
                _capacity   =   target_capacity;
            }
        }

        /// <summary>
        /// 在 itr 位置插入区间内的元素副本,必要时搬移既有元素
        /// </summary>
        /// <param name="itr">插入位置</param>
        /// <param name="insert_begin">待插入区间起始指针</param>
        /// <param name="insert_end">待插入区间结束指针</param>
        void    insert(T *itr, const T *insert_begin, const T *insert_end)
        {
            auto count = size_t(insert_end - insert_begin);
            if (itr == end())
            {
                reserve(_size + count);
                for (size_t i = 0; i < count; i++, insert_begin++)
                    new (&_ptr[_size + i]) T(*insert_begin);
                _size += count;
            }
            else
            {
                if (_size + count > _capacity)
                {
                    auto target_capacity = _size + count;
                    if (target_capacity == 0)
                        target_capacity = 1;
                    if (target_capacity < N)
                        target_capacity = N;

                    while (target_capacity < count)
                        target_capacity <<= 1u;

                    // Need to allocate new buffer. Move everything to a new buffer.
                    T *new_buffer =
                        target_capacity > N ? static_cast<T *>(malloc(target_capacity * sizeof(T))) : _memory.data();

                    // If we actually fail this malloc, we are hosed anyways, there is no reason to attempt recovery.
                    if (!new_buffer)
                        std::terminate();

                    // First, move elements from source buffer to new buffer.
                    // We don't deal with types which can throw in move constructor.
                    auto *target_itr = new_buffer;
                    auto *original_source_itr = begin();

                    if (new_buffer != _ptr)
                    {
                        while (original_source_itr != itr)
                        {
                            new (target_itr) T(std::move(*original_source_itr));
                            original_source_itr->~T();
                            ++original_source_itr;
                            ++target_itr;
                        }
                    }

                    // Copy-construct new elements.
                    for (auto *source_itr = insert_begin; source_itr != insert_end; ++source_itr, ++target_itr)
                        new (target_itr) T(*source_itr);

                    // Move over the other half.
                    if (new_buffer != _ptr || insert_begin != insert_end)
                    {
                        while (original_source_itr != end())
                        {
                            new (target_itr) T(std::move(*original_source_itr));
                            original_source_itr->~T();
                            ++original_source_itr;
                            ++target_itr;
                        }
                    }

                    if (_ptr != _memory.data())
                        free(_ptr);
                    _ptr = new_buffer;
                    _capacity = target_capacity;
                }
                else
                {
                    // Move in place, need to be a bit careful about which elements are constructed and which are not.
                    // Move the end and construct the new elements.
                    auto *target_itr = end() + count;
                    auto *source_itr = end();
                    while (target_itr != end() && source_itr != itr)
                    {
                        --target_itr;
                        --source_itr;
                        new (target_itr) T(std::move(*source_itr));
                    }

                    // For already constructed elements we can move-assign.
                    std::move_backward(itr, source_itr, target_itr);

                    // For the inserts which go to already constructed elements, we can do a plain copy.
                    while (itr != end() && insert_begin != insert_end)
                        *itr++ = *insert_begin++;

                    // For inserts into newly allocated memory, we must copy-construct instead.
                    while (insert_begin != insert_end)
                    {
                        new (itr) T(*insert_begin);
                        ++itr;
                        ++insert_begin;
                    }
                }

                _size += count;
            }
        }

        /// <summary>
        /// 在 itr 位置插入单个元素的副本
        /// </summary>
        /// <param name="itr">插入位置</param>
        /// <param name="value">待插入的元素</param>
        void    insert(T *itr, const T &value)
        {
            insert(itr, &value, &value + 1);
        }

        /// <summary>
        /// 删除 itr 位置元素,后续元素前移
        /// </summary>
        /// <param name="itr">待删除元素位置</param>
        /// <returns>删除后该位置的迭代器</returns>
        T*      erase(T *itr)
        {
            std::move(itr + 1, end(), itr);
            _ptr[--_size].~T();
            return itr;
        }

        /// <summary>
        /// 删除区间 [start_erase, end_erase) 内的元素
        /// </summary>
        /// <param name="start_erase">删除区间起始位置</param>
        /// <param name="end_erase">删除区间结束位置</param>
        void    erase(T *start_erase, T *end_erase)
        {
            if (end_erase == end())
            {
                resize(size_t(start_erase - begin()));
            }
            else
            {
                auto new_size = _size - (end_erase - start_erase);
                std::move(end_erase, end(), start_erase);
                resize(new_size);
            }
        }

        /// <summary>
        /// 调整元素个数:收缩时析构多余元素,扩张时值初始化新增元素
        /// </summary>
        /// <param name="new_size">新的元素个数</param>
        void    resize(size_t new_size)
        {
            if (new_size < _size)
            {
                for (size_t i = new_size; i < _size; i++)
                    _ptr[i].~T();
            }
            else if (new_size > _size)
            {
                reserve(new_size);
                for (size_t i = _size; i < new_size; i++)
                    new (&_ptr[i]) T();
            }
            _size = new_size;
        }
    protected:
        /// <summary>
        /// 当前已分配的元素容量
        /// </summary>
        size_t              _capacity   =    0;
        /// <summary>
        /// 栈内预留缓冲区,_ptr 指向此处时无需释放
        /// </summary>
        AlignedBuffer<T, N> _memory;
    };
}
