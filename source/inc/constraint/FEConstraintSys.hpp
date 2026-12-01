#pragma     once
#include    "../FEComponentSys.hpp"
#include    "../FEObjectsTemplate.hpp"
#include    "../node/FENode.hpp"
#include    "../graphic/FEScene.h"
#include    "FEConstraint.hpp"
#include    <map>

namespace   FE
{
    /// <summary>
    /// 按照优先级排序,优先级相同的按照order排序
    /// </summary>
    constexpr   auto    ConstComLessFunc = [](const Constraint& l, const Constraint& r)
    {
        if( l->priority().priority() == r->priority().priority())
            return  l->priority().order() < r->priority().order();
        else
            return  l->priority().priority() < r->priority().priority();
    };
    /// <summary>
    /// 约束排序比较器类型
    /// </summary>
    using   ConstComLess    =   decltype(ConstComLessFunc);

    DEFINE_CLASS_UUID(FEConstraintSys, "{5ED9E0B6-D627-4E1A-BAE4-4716FD31052F}");
    /// <summary>
    /// 约束系统:每帧按优先级顺序求解所有已登记的约束
    /// </summary>
    class   FEConstraintSys :public FEComponentSys
    {
    public:
        /// <summary>
        /// 约束组件集合(按优先级/顺序排序)
        /// </summary>
        using   ConstComs   =   FEObjectsTemplate<Constraint, ConstComLess>;
    public:
        IMPLEMENT_CLASS_REFLECT(FEConstraintSys)
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEConstraintSys(FEContext& ctx)
            :FEComponentSys(ctx)
            ,_objects(ConstComLessFunc)
        {
            /// 约束在动画之后求解,早于蒙皮
            priority(FEFactory::PT_Update).setOrder(FEFactory::UO_Constraint);
        }
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源约束系统</param>
        FEConstraintSys(const FEConstraintSys& other)
            :FEComponentSys(other)
            ,_objects(ConstComLessFunc)
        {
            priority(FEFactory::PT_Update).setOrder(FEFactory::UO_Constraint);
        }
        /// <summary>
        /// 根据Id查找
        /// </summary>
        /// <param name="objectId">对象的 UUID</param>
        /// <returns>查找到的组件,不存在时为空</returns>
        inline  auto    query(const FEUuid& objectId)const ->Component
        {
            return  _objects.query(objectId).get();
        }
        /// <summary>
        /// 登记一个约束组件
        /// </summary>
        /// <param name="com">待登记的组件</param>
        /// <returns>返回实际登记的数量</returns>
        virtual size_t  addObject(Component  com) override
        {
            if (com->cast<FEConstraint>())
                return  _objects.addObject(com->cast<FEConstraint>());
            else
                return  0;
        }
        /// <summary>
        /// 批量登记约束组件
        /// </summary>
        /// <param name="coms">待登记的组件列表</param>
        /// <returns>返回实际登记的数量</returns>
        virtual size_t  addObjects(const Components&  coms) override
        {
            size_t  result = 0;
            for (auto var : coms)
            {
                result += addObject(var);
            }
            return  result;
        }
        /// <summary>
        /// 摘除一个约束组件
        /// </summary>
        /// <param name="com">待摘除的组件</param>
        /// <returns>返回实际摘除的数量</returns>
        virtual size_t  removeObject(Component com) override
        {
            if (com->cast<FEConstraint>())
                return  _objects.removeObject(com->cast<FEConstraint>());
            else
                return  0;
        }
        /// <summary>
        /// 批量摘除约束组件
        /// </summary>
        /// <param name="coms">待摘除的组件列表</param>
        /// <returns>返回实际摘除的数量</returns>
        virtual size_t  removeObjects(const Components& coms) override
        {
            size_t  result  = 0;
            for (auto var : coms)
            {
                result += removeObject(var);
            }
            return  result;
        }
        /// <summary>
        /// 清空
        /// </summary>
        virtual void    clear() override
        {
            _objects.clearObjects();
        }
        /// <summary>
        /// 每帧遍历约束并求解：
        /// 取 owner 节点当前世界变换 -> solve() -> 将结果世界位置写回节点，
        /// 并加入 scene 更新列表(引擎随后统一 node->update + fireChanged，
        /// 刷新实例数据)。禁用约束跳过
        /// 同一节点挂多个约束时,按优先级链式传递:
        ///   后一个约束的 currentWorld 使用前一个约束的 solved 结果,
        ///   使 Follow(EP_Second) 写入的旋转能被 Path(EP_Last) 保留
        /// </summary>
        /// <param name="tmDelta">帧时间增量(秒)</param>
        virtual void    update(const real& tmDelta) override
        {
            _time   +=  tmDelta;
            std::map<FENode*, FETransform>  lastSolved;
            FEConstraint::SolvedNodes       solvedNodes;
            for (auto& con : _objects.objects())
            {
                if (!con->isEnable())
                    continue;
                Node    node    =   con->owner() ? con->owner()->cast<FENode>() : nullptr;
                if (node == nullptr)
                    continue;
                auto    it      =   lastSolved.find(node.get());
                FETransform current   =   (it != lastSolved.end()) ? it->second : node->globalFETransform();
                /// 求解本约束影响的所有节点(默认仅 owner,驱动约束包含多个被驱动节点)
                solvedNodes.clear();
                if (con->solveNodes(node,current,_time,solvedNodes) == 0)
                    continue;
                for (auto& var : solvedNodes)
                {
                    auto    target  =   var._node;
                    if (target == nullptr)
                        continue;
                    target->setGlobalTranslation(var._transform.position());
                    target->setGlobalRotation(quatr(var._transform.rotation()));
                    /// 缩放仅在结果与当前全局缩放不一致时写回,避免无谓的浮点误差累积
                    if (var._transform.scale() != target->globalFETransform().scale())
                    {
                        target->setGlobalScaling(real3(var._transform.scale()));
                        target->flags().addFlag(FENode::FLAG_PROP_SCALE);
                    }
                    lastSolved[target.get()]  =   var._transform;
                    /// 加入本系统的更新列表,由场景在 update 之后显式刷新
                    updateList().addObject(Object(target.get()));
                }
            }
        }
    protected:
        /// <summary>
        /// 约束组件集合(按优先级/顺序排序)
        /// </summary>
        ConstComs   _objects;
        /// <summary>
        /// 约束求解累计时间(秒)，作为 solve 的时间参数
        /// </summary>
        real        _time   =   0;
    };
}

