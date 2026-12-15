#pragma     once

#include    <functional>
#include    <vector>
#include    <algorithm>
#include    <type_traits>
#include    <utility>
#include    <memory>
#include    <cstdint>
#include    "FEMutex.hpp"

namespace   FE
{
    /// <summary>
    /// 委托参数辅助类型，用于将 (对象指针, 可调用对象) 转换为 std::function
    /// </summary>
    /// <typeparam name="Signature">函数签名,例如 void(int, float)</typeparam>
    template<class Signature>
    struct  FEDelegateArg;

    /// <summary>
    /// 委托参数实例:保存绑定的对象指针与实际可调用对象,
    /// 供 FETMultiDelegate 的 operator+= 以 {obj, 可调用对象} 形式注册
    /// </summary>
    /// <typeparam name="Ret">返回值类型</typeparam>
    /// <typeparam name="Args">回调参数类型包</typeparam>
    template<class Ret, class... Args>
    struct  FEDelegateArg<Ret(Args...)>
    {
        /// <summary>
        /// 绑定的对象指针,用于 operator-= 按对象移除;自由函数为 nullptr
        /// </summary>
        void*                               obj     =   nullptr;
        /// <summary>
        /// 实际回调,统一包装为 std::function
        /// </summary>
        std::function<Ret(Args...)>         fn;
        /// <summary>
        /// 订阅标识:供条件移除区分同一对象的多个回调,默认 0 表示不区分
        /// </summary>
        uint64_t                            token   =   0;
        /// <summary>
        /// 从任意可调用对象（函数指针、lambda、std::function 等）构造
        /// </summary>
        /// <param name="f">可调用对象</param>
        template<class F, class = std::enable_if_t<
            !std::is_same_v<std::decay_t<F>, FEDelegateArg> &&
            !std::is_member_function_pointer_v<std::decay_t<F>>>>
        FEDelegateArg(F&& f)
            : fn(std::forward<F>(f))
        {}

        /// <summary>
        /// 从 (对象指针, 任意可调用对象) 构造，支持 {obj, &Class::Method} 和 {obj, lambda/自由函数}
        /// 第二参数为成员函数指针时，通过 (obj->*method)(args...) 调用，Args 可隐式转换到方法参数类型
        /// 第二参数为非成员可调用对象时，直接包装为 std::function
        /// </summary>
        /// <param name="o">绑定的对象指针</param>
        /// <param name="f">成员函数指针或非成员可调用对象</param>
        /// <param name="tk">订阅标识,供条件移除区分同一对象的多条回调</param>
        template<class T, class F, class = std::enable_if_t<!std::is_same_v<std::decay_t<F>, FEDelegateArg>>>
        FEDelegateArg(T* o, F&& f, uint64_t tk = 0)
            : obj(static_cast<void*>(o))
            , token(tk)
        {
            if constexpr (std::is_member_function_pointer_v<std::decay_t<F>>)
            {
                fn  =   [o, f](Args... args) -> Ret { return (o->*f)(args...); };
            }
            else
            {
                fn  =   std::forward<F>(f);
            }
        }
    };

    /// <summary>
    /// 多播委托，支持注册多个回调函数并依次调用
    /// </summary>
    /// <typeparam name="Signature">函数签名，例如 void(int, float)</typeparam>
    template<class Signature>
    class   FETMultiDelegate;

