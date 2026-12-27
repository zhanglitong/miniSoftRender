#pragma     once
#include    "FEComponent.hpp"
#include    "FEFactory.hpp"
#include    "FEObjectsTemplate.hpp"
#include    "node/FENode.hpp"
namespace   FE
{

    /// <summary>
    /// 是组件系统的基类
    /// 典型应用:
    ///     1.动画系统，动画系统继承FEComponentSys
    ///     2.物理系统，动画系统继承FEComponentSys
    /// </summary>
    class   FE_API  FEComponentSys :public FEFactory
    {
    public:
        /// <summary>
        /// 构造组件系统:设置更新阶段的默认优先级与顺序
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEComponentSys(FEContext& ctx)
            :FEFactory(ctx)
            ,_updateList(ObjectLessFunc)
        {
            priority(FEFactory::PT_Update).setPriority(EPriority::EP_Last);
            /// 未声明依赖的系统统一排在骨骼动画管线之前,避免与蒙皮争用同一顺序
            priority(FEFactory::PT_Update).setOrder(FEFactory::UO_Default);
        }
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源组件系统</param>
        FEComponentSys(const FEComponentSys& other)
            :FEFactory(other)
            ,_updateList(ObjectLessFunc)
        {
        }

    public:
        /// <summary>
        /// 更新列表:组件系统在 update 中把受影响的节点加入该列表,
        /// 由场景在系统更新完成后显式调用 updateObjectList 统一刷新
        /// </summary>
        /// <returns>更新列表引用</returns>
        inline  auto&   updateList()
        {
            return  _updateList;
        }
        /// <summary>
        /// 获取更新列表(只读)
        /// </summary>
        /// <returns>更新列表常量引用</returns>
        const   auto&   updateList() const
        {
            return  _updateList;
        }
        /// <summary>
        /// O(1) 追加待刷新节点:由 updateObjectList 统一排序去重后刷新。
        /// 高频帧内登记路径使用本接口,避免有序 vector 的中间插入搬运开销
        /// </summary>
        inline  void    addUpdateNode(const Object& node)
        {
            _updateList.append(node);
        }
        /// <summary>
        /// 把一个组件加入系统管理
        /// </summary>
        /// <param name="com">待加入的组件</param>
        /// <returns>实际加入的数量,基类返回 0</returns>
        virtual size_t  addObject(Component  com)
        {
            UNUSED(com);
            return  0;
        }
        /// <summary>
        /// 批量把组件加入系统管理
        /// </summary>
        /// <param name="coms">待加入的组件列表</param>
        /// <returns>实际加入的数量,基类返回 0</returns>
        virtual size_t  addObjects(const Components&  coms)
        {
            UNUSED(coms);
            return  0;
        }
        /// <summary>
        /// 把一个组件从系统中移除
        /// </summary>
        /// <param name="com">待移除的组件</param>
        /// <returns>实际移除的数量,基类返回 0</returns>
        virtual size_t  removeObject(Component com)
        {
            UNUSED(com);
            return  0;
        }
        /// <summary>
        /// 批量把组件从系统中移除
        /// </summary>
        /// <param name="coms">待移除的组件列表</param>
        /// <returns>实际移除的数量,基类返回 0</returns>
        virtual size_t  removeObjects(const Components& coms)
        {
            UNUSED(coms);
            return  0;
        }
        /// <summary>
        /// 组件每一帧更新
        /// </summary>
        /// <param name="deltaTm">距上一帧的时间(秒)</param>
        virtual void    update(const real& deltaTm)
        {
            UNUSED(deltaTm);
        }
        /// <summary>
        /// 显式刷新更新列表中的节点:依次执行 update + fireChanged,然后清空列表
        /// 由场景在组件系统更新完成后调用,顺序在 update 之后
        /// </summary>
        virtual void    updateObjectList()
        {
            /// 刷新过程中回调可能再往本列表登记节点(编辑器/工具),直接遍历活列表会因
            /// 插入/排序导致迭代器失效。这里先取快照并在刷新前清空列表,
            /// 过程中新登记的节点留到下一帧
            Objects objects =   _updateList.objects();
            _updateList.clearObjects();
            /// 追加路径不保证有序与去重,这里按指针排序去重
            std::sort(objects.begin(),objects.end(),ObjectLessFunc);
            objects.erase(std::unique(objects.begin(),objects.end()),objects.end());
            for (auto var : objects)
            {
                auto    node    =   var->cast<FENode>();
                /// 干净节点不再空转;ModifyValue 由场景在帧末统一清除(唯一所有者),
                /// 本类只做守卫判断,避免提前清除导致其他系统看到不一致的标志
                if (node == nullptr || !node->flags().hasFlags(FENode::ModifyValue))
                    continue;
                node->update();
                /// 携带本系统作为发起者,供事件订阅者区分变更来源
                node->fireChanged(this);
            }
        }
        /// <summary>
        /// 清空组件系统的缓存与状态(子类覆写)
        /// </summary>
        virtual void    clear()
        {}
    protected:
        /// <summary>
        /// 组件系统中计算出来需要更新的对象
        /// </summary>
        ObjectList          _updateList;
    public:
        /// <summary>
        /// 递归统计节点及其子节点中指定类型的组件数量
        /// </summary>
        /// <typeparam name="TObject">要统计的组件类型</typeparam>
        /// <param name="node">起始节点</param>
        /// <returns>匹配的组件数量</returns>
        template<typename TObject>
        static  uint    countObject(const Node&  node)
        {
            uint    result  =   0;
            auto&   coms    =   node->components();
            for (auto& com : coms)
            {
                if (com->cast<TObject>() != nullptr)
                    ++result;
            }
            auto&   childs  =   node->children();
            for (auto object : childs)
            {
                Node    child   =   object->as<FENode>();
                if (node == nullptr)
                    continue;
                else
                    result  +=  countObject<TObject>(child);
            }
            return  result;
        }

