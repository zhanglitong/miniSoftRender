#include    "../../../inc/skin/system/FESkinSys.hpp"

namespace   FE
{
    FESkinSys::FESkinSys(FEContext& ctx)
        :FEComponentSys(ctx)
    {
        /// 在动画、约束之后执行:蒙皮需要最终的关节世界矩阵
        priority(FEFactory::PT_Update).setOrder(FEFactory::UO_Skin);
        /// 关节变换(含祖先变换递归传播)经节点树事件被动通知:
        /// 动画/约束系统在各自的 updateObjectList 中 fireChanged,时机早于 UO_Skin
        _ctx.nodeTree().eventsChangedNode() += {this,[this](FENode* node,const void* source,bool subtree)
        {
            onNodeChanged(node,source,subtree);
        }};
    }
    FESkinSys::FESkinSys(const FESkinSys& other)
        :FEComponentSys(other)
    {
        priority(FEFactory::PT_Update).setOrder(FEFactory::UO_Skin);
    }
    FESkinSys::~FESkinSys()
    {
        _ctx.nodeTree().eventsChangedNode() -= {this};
        clear();
    }
    size_t  FESkinSys::addObject(Component com)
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
    void    FESkinSys::onDataChanged(FESkin& skin,const FESkeleton* oldData)
    {
        rebindData(skin,oldData);
    }
    size_t  FESkinSys::addObjects(const Components& coms)
    {
        size_t  count   =   0;
        for (auto& com : coms)
            count   +=  addObject(com);
        return  count;
    }
    size_t  FESkinSys::removeObject(Component com)
    {
        FESkin*     skin    =   (com == nullptr) ? nullptr : com->cast<FESkin>();
        if (skin == nullptr)
            return  0;
        /// 登记项按 _data 升序:二分定位到同数据区间,再在区间内比较组件。
        /// 组件换数据会立即经 rebindData 重排,所以缓存数据与组件当前数据始终一致
        const   FESkeleton* key =   skin->data().get();
        auto    itr =   lowerBound(key);
        for (;itr != _entries.end() && itr->_data.get() == key;++itr)
        {
            if (itr->_skin.get() != skin)
                continue;
            /// 运行期输入由登记项共享持有:最后一个使用者摘除时随之释放,
            /// 并同步摘除该数据的关节索引与 palette
            SkeletonPtr data    =   itr->_data;
            _entries.erase(itr);
            auto    next    =   lowerBound(key);
            if (next == _entries.end() || next->_data.get() != key)
                removeDataIndex(*data);
            skin->setDataNotify(nullptr);
            return  1;
        }
        return  0;
    }
    size_t  FESkinSys::removeObjects(const Components& coms)
    {
        size_t  count   =   0;
        for (auto& com : coms)
            count   +=  removeObject(com);
        return  count;
    }
    void    FESkinSys::clear()
    {
        for (auto& entry : _entries)
        {
            if (entry._skin != nullptr)
                entry._skin->setDataNotify(nullptr);
        }
        _entries.clear();
        _jointIndex.clear();
        _indexedRevision.clear();
    }

    void    FESkinSys::update(const real& tmDelta)
    {
        UNUSED(tmDelta);
        /// 同一 FESkeleton 可能被多个 primitive/mesh 节点共享:
        /// 登记项按数据指针有序,同数据的组件必然相邻,据此每份数据只索引、采集与合成一次。
        /// 关节变换的脏信号来自事件回调,这里只消费 DF_Dirty,不检测关节标志
        const   FESkeleton* lastData    =   nullptr;
        for (auto& entry : _entries)
        {
            if (entry._skin == nullptr || entry._data == nullptr
                ||  entry._data.get() == lastData)
                continue;
            lastData    =   entry._data.get();
            refreshDataIndex(*entry._data);
            /// palette 上提到骨骼级:同一骨骼的所有 mesh 节点共用一份合成结果与缓冲
            entry._instance->prepare(*entry._data);
            entry._palette->update(*entry._instance);
            entry._palette->upload(ctx());
        }

        FESkinFrame frame;
        for (auto& entry : _entries)
        {
            if (entry._skin == nullptr || entry._palette == nullptr)
                continue;
            entry._skin->update(frame,*entry._palette);
        }
        if (frame._computeCmd != nullptr)
        {
            frame._computeCmd->end();
            frame._computeCmd->submit(ctx().device().queueCompute());
        }
    }

