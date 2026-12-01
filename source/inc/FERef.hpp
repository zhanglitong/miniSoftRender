#pragma     once

namespace   FE
{
    /// <summary>
    /// 对象引用模板:基于 incRef/decRef 的侵入式引用计数指针,
    /// 构造/赋值时增加计数,析构/覆盖时减少计数
    /// </summary>
    /// <typeparam name="T">被引用对象类型,须提供 incRef/decRef</typeparam>
    template <typename T>
    class   FERef
    {
    public:
        using   TValue  =   T;
    public:
        /// <summary>
        /// 构造空引用(_ptr 为 nullptr)
        /// </summary>
        FERef()
            :_ptr(nullptr)
        {}

        /// <summary>
        /// 由裸指针构造引用,并增加一次引用计数
        /// </summary>
        /// <param name="ptr">目标对象指针,可为 nullptr</param>
        FERef(T *ptr) : _ptr(ptr)
        {
            if (_ptr)
            {
                _ptr->incRef();
            }
        }

        /// <summary>
        /// 拷贝构造:共享同一对象并增加引用计数
        /// </summary>
        /// <param name="r">被拷贝的引用</param>
        FERef(const FERef &r) : _ptr(r._ptr)
        {
            if (_ptr)
            {
                _ptr->incRef();
            }
        }

        /// <summary>
        /// 移动构造:接管 r 的对象指针并置空 r,不改变引用计数
        /// </summary>
        /// <param name="r">被移动的引用</param>
        FERef(FERef &&r) noexcept : _ptr(r._ptr)
        {
            r._ptr = nullptr;
        }
        /// <summary>
        /// 析构:减少一次引用计数,计数归零由对象自身回收
        /// </summary>
        ~FERef()
        {
            if (_ptr)
                _ptr->decRef();
        }

        /// <summary>
        /// 移动赋值:先释放当前对象,再接管 r 的对象并置空 r
        /// </summary>
        /// <param name="r">被移动的引用</param>
        /// <returns>自身引用</returns>
        FERef& operator=(FERef&& r) noexcept
        {
            if (&r != this)
            {
                if (_ptr)
                    _ptr->decRef();
                _ptr    =   r._ptr;
                r._ptr =   nullptr;
            }
            return *this;
        }

        /// <summary>
        /// 拷贝赋值:共享 r 的对象,先增值再减旧值保证生命周期正确
        /// </summary>
        /// <param name="r">被拷贝的引用</param>
        /// <returns>自身引用</returns>
        FERef& operator=(const FERef& r) noexcept
        {
            if (_ptr != r._ptr)
            {
                if (r._ptr)
                    r._ptr->incRef();
                if (_ptr)
                    _ptr->decRef();
                _ptr = r._ptr;
            }
            return *this;
        }
        /// <summary>
        /// 由裸指针赋值:释放旧对象并接管新对象
        /// </summary>
        /// <param name="ptr">新目标对象指针,可为 nullptr</param>
        /// <returns>自身引用</returns>
        FERef& operator=(T *ptr) noexcept
        {
            if (_ptr != ptr)
            {
                if (ptr)
                    ptr->incRef();
                if (_ptr)
                    _ptr->decRef();
                _ptr = ptr;
            }
            return *this;
        }

        /// <summary>
        /// 与另一引用比较是否指向同一对象
        /// </summary>
        /// <param name="r">另一引用</param>
        /// <returns>指向同一对象返回 true</returns>
        bool operator==(const FERef &r) const
        {
            return _ptr == r._ptr;
        }

        /// <summary>
        /// 与另一引用比较是否指向不同对象
        /// </summary>
        /// <param name="r">另一引用</param>
        /// <returns>指向不同对象返回 true</returns>
        bool operator!=(const FERef &r) const
        {
            return _ptr != r._ptr;
        }

        /// <summary>
        /// 与裸指针比较是否指向同一对象
        /// </summary>
        /// <param name="ptr">另一对象指针</param>
        /// <returns>指向同一对象返回 true</returns>
        bool operator==(const T* ptr) const
        {
            return _ptr == ptr;
        }

        /// <summary>
        /// 与裸指针比较是否指向不同对象
        /// </summary>
        /// <param name="ptr">另一对象指针</param>
        /// <returns>指向不同对象返回 true</returns>
        bool operator!=(const T* ptr) const
        {
            return _ptr != ptr;
        }
        /// <summary>
        /// 与裸指针比较地址大小
        /// </summary>
        /// <param name="ptr">另一对象指针</param>
        /// <returns>自身地址小于 ptr 返回 true</returns>
        bool operator < (const T* ptr) const
        {
            return _ptr < ptr;
        }
        /// <summary>
        /// 与另一引用比较地址大小
        /// </summary>
        /// <param name="r">另一引用</param>
        /// <returns>自身地址小于 r 返回 true</returns>
        bool operator < (const FERef &r) const
        {
            return _ptr < r._ptr;
        }

        /// <summary>
        /// 与裸指针比较地址大小
        /// </summary>
        /// <param name="ptr">另一对象指针</param>
        /// <returns>自身地址大于 ptr 返回 true</returns>
        bool operator > (const T* ptr) const
        {
            return _ptr > ptr;
        }
        /// <summary>
        /// 与另一引用比较地址大小
        /// </summary>
        /// <param name="r">另一引用</param>
        /// <returns>自身地址大于 r 返回 true</returns>
        bool operator > (const FERef &r) const
        {
            return _ptr > r._ptr;
        }

        /// <summary>
        /// 以指针方式访问被引用对象(可修改)
        /// </summary>
        /// <returns>对象指针,可为 nullptr</returns>
        T* operator->()
        {
            return _ptr;
        }

        /// <summary>
        /// 以指针方式访问被引用对象(只读)
        /// </summary>
        /// <returns>对象常量指针,可为 nullptr</returns>
        const T* operator->() const
        {
            return _ptr;
        }

        /// <summary>
        /// 解引用得到对象本体(可修改)
        /// </summary>
        /// <returns>对象引用</returns>
        T& operator*()
        {
            return *_ptr;
        }

        /// <summary>
        /// 解引用得到对象本体(只读)
        /// </summary>
        /// <returns>对象常量引用</returns>
        const T& operator*() const
        {
            return *_ptr;
        }

        /// <summary>
        /// 隐式转换为裸指针
        /// </summary>
        /// <returns>对象指针,可为 nullptr</returns>
        operator T* ()
        {
            return _ptr;
        }

        /// <summary>
        /// 获取被引用对象指针
        /// </summary>
        /// <returns>对象指针,可为 nullptr</returns>
        inline  T* get()
        {
            return _ptr;
        }

        /// <summary>
        /// 获取被引用对象常量指针
        /// </summary>
        /// <returns>对象常量指针,可为 nullptr</returns>
        const   T*  get() const
        {
            return _ptr;
        }
        /// <summary>
        /// 判断引用是否有效
        /// </summary>
        /// <returns>指向非空对象返回 true</returns>
        bool        isValid() const
        {
            return _ptr != nullptr;
        }
        /// <summary>
        /// 布尔转换,等价于 isValid()
        /// </summary>
        /// <returns>指向非空对象返回 true</returns>
        explicit operator bool() const
        {
            return _ptr != nullptr;
        }
    protected:
        /// <summary>
        /// 被引用的对象指针,nullptr 表示空引用
        /// </summary>
        T*  _ptr;
    };
}
