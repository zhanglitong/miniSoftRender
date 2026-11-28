#pragma     once

#include    <atomic>
#include    <assert.h>
#include    "FEFlags.hpp"
namespace   FE
{
    /// <summary>
    /// 可引用对象基类:提供原子引用计数与标志位存储,配合 FERef/SharedPtr 使用
    /// </summary>
    /// <typeparam name="TFlags">子类自定义的标志位类型</typeparam>
    template<class TFlags>
    class   FEReference
    {
    protected:
        using   AtomicInt   =   std::atomic_int;
        using   AtomicPtr   =   std::atomic<FEReference*>;
        using   FactoryId   =   uint16_t;
    protected:
        /// <summary>
        /// 引用计数:只允许通过 incRef/decRef 操作。protected 防止外部直接
        /// 改写破坏 SharedPtr 生命周期约定(跨线程对象上多减一次即 use-after-free)
        /// </summary>
        mutable AtomicInt   _refCnt =   0;
    public:
        /// <summary>
        /// 补齐内存使用,可以被子类重写解释并使用
        /// </summary>
        TFlags              _flags  =   0;
    public:
        /// <summary>
        /// 构造:引用计数从 0 开始
        /// </summary>
        FEReference()
        {}
        /// <summary>
        /// 获取引用计数
        /// </summary>
        /// <returns>当前引用计数</returns>
        inline  int     refCnt() const
        {
            return  _refCnt;
        }
        /// <summary>
        /// 增加引用计数
        /// </summary>
        inline  void    incRef() const
        {
            _refCnt.fetch_add(1, std::memory_order_relaxed);
        }
        /// <summary>
        /// 减少引用计数,计数归零时删除自身
        /// </summary>
        inline  void    decRef() const
        {
            if (_refCnt.fetch_sub(1, std::memory_order_acq_rel) == 1)
            {
                delete this;
            }
        }
    protected:
        /// <summary>
        /// protected 析构:只允许经 decRef 计数归零后销毁,禁止栈上直接析构
        /// </summary>
        virtual ~FEReference()  =   default;
    };
}
