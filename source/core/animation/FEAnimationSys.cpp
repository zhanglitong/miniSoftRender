#include    "../../inc/animation/FEAnimationSys.hpp"

namespace   FE
{
    FEAnimationSys::FEAnimationSys(FEContext& ctx)
        :FEComponentSys(ctx)
    {
        /// 动画先于约束求解:约束系统读取动画采样后的世界变换
        priority(FEFactory::PT_Update).setOrder(FEFactory::UO_Animation);
    }

    FEAnimationSys::FEAnimationSys(const FEAnimationSys& other)
        :FEComponentSys(other)
    {}

    Animation   FEAnimationSys::animationOf(Object owner)
    {
        if (owner == nullptr)
            return  nullptr;
        for (auto& var : _playbacks)
        {
            if (var.second == nullptr)
                continue;
            Animation   anim    =   var.second->animationOf(owner);
            if (anim != nullptr)
                return  anim;
        }
        return  nullptr;
    }

    bool    FEAnimationSys::setNodeProperty(Object node,int prop,const KFValue& value)
    {
        if (node == nullptr)
            return  false;
        Animation   anim    =   animationOf(node);
        if (anim != nullptr)
        {
            /// 播放中禁止编辑:播放驱动会在下一帧用采样值覆盖编辑结果,
            /// 而且编辑值对应的时间与播放时间不一致,写进去没有意义
            Playback    playback    =   playbackOf(anim);
            if (playback != nullptr && playback->status() == FEPlayback::PS_Running)
                return  false;
            return  anim->setProperty(prop,value);
        }
        return  node->setProperty(prop,value);
    }

    Playback    FEAnimationSys::getOrCreate(const String& name)
    {
        auto        itr     =   _playbacks.find(name);
        if (itr != _playbacks.end())
            return  itr->second;
        Playback    playback    =   new FEPlayback(_ctx);
        /// 播放器名同时记录在对象上,编辑器重命名时据此同步索引键
        playback->setName(name);
        _playbacks[name]        =   playback;
        return  playback;
    }

    size_t  FEAnimationSys::addObject(Component com,const String& playbackName)
    {
        if (com == nullptr)
            return  0;
        FEAnimation*    anim    =   (FEAnimation*)(com->as<FEAnimation>());
        if (anim == nullptr)
            return  0;
        const   String  targetName  =   playbackName.empty() ? String("default") : playbackName;
        auto            itr         =   _owners.find(anim);
        if (itr != _owners.end())
        {
            /// 默认名(场景分发路径):保持既有分组,不移动
            if (targetName == "default")
                return  0;
            Playback    owner   =   itr->second;
            Playback    target  =   getOrCreate(targetName);
            if (owner == target)
                return  0;
            if (owner != nullptr)
                owner->removeObject(anim);
            itr->second =   target;
            return  target->addObject(anim);
        }
        Playback    target  =   getOrCreate(targetName);
        const   size_t  added   =   target->addObject(anim);
        _owners[anim]   =   target;
        return  added;
    }

    size_t  FEAnimationSys::addPlayback(Playback playback)
    {
        if (playback == nullptr)
            return  0;
        const   String  name    =   playback->name().empty() ? String("default") : playback->name();
        auto            itr     =   _playbacks.find(name);
        if (itr != _playbacks.end() && itr->second == playback)
            return  0;
        String  unique  =   name;
        int     index   =   1;
        while (_playbacks.find(unique) != _playbacks.end())
        {
            unique  =   name + std::to_string(index);
            ++index;
        }
        playback->setName(unique);
        _playbacks[unique]  =   playback;
        /// 建立动画到播放器的反查索引,避免逐个线性扫描
        for (const Animation& anim : playback->objects())
        {
            if (anim != nullptr)
                _owners[anim.get()] =   playback;
        }
        return  1;
    }

