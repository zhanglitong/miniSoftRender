#pragma     once

#include    "FEObject.h"
#include    "FEDelegate.hpp"

namespace   FE
{

    /// <summary>
    /// 标记状态发生变化通知
    /// </summary>
    using   NChanges    =   FETMultiDelegate<void(Object sender)>;

    DEFINE_CLASS_UUID(FENotify,"{AD26120E-AF65-4426-BC73-9047217D55EE}");

    /// <summary>
    /// 通知对象: 持有状态变更委托列表, 外部可注册监听并通过 fireNotify 统一触发
    /// </summary>
    class   FE_API  FENotify :public FEObject
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FENotify)
    public:
        /// <summary>
        /// 构造通知对象
        /// </summary>
        /// <param name="ctx">所属应用上下文</param>
        FENotify(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造, 复制变更通知委托列表
        /// </summary>
        /// <param name="other">被拷贝的通知对象</param>
        FENotify(const FENotify& other)
            :FEObject(other)
        {
            _NChanges   =   other._NChanges;
        }
        /// <summary>
        /// 获取变更通知委托(可注册监听)
        /// </summary>
        /// <returns>委托列表引用</returns>
        inline  NChanges&   notify()
        {
            return  _NChanges;
        }
        /// <summary>
        /// 获取变更通知委托(只读)
        /// </summary>
        /// <returns>委托列表常量引用</returns>
        const   NChanges&   notify() const
        {
            return  _NChanges;
        }
        /// <summary>
        /// 触发一次变更通知, 以自身作为 sender 广播给所有监听者
        /// </summary>
        void    fireNotify()
        {
            onChanged(this);
        }
    protected:
        /// <summary>
        /// 内部触发入口, 由 fireNotify 调用
        /// </summary>
        /// <param name="sender">触发通知的对象</param>
        void    onChanged(Object sender) const
        {
            _NChanges(sender);
        }
    public:
        /// <summary>
        /// 变更通知委托列表
        /// </summary>
        NChanges    _NChanges;
    };

    /// <summary>
    /// 通知对象智能指针别名
    /// </summary>
    using   Notify      =   SharedPtr<FENotify>;

}

