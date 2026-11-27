#pragma     once

#include    "FEFactoryTemplate.hpp"
#include    "FEComponentSys.hpp"

namespace   FE
{
    /// <summary>
    /// lambda 表达式作为类型别名，确保RFactoryLess是类型名
    /// </summary>
    constexpr auto    ComSysLessLambda = [](const ComponentSys& l, const ComponentSys& r)
    {
        return  l->classId() < r->classId();
    };
    /// <summary>
    /// 先定义类型别名，确保RFactoryLess是类型名
    /// </summary>
    using   ComSysLessFunc    =   decltype(ComSysLessLambda);

    /// <summary>
    /// 组件系统管理器:维护 ComponentSys 对象表,按类型 Id 有序存储,支持二分查找
    /// </summary>
    class   FE_API  FEComponentSysMgr :public FEFactoryTemplate<ComponentSys, ComSysLessFunc>
    {
    public:
        /// <summary>
        /// 构造:绑定引擎上下文,并共用组件系统工厂的比较器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEComponentSysMgr(FEContext& ctx)
            :FEFactoryTemplate(ctx,ComSysLessLambda)
        {}
        /// <summary>
        /// 拷贝构造:复制工厂内部已创建的对象表
        /// </summary>
        /// <param name="other">源组件系统管理器</param>
        FEComponentSysMgr(const FEComponentSysMgr& other)
            :FEFactoryTemplate(other)
        {}
        /// <summary>
        /// 按组件系统类型的唯一 Id 查询已创建的组件系统
        /// </summary>
        /// <param name="classId">组件系统类型的唯一 Id</param>
        /// <returns>命中的组件系统;未找到时返回空对象</returns>
        inline  auto    query(const FEUuid& classId) const
        {
            auto        itr =   std::lower_bound(_objects.begin(), _objects.end(), classId,[](const ComponentSys& l,const FEUuid& classId)
            {
                return  l->classId() < classId;
            });
            if (itr != _objects.end() && (*itr)->classId() == classId)
                return  (*itr);
            else
                return  ComponentSys();
        }
    };
}

