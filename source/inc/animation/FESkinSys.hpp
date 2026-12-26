#pragma     once
#include    <algorithm>
#include    <functional>
#include    <memory>
#include    <vector>
#include    "../FEComponentSys.hpp"
#include    "../graphic/FEScene.h"
#include    "../graphic/FEShaderDefine.h"
#include    "../node/FESkin.hpp"
#include    "../node/FESkinRuntime.hpp"
#include    "../node/FENode.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FESkinSys, "{8F2C4A61-3B7D-4E52-9C6A-1D5E7B9A0C43}");
    /// <summary>
    /// 骨骼动画系统:管理挂在节点上的 FESkin 组件,每帧在动画/约束之后、
    /// 渲染工厂更新之前完成蒙皮。
    /// 组件由场景在节点入场景时通过 dispatchToSystem 自动登记(FEAnimation 同一套机制),
    /// 系统不再每帧遍历整棵节点树。
    /// 唯一执行路径为 GPU compute shader:合成蒙皮矩阵写 SB_Skin,不支持则跳过。
    /// 本系统负责外部标脏桥接、按数据去重采集关节输入、管理运行期对象,
    /// 以及共享 compute 命令缓冲的创建与帧末提交。
    /// 每个登记项自带躯干数据与共享运行期输入,因此去重只靠运行期对象的帧号判断,
    /// 不需要额外的哈希表维护登记集合与数据映射。
    /// </summary>
    class   FE_API  FESkinSys   :public FEComponentSys ,public FESkinNotify
    {
        IMPLEMENT_CLASS_REFLECT(FESkinSys)
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FESkinSys(FEContext& ctx)
            :FEComponentSys(ctx)
        {
            /// 在动画、约束之后执行:蒙皮需要最终的关节世界矩阵
            priority(FEFactory::PT_Update).setOrder(FEFactory::UO_Skin);
        }
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源骨骼动画系统</param>
        FESkinSys(const FESkinSys& other)
            :FEComponentSys(other)
        {
            priority(FEFactory::PT_Update).setOrder(FEFactory::UO_Skin);
        }
        /// <summary>
        /// 析构:断开组件对系统的反向引用,避免系统销毁后组件仍回调
        /// </summary>
        virtual ~FESkinSys()
        {
            clear();
        }
        /// <summary>
        /// 登记一个蒙皮组件
        /// </summary>
        /// <param name="com">待登记的组件</param>
        /// <returns>1 表示登记成功,0 表示无效或已存在</returns>
        virtual size_t  addObject(Component com) override
        {
            FESkin*     skin    =   (com == nullptr) ? nullptr : com->cast<FESkin>();
            /// 通知槽位同时就是登记标记:登记时挂 this、摘除/清空时置空,
            /// 因此判"是否已被本系统登记"只需一次指针比较,无需扫描登记表
            if (skin == nullptr || skin->dataNotify() == this)
                return  0;
            Entry   entry;
            entry._skin =   skin;
            bindData(entry);
            insertEntry(std::move(entry));
            /// 关注组件的数据变更:换数据时即时重排登记项,维持二分查找前提
            skin->setDataNotify(this);
            return  1;
        }
        /// <summary>
        /// 共享骨骼数据变更回调(FESkinNotify):重挂运行期输入并恢复登记项有序
        /// </summary>
        /// <param name="skin">发生变更的组件</param>
        /// <param name="oldData">变更前的数据指针(只用于定位,不得解引用)</param>
        virtual void    onDataChanged(FESkin& skin,const FESkinData* oldData) override
        {
            rebindData(skin,oldData);
        }
        /// <summary>
        /// 批量登记蒙皮组件
        /// </summary>
        /// <param name="coms">待登记的组件列表</param>
        /// <returns>返回实际登记的数量</returns>
        virtual size_t  addObjects(const Components& coms) override
        {
            size_t  count   =   0;
            for (auto& com : coms)
                count   +=  addObject(com);
            return  count;
        }
        /// <summary>
        /// 摘除一个蒙皮组件
        /// </summary>
        /// <param name="com">待摘除的组件</param>
        /// <returns>1 表示摘除成功,0 表示无效或未登记</returns>
        virtual size_t  removeObject(Component com) override
        {
            FESkin*     skin    =   (com == nullptr) ? nullptr : com->cast<FESkin>();
            if (skin == nullptr)
                return  0;
            /// 登记项按 _data 升序:二分定位到同数据区间,再在区间内比较组件。
            /// 组件换数据会立即经 rebindData 重排,所以缓存数据与组件当前数据始终一致
            const   FESkinData* key =   skin->data().get();
            auto    itr =   lowerBound(key);
            for (;itr != _entries.end() && itr->_data.get() == key;++itr)
            {
                if (itr->_skin.get() != skin)
                    continue;
                /// 运行期输入由登记项共享持有:最后一个使用者摘除时随之释放
                _entries.erase(itr);
                skin->setDataNotify(nullptr);
                return  1;
            }
            return  0;
        }
        /// <summary>
        /// 批量摘除蒙皮组件
        /// </summary>
        /// <param name="coms">待摘除的组件列表</param>
        /// <returns>返回实际摘除的数量</returns>
        virtual size_t  removeObjects(const Components& coms) override
        {
            size_t  count   =   0;
            for (auto& com : coms)
                count   +=  removeObject(com);
            return  count;
        }
        /// <summary>
        /// 每帧蒙皮:按共享骨骼数据去重做外部标脏与输入采集,再逐个组件派发 compute;
        /// 所有皮肤共用同一个 compute 命令缓冲,帧末统一提交
        /// </summary>
        /// <param name="tmDelta">帧时间增量(秒),未使用</param>
        virtual void    update(const real& tmDelta) override
        {
            UNUSED(tmDelta);
            /// 同一 FESkinData 可能被多个 primitive/mesh 节点共享:
            /// 登记项按数据指针有序,同数据的组件必然相邻,据此每帧只标脏、采集一次
            const   FESkinData* lastData    =   nullptr;
            for (auto& entry : _entries)
            {
                if (entry._skin == nullptr || entry._data == nullptr
                    ||  entry._data.get() == lastData)
                    continue;
                lastData    =   entry._data.get();
                markDataDirty(*entry._data);
                entry._runtime->prepare(*entry._data);
            }

            FESkinFrame frame;
            for (auto& entry : _entries)
            {
                if (entry._skin == nullptr || entry._data == nullptr)
                    continue;
                entry._skin->update(frame,*entry._runtime);
            }
            if (frame._computeCmd != nullptr)
            {
                frame._computeCmd->end();
                frame._computeCmd->submit(ctx().device().queueCompute());
            }
        }
        /// <summary>
        /// 清空所有已登记的蒙皮组件与运行期输入
        /// </summary>
        virtual void    clear() override
        {
            for (auto& entry : _entries)
            {
                if (entry._skin != nullptr)
                    entry._skin->setDataNotify(nullptr);
            }
            _entries.clear();
        }
    protected:
        /// <summary>
        /// 登记项:蒙皮组件 + 其共享骨骼数据 + 该数据的运行期共享输入。
        /// 同一份骨骼数据的多个登记项指向同一个运行期对象。
        /// </summary>
        struct  Entry
        {
            /// <summary>
            /// 蒙皮组件(节点宿主由组件自身记录)
            /// </summary>
            Skin                            _skin;
            /// <summary>
            /// 组件当前的共享骨骼数据(数据被替换时重挂)
            /// </summary>
            SkinData                        _data;
            /// <summary>
            /// 该骨骼数据的运行期共享输入(同数据多项共用)
            /// </summary>
            SkinRuntime                     _runtime;
        };
        /// <summary>
        /// 蒙皮登记项数组
        /// </summary>
        using   Entries =   std::vector<Entry>;
        /// <summary>
        /// 按共享数据指针定位登记项:登记项始终按 _data 升序排列,
        /// 因此注册期用二分查找代替线性扫描
        /// </summary>
        /// <param name="data">目标共享骨骼数据指针(可为空,空指针排在最前)</param>
        /// <returns>第一个不小于 data 的登记项迭代器</returns>
        Entries::iterator   lowerBound(const FESkinData* data)
        {
            return  std::lower_bound(_entries.begin(),_entries.end(),data,
                                     [](const Entry& var,const FESkinData* key)
                                     {
                                         return  std::less<const FESkinData*>()(var._data.get(),key);
                                     });
        }
        /// <summary>
        /// 按共享数据指针有序插入登记项,维持二分查找前提
        /// </summary>
        /// <param name="entry">待插入的登记项(已挂接数据与运行期输入)</param>
        void    insertEntry(Entry&& entry)
        {
            _entries.insert(lowerBound(entry._data.get()),std::move(entry));
        }
        /// <summary>
        /// 挂接登记项的共享骨骼数据,并复用已有同类数据的运行期输入:
        /// 同一份骨骼数据只保留一份关节世界矩阵与共享输入缓冲。
        /// 入口条目只允许是数组之外的项(新登记或已摘出待重插的重挂项)。
        /// </summary>
        /// <param name="entry">待挂接的登记项</param>
        void    bindData(Entry& entry)
        {
            entry._data     =   nullptr;
            entry._runtime  =   nullptr;
            if (entry._skin == nullptr)
                return;
            entry._data     =   entry._skin->data();
            if (entry._data == nullptr)
                return;
            for (auto itr = lowerBound(entry._data.get());
                 itr != _entries.end() && itr->_data.get() == entry._data.get();
                 ++itr)
            {
                if (itr->_runtime != nullptr)
                {
                    entry._runtime  =   itr->_runtime;
                    return;
                }
            }
            entry._runtime  =   std::make_shared<FESkinRuntime>();
        }
        /// <summary>
        /// 外部标脏桥接:关节 FENode 由动画/约束/编辑器写入变换时会置
        /// FLAG_PROP_TRANS/SCALE/ROT,这里汇总为 FESkinData 的 DF_Dirty(只置位,不清除;
        /// DF_Dirty 的清除权完全归外部)。纯关节节点上的变换标志消费后清除,
        /// 避免静止帧反复标脏;自带 mesh 的关节不清,留给渲染工厂消费。
        /// </summary>
        /// <param name="data">共享骨骼数据</param>
        void    markDataDirty(FESkinData& data)
        {
            const   uint    transFlags  =   FENode::FLAG_PROP_TRANS
                                        |   FENode::FLAG_PROP_SCALE
                                        |   FENode::FLAG_PROP_ROT;
            for (auto& bone : data.bones())
            {
                FENode* joint   =   bone.node.get();
                if (joint == nullptr || !joint->flags().hasFlag(transFlags))
                    continue;
                data.markDirty();
                if (joint->mesh() == nullptr)
                    joint->flags().removeFlag(transFlags);
            }
        }
        /// <summary>
        /// 组件更换共享骨骼数据后立即重挂运行期输入,并恢复登记项按数据指针有序。
        /// 由组件的数据变更通知触发,因此不存在"缓存数据滞后于组件"的窗口
        /// </summary>
        /// <param name="skin">更换了骨骼数据的组件</param>
        /// <param name="oldData">更换前的数据指针(二分查找键,不解引用)</param>
        void    rebindData(FESkin& skin,const FESkinData* oldData)
        {
            auto    itr =   lowerBound(oldData);
            for (;itr != _entries.end() && itr->_data.get() == oldData;++itr)
            {
                if (itr->_skin.get() != &skin)
                    continue;
                /// 摘出后按新的数据指针重新挂接并插回,维持数组按数据有序
                Entry   entry   =   std::move(*itr);
                _entries.erase(itr);
                bindData(entry);
                insertEntry(std::move(entry));
                return;
            }
        }
    protected:
        /// <summary>
        /// 登记的蒙皮组件及其共享数据(由场景分发,节点移除时摘除)。
        /// 始终按 _data 指针升序:注册期二分查找共享运行期输入,
        /// 组件换数据时经变更通知即时重挂并重插,始终维持有序
        /// </summary>
        Entries     _entries;
    };

    using   SkinSys =   SharedPtr<FESkinSys>;
}