        /// <summary>
        /// 统计一组节点及其子节点中指定类型的组件数量
        /// </summary>
        /// <typeparam name="TObject">要统计的组件类型</typeparam>
        /// <param name="nodes">起始节点列表</param>
        /// <returns>匹配的组件总数</returns>
        template<typename TObject>
        static  uint    countObjects(const Nodes&  nodes)
        {
            uint    result  =   0;
            for (auto& node : nodes)
            {
                result  +=  countObject<TObject>(node);
            }
            return  result;
        }

        /// <summary>
        /// 递归收集节点及其子节点中指定类型的组件
        /// </summary>
        /// <typeparam name="TObject">要收集的组件类型</typeparam>
        /// <param name="node">起始节点</param>
        /// <param name="result">收集结果输出列表</param>
        template<typename TObject>
        static  void    collectObject(const Node&  node,Components& result)
        {
            auto&   coms    =   node->components();
            for (auto& com : coms)
            {
                auto    obj     =   com->cast<TObject>();
                if (obj != nullptr)
                    result.push_back(com);
            }
            auto&   childs      =   node->children();
            for (auto object : childs)
            {
                Node    child   =   object->as<FENode>();
                if (node == nullptr)
                    continue;
                else
                    collectObject<TObject>(child,result);
            }
        }

        /// <summary>
        /// 收集一组节点及其子节点中指定类型的组件
        /// </summary>
        /// <typeparam name="TObject">要收集的组件类型</typeparam>
        /// <param name="nodes">起始节点列表</param>
        /// <param name="result">收集结果输出列表</param>
        template<typename TObject>
        static  void    collectObjects(const Nodes&  nodes,Components& result)
        {
            for (auto& node : nodes)
            {
                collectObject<TObject>(node,result);
            }
        }
    };

    using   ComponentSys    =   SharedPtr<FEComponentSys>;
    using   ComSys          =   SharedPtr<FEComponentSys>;
}