    FESkinSys::Entries::iterator    FESkinSys::lowerBound(const FESkeleton* data)
    {
        return  std::lower_bound(_entries.begin(),_entries.end(),data,
                                 [](const Entry& var,const FESkeleton* key)
                                 {
                                     return  std::less<const FESkeleton*>()(var._data.get(),key);
                                 });
    }
    void    FESkinSys::insertEntry(Entry&& entry)
    {
        _entries.insert(lowerBound(entry._data.get()),std::move(entry));
    }
    void    FESkinSys::bindData(Entry& entry)
    {
        entry._data     =   nullptr;
        entry._instance =   nullptr;
        entry._palette  =   nullptr;
        if (entry._skin == nullptr)
            return;
        entry._data     =   entry._skin->data();
        if (entry._data == nullptr)
            return;
        /// 首个使用者注册该数据的关节索引;已有使用者时按 revision 直接返回
        refreshDataIndex(*entry._data);
        for (auto itr = lowerBound(entry._data.get());
             itr != _entries.end() && itr->_data.get() == entry._data.get();
             ++itr)
        {
            if (itr->_palette != nullptr)
            {
                entry._instance =   itr->_instance;
                entry._palette  =   itr->_palette;
                return;
            }
        }
        entry._instance         =   std::make_shared<FESkeletonInstance>();
        entry._palette          =   std::make_shared<FESkinPalette>(entry._data);
    }
    void    FESkinSys::onNodeChanged(FENode* node,const void* source,bool subtree)
    {
        UNUSED(source);
        if (node == nullptr)
            return;
        const   uint    transFlags  =   FENode::FLAG_PROP_TRANS
                                    |   FENode::FLAG_PROP_SCALE
                                    |   FENode::FLAG_PROP_ROT;
        auto    markJoint   =   [this,transFlags](FENode* target)
        {
            if (!target->flags().hasFlag(transFlags))
                return;
            auto    itr =   _jointIndex.find(target);
            if (itr == _jointIndex.end())
                return;
            for (FESkeleton* data : itr->second)
                data->markDirty();
        };
        if (!subtree)
        {
            markJoint(node);
            return;
        }
        /// 批量子树事件:迭代遍历整棵子树完成关节标脏,不拆成 N 次单点回调
        std::vector<FENode*>    stack;
        stack.reserve(64);
        stack.push_back(node);
        while (!stack.empty())
        {
            FENode* cur =   stack.back();
            stack.pop_back();
            markJoint(cur);
            for (auto& var : cur->children())
                if (auto child = var->as<FENode>())
                    stack.push_back(child);
        }
    }
    void    FESkinSys::refreshDataIndex(const FESkeleton& data)
    {
        auto    rev =   _indexedRevision.find(&data);
        if (rev != _indexedRevision.end() && rev->second == data.revision())
            return;
        removeDataIndex(data);
        for (const auto& bone : data.bones())
        {
            if (bone.node == nullptr)
                continue;
            _jointIndex[bone.node.get()].push_back(const_cast<FESkeleton*>(&data));
        }
        _indexedRevision[&data] =   data.revision();
    }
    void    FESkinSys::removeDataIndex(const FESkeleton& data)
    {
        for (auto itr = _jointIndex.begin();itr != _jointIndex.end();)
        {
            auto&   datas   =   itr->second;
            datas.erase(std::remove(datas.begin(),datas.end(),&data),datas.end());
            if (datas.empty())
                itr =   _jointIndex.erase(itr);
            else
                ++itr;
        }
        _indexedRevision.erase(&data);
    }
    void    FESkinSys::rebindData(FESkin& skin,const FESkeleton* oldData)
    {
        auto    itr =   lowerBound(oldData);
        for (;itr != _entries.end() && itr->_data.get() == oldData;++itr)
        {
            if (itr->_skin.get() != &skin)
                continue;
            /// 摘出后按新的数据指针重新挂接并插回,维持数组按数据有序;
            /// 旧数据若已无其他使用者,同步摘除其关节索引与 palette,避免悬垂指针
            Entry   entry   =   std::move(*itr);
            const   FESkeleton* oldKey  =   entry._data.get();
            SkeletonPtr     oldSkin =   entry._data;
            _entries.erase(itr);
            auto    next    =   lowerBound(oldKey);
            if (next == _entries.end() || next->_data.get() != oldKey)
                removeDataIndex(*oldSkin);
            bindData(entry);
            insertEntry(std::move(entry));
            return;
        }
    }
}
