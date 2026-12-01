#pragma     once
#include    "FEObject.h"
#include    "FEPriority.hpp"
#include    "FETransform.hpp"
#include    "FEObjectsTemplate.hpp"

namespace   FE
{
    /// <summary>
    /// 按照优先级排序,优先级相同的按照order排序
    /// </summary>
    constexpr   auto    ObjectLessFunc = [](const Object& l, const Object& r)
    {
        return  l.get() < r.get();
    };
    /// <summary>
    /// 推导出来类型
    /// </summary>
    using   ObjectLess  =   decltype(ObjectLessFunc);

    /// <summary>
    /// 以 ObjectLessFunc 为比较器的对象列表容器
    /// </summary>
    using   ObjectList  =   FEObjectsTemplate<Object,ObjectLess>;
    /// <summary>
    /// 组件基类:可挂载到节点上的功能单元,带优先级与启停标志,
    /// 由组件系统每帧调用 update 驱动
    /// </summary>
    class   FE_API  FEComponent :public FEObject
    {
    public:
        using   Component       =   SharedPtr<FEComponent>;
        using   Components      =   std::vector<Component>;
    public:
        /// <summary>
        /// 构造组件
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEComponent(FEContext& ctx)
            :FEObject(ctx)
        {
        }
        /// <summary>
        /// 拷贝构造,复制所有者与优先级
        /// </summary>
        /// <param name="other">源组件</param>
        FEComponent(const FEComponent& other)
            :FEObject(other)
        {
            _owner      =   other._owner;
            _priority   =   other._priority;
        }
        /// <summary>
        /// 获取优先级
        /// </summary>
        /// <returns>优先级常量引用</returns>
        const  auto&    priority() const
        {
            return  _priority;
        }
        /// <summary>
        /// 获取优先级(可修改)
        /// </summary>
        /// <returns>优先级引用</returns>
        inline  auto&   priority()
        {
            return  _priority;
        }
        /// <summary>
        /// 关联所有者
        /// </summary>
        /// <param name="owner">组件的宿主对象</param>
        virtual void    attach(Object owner)
        {
            _owner  =   owner;
        }
        /// <summary>
        /// 取消关联,清空所有者
        /// </summary>
        virtual void    detach()
        {
            _owner  =   nullptr;
        }
        /// <summary>
        /// 获取所有者
        /// </summary>
        /// <returns>宿主对象,未关联时为空</returns>
        inline  Object  owner() const
        {
            return  _owner;
        }
        /// <summary>
        /// 是否可用，首先检测是否可用，在调用更新函数@ref update();
        /// </summary>
        /// <returns>true 表示已启用</returns>
        inline  bool    isEnable() const
        {
            return  flags().hasFlag(FLAG_ENABLE);
        }
        /// <summary>
        /// 设置是否可用
        /// </summary>
        /// <param name="bFlag">true 启用,false 停用</param>
        inline  void    setEnable(bool bFlag)
        {
            if (bFlag)
                flags().addFlag(FLAG_ENABLE);
            else
                flags().removeFlag(FLAG_ENABLE);
        }
        /// <summary>
        /// 组件每一帧更新
        /// 返回值表示，是否已经修改了 _owner
        /// 如果修改了 返回true,没有修改返回false
        /// </summary>
        /// <param name="deltaTm">距上一帧的时间(秒)</param>
        /// <returns>是否修改了 _owner</returns>
        virtual bool    update(const real& deltaTm)
        {
            UNUSED(deltaTm);
            return  false;
        }
        /// <summary>
        /// 获取权重值
        /// </summary>
        /// <returns>权重值,基类默认为 0</returns>
        virtual float   weight() const
        {
            return  0.0f;
        }
    protected:
        /// <summary>
        /// 组件的拥有者
        /// </summary>
        Object      _owner;
        /// <summary>
        /// 优先级
        /// </summary>
        FEPriority  _priority;
    public:
        /// <summary>
        /// 比较两个组件的次序:先比优先级,再比 order
        /// </summary>
        /// <param name="a">左操作数</param>
        /// <param name="b">右操作数</param>
        /// <returns>true 表示 a 应排在 b 之前</returns>
        static  inline  bool    compare(const Component& a, const Component& b)
        {
            const auto& pa = a->priority();
            const auto& pb = b->priority();
            if (pa.priority() != pb.priority())
                return pa.priority() < pb.priority();
            if (pa.order() != pb.order())
                return pa.order() < pb.order();
            return a.get() < a.get();
        }
    };

    using   Component       =   SharedPtr<FEComponent>;
    using   Components      =   std::vector<Component>;

    /// <summary>
    /// 组件集合比较器,委托 FEComponent::compare 比较
    /// </summary>
    struct  ComponentCmp
    {
        /// <summary>
        /// 比较两个组件的次序
        /// </summary>
        /// <param name="a">左操作数</param>
        /// <param name="b">右操作数</param>
        /// <returns>true 表示 a 应排在 b 之前</returns>
        bool    operator()(const Component& a, const Component& b) const
        {
            return  FEComponent::compare(a,b);
        }
    };
    /// <summary>
    /// 按 ComponentCmp 排序的组件集合
    /// </summary>
    using   ComponentSet    =   std::set<Component,ComponentCmp>;
}