    /// <summary>
    /// delegate += {this, &Class::Method};          // 成员函数指针（允许参数隐式转换）
    /// delegate += {this, [](Args...){...}};        // lambda + 对象跟踪
    /// delegate += {nullptr, free_function};        // 自由函数
    /// delegate += [this](Args...){...};            // lambda（无对象跟踪）
    /// delegate += std::function<Ret(Args...)>{...};// std::function
    /// </summary>
    /// <typeparam name="Ret">返回值类型</typeparam>
    /// <typeparam name="Args">回调参数类型包</typeparam>
    template<class Ret, class... Args>
    class   FETMultiDelegate<Ret(Args...)>
    {
    public:
        using   FuncType    =   std::function<Ret(Args...)>;
        using   ArgType     =   FEDelegateArg<Ret(Args...)>;
    private:
        /// <summary>
        /// 单条回调记录:绑定的对象指针与包装后的函数
        /// </summary>
        struct  Entry
        {
            /// <summary>
            /// 绑定的对象指针（用于 -= 移除），自由函数为 nullptr
            /// </summary>
            void*       obj;
            /// <summary>
            /// 包装后的回调函数
            /// </summary>
            FuncType    func;
            /// <summary>
            /// 订阅标识,供条件移除区分同一对象的多条回调
            /// </summary>
            uint64_t    token   =   0;
        };
    public:
        /// <summary>
        /// 构造:创建独立的递归锁
        /// </summary>
        FETMultiDelegate()
            : _mutex(std::make_shared<FEMutex>())
        {}
        /// <summary>
        /// 拷贝:持源委托的锁取快照,新委托使用独立的锁
        /// </summary>
        /// <param name="other">源委托</param>
        FETMultiDelegate(const FETMultiDelegate& other)
            : _entries(other.snapshot())
            , _mutex(std::make_shared<FEMutex>())
        {}
        /// <summary>
        /// 拷贝赋值:快照源委托的回调表后替换本委托,保留本委托的锁
        /// </summary>
        /// <param name="other">源委托</param>
        /// <returns>this 引用</returns>
        FETMultiDelegate& operator=(const FETMultiDelegate& other)
        {
            if (this != &other)
            {
                std::vector<Entry>  entries =   other.snapshot();
                FEMutex::ScopeLock  lock(*_mutex);
                _entries.swap(entries);
            }
            return  *this;
        }
    public:
        /// <summary>
        /// 注册一个回调函数
        /// </summary>
        /// <param name="func">回调函数</param>
        /// <param name="obj">绑定的对象指针，用于 -= 移除</param>
        void    add(const FuncType& func, void* obj = nullptr)
        {
            FEMutex::ScopeLock  lock(*_mutex);
            _entries.push_back({obj, func, 0});
        }
        /// <summary>
        /// 移除所有回调函数
        /// </summary>
        void    clear()
        {
            FEMutex::ScopeLock  lock(*_mutex);
            _entries.clear();
        }
        /// <summary>
        /// 获取回调函数数量
        /// </summary>
        /// <returns>已注册的回调个数</returns>
        size_t  size() const
        {
            FEMutex::ScopeLock  lock(*_mutex);
            return  _entries.size();
        }
        /// <summary>
        /// 注册回调：支持 {this, &Class::Method}、lambda、函数指针等
        /// </summary>
        /// <param name="arg">委托参数</param>
        /// <returns>this,支持链式注册</returns>
        FETMultiDelegate& operator+=(ArgType arg)
        {
            FEMutex::ScopeLock  lock(*_mutex);
            _entries.push_back({arg.obj, std::move(arg.fn), arg.token});
            return  *this;
        }
        /// <summary>
        /// 移除绑定到指定对象的所有回调
        /// </summary>
        /// <param name="obj">对象指针</param>
        /// <returns>this,支持链式调用</returns>
        FETMultiDelegate& operator-=(void* obj)
        {
            FEMutex::ScopeLock  lock(*_mutex);
            auto    itr =   std::remove_if(_entries.begin(),_entries.end(),[obj](const Entry& e) { return e.obj == obj; });
            _entries.erase(itr,_entries.end());
            return  *this;
        }
        /// <summary>
        /// 按条件移除回调:谓词返回 true 的条目会被删除
        /// </summary>
        /// <param name="pred">判定函数,入参为对象指针与订阅标识</param>
        /// <returns>实际移除的条目数</returns>
        template<class Pred>
        size_t  removeIf(Pred&& pred)
        {
            FEMutex::ScopeLock  lock(*_mutex);
            const   size_t      before  =   _entries.size();
            auto    itr =   std::remove_if(_entries.begin(),_entries.end(),
                                           [&pred](const Entry& e) { return pred(e.obj, e.token); });
            _entries.erase(itr,_entries.end());
            return  before - _entries.size();
        }
        /// <summary>
        /// 派发:持锁拷贝快照,释放锁后再调用。
        /// 回调里可能再取 gpuMutex(材质 bind),若持锁调用会与
        /// "gpuMutex -> 委托锁" 的注册路径形成锁序反转
        /// </summary>
        void    operator()(const Args&... args) const
        {
            dispatch(args...);
        }
        /// <summary>
        /// 是否有已注册的回调(数量非零即真)
        /// </summary>
        /// <returns>true 表示至少有一个回调</returns>
        operator    bool() const
        {
            return  size() != 0;
        }
        /// <summary>
        /// 派发通知:与 operator() 等价,持锁取快照后逐个调用回调
        /// </summary>
        /// <param name="args">传给回调的参数包</param>
        void    fireNotify(const Args&... args) const
        {
            dispatch(args...);
        }
    private:
        /// <summary>
        /// 持锁复制当前回调表
        /// </summary>
        /// <returns>回调表快照</returns>
        std::vector<Entry>  snapshot() const
        {
            FEMutex::ScopeLock  lock(*_mutex);
            return  _entries;
        }
        /// <summary>
        /// 持锁拷贝快照,释放锁后再逐个调用回调
        /// </summary>
        /// <param name="args">传给回调的参数包</param>
        void    dispatch(const Args&... args) const
        {
            std::vector<Entry>  entries;
            {
                FEMutex::ScopeLock  lock(*_mutex);
                entries =   _entries;
            }
            for (auto& e : entries)
            {
                if (e.func) e.func(args...);
            }
        }
    private:
        /// <summary>
        /// 已注册的回调表,按注册顺序派发
        /// </summary>
        std::vector<Entry>          _entries;
        /// <summary>
        /// 递归锁:派发中回调可再次注册/注销同一委托
        /// </summary>
        std::shared_ptr<FEMutex>    _mutex;
    };
}
