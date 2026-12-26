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
    class   FE_API  FESkinSys :public FEComponentSys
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
        /// 登记一个蒙皮组件
        /// </summary>
        /// <param name="com">待登记的组件</param>
        /// <returns>1 表示登记成功,0 表示无效或已存在</returns>
        virtual size_t  addObject(Component com) override
        {
            FESkin*     skin    =   (com == nullptr) ? nullptr : com->cast<FESkin>();
            if (skin == nullptr || contains(skin))
                return  0;
            Entry   entry;
            entry._skin =   skin;
            bindData(entry);
            insertEntry(std::move(entry));
            return  1;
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
            /// 登记项按 _data 升序:二分定位到同数据区间,再在区间内比较组件
            const   FESkinData* key =   skin->data().get();
            auto    itr =   lowerBound(key);
            for (;itr != _entries.end() && itr->_data.get() == key;++itr)
            {
                if (itr->_skin.get() == skin)
                {
                    /// 运行期输入由登记项共享持有:最后一个使用者摘除时随之释放
                    _entries.erase(itr);
                    return  1;
                }
            }
            /// 组件在登记后被 setData 换过数据、顺序尚未恢复(本帧 update 还没跑):
            /// 按新数据二分会落到别的区间,这里退化为线性查找兜底
            itr =   std::find_if(_entries.begin(),_entries.end(),
                                 [skin](const Entry& var) { return var._skin.get() == skin; });
            if (itr == _entries.end())
                return  0;
            _entries.erase(itr);
            return  1;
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
            /// 组件可能被 setData 换过骨骼数据:先重挂并恢复按数据指针有序,
            /// 保证登记项的二分查找前提成立
            if (syncData())
                sortEntries();
            /// 同一 FESkinData 可能被多个 primitive/mesh 节点共享:
            /// 每个数据每帧只标脏、采集一次,由运行期对象的帧号保证
            const   uint64  frameId =   ++_frameId;
            for (auto& entry : _entries)
            {
                if (entry._skin == nullptr || entry._data == nullptr)
                    continue;
                if (!entry._runtime->beginFrame(frameId))
                    continue;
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
        /// 判断蒙皮组件是否已登记
        /// </summary>
        /// <param name="skin">待检查的蒙皮组件</param>
        /// <returns>true 表示已登记</returns>
        bool    contains(FESkin* skin) const
        {
            for (auto& var : _entries)
            {
                if (var._skin.get() == skin)
                    return  true;
            }
            return  false;
        }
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
        /// 恢复登记项按共享数据指针升序(仅在数据被替换后调用)
        /// </summary>
        void    sortEntries()
        {
            std::sort(_entries.begin(),_entries.end(),
                      [](const Entry& lhs,const Entry& rhs)
                      {
                          return  std::less<const FESkinData*>()(lhs._data.get(),rhs._data.get());
                      });
        }
        /// <summary>
        /// 同步登记项缓存的共享骨骼数据:组件被 setData 换过数据时重新挂接。
        /// 不改变数组顺序,由调用方在返回 true 时重排。
        /// </summary>
        /// <returns>true 表示有登记项的数据被替换</returns>
        bool    syncData()
        {
            bool    changed =   false;
            for (auto& entry : _entries)
            {
                if (entry._skin == nullptr)
                    continue;
                if (entry._skin->data().get() == entry._data.get())
                    continue;
                bindData(entry);
                changed =   true;
            }
            return  changed;
        }
        /// <summary>
        /// 挂接登记项的共享骨骼数据,并复用已有同类数据的运行期输入:
        /// 同一份骨骼数据只保留一份关节世界矩阵与共享输入缓冲。
        /// 入口条目既可以是待插入的新项,也可以是已在数组内的项(重挂时自身会被跳过)。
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
                if (itr->_runtime != nullptr && itr->_skin.get() != entry._skin.get())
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
    protected:
        /// <summary>
        /// 登记的蒙皮组件及其共享数据(由场景分发,节点移除时摘除)。
        /// 始终按 _data 指针升序:注册期二分查找共享运行期输入,
        /// 数据被替换后由 syncData() + sortEntries() 恢复有序
        /// </summary>
        Entries     _entries;
        /// <summary>
        /// 单调递增的帧号,用于让共享运行期输入每帧只采集一次
        /// </summary>
        uint64      _frameId    =   0;
    };

    using   SkinSys =   SharedPtr<FESkinSys>;
}