    size_t  FEAnimationSys::addObjects(const Components&  coms)
    {
        /// 按 clip 名分组后批量登记:逐个 addObject 在大规模实例下是 O(n^2),
        /// 批量路径由播放器内部"追加 + 排序 + 去重"完成
        std::map<String,Animations> groups;
        for (size_t i = 0; i < coms.size(); ++i)
        {
            Component   com     =   coms[i];
            FEAnimation* anim   =   (com == nullptr) ? nullptr : (FEAnimation*)(com->as<FEAnimation>());
            if (anim == nullptr)
                continue;
            /// 已归属某个播放器(例如打开工程后恢复的分组)保持原归属
            if (_owners.find(anim) != _owners.end())
                continue;
            const   String& clipName    =   anim->name();
            groups[clipName.empty() ? String("default") : clipName].push_back(anim);
        }
        size_t  count   =   0;
        for (auto& var : groups)
        {
            Playback    playback    =   getOrCreate(var.first);
            count   +=  playback->addObjects(var.second);
            for (const Animation& anim : var.second)
                _owners[anim.get()] =   playback;
        }
        return  count;
    }

    size_t  FEAnimationSys::removeObject(Component com)
    {
        if (com == nullptr)
            return  0;
        return  removeFromPlaybacks({com});
    }

    size_t  FEAnimationSys::removeObjects(const Components& coms)
    {
        if (coms.empty())
            return  0;
        return  removeFromPlaybacks(coms);
    }

    void    FEAnimationSys::clear()
    {
        _playbacks.clear();
        _owners.clear();
    }

    void    FEAnimationSys::update(const real& tmDelta)
    {
        for (auto& var : _playbacks)
        {
            var.second->update(tmDelta);
        }
    }

    void    FEAnimationSys::setClipTime(const real& clipTime)
    {
        for (auto& var : _playbacks)
        {
            var.second->setClipTime(clipTime);
        }
    }

    void    FEAnimationSys::refreshRange()
    {
        for (auto& var : _playbacks)
        {
            var.second->refreshRange();
        }
    }

    void    FEAnimationSys::updateObjectList()
    {
        /// 直接取走内部列表(swap),不再拷贝快照后逐个清空:
        /// 省掉每帧 15.6 万次原子引用计数递增与同样次数的递减
        Objects objects =   _updateList.takeObjects();
        /// 追加路径不保证有序与去重,这里按指针排序;
        /// unique 返回的逻辑尾之后是已移出的空指针,不再参与遍历与二分查找,
        /// 因此无需 erase(省掉约 2/3 元素的引用计数释放)
        std::sort(objects.begin(),objects.end(),ObjectLessFunc);
        auto    tail    =   std::unique(objects.begin(),objects.end());
        _tops.clear();
        for (auto itr = objects.begin();itr != tail;++itr)
        {
            auto    node    =   itr->get() == nullptr ? nullptr : (*itr)->cast<FENode>();
            if (node == nullptr || !node->flags().hasFlags(FENode::ModifyValue))
                continue;
            if (hasDirtyAncestor(objects.begin(),tail,node))
                continue;
            _tops.push_back(node);
        }
        for (auto& node : _tops)
            node->update();
        for (auto& node : _tops)
            node->fireChanged(this);
    }

    bool    FEAnimationSys::hasDirtyAncestor(Objects::const_iterator first,Objects::const_iterator last,const FENode* node)
    {
        for (auto cur = node->parent(); cur != nullptr; cur = cur->parent())
        {
            const   void*   key =   cur.get();
            auto    itr =   std::lower_bound(first,last,key,
                                             [](const Object& l,const void* r)
                                             {
                                                 return  l.get() < r;
                                             });
            if (itr != last && itr->get() == key)
                return  true;
        }
        return  false;
    }

    Playback    FEAnimationSys::playbackOf(const Animation& anim) const
    {
        if (anim == nullptr)
            return  nullptr;
        auto    itr =   _owners.find(anim.get());
        return  (itr == _owners.end()) ? nullptr : itr->second;
    }

    size_t  FEAnimationSys::removeFromPlaybacks(const Components& coms)
    {
        Animations  anims(coms.size());
        for (size_t i = 0; i < coms.size(); ++i)
        {
            anims[i]    =   (FEAnimation*)(coms[i]->as<FEAnimation>());
        }
        size_t  count   =   0;
        for (auto& var : _playbacks)
        {
            count   +=  var.second->removeObjects(anims);
        }
        for (const Animation& anim : anims)
        {
            if (anim != nullptr)
                _owners.erase(anim.get());
        }
        return  count;
    }
}
