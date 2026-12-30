
#include    "../../inc/FEReaderHelper.hpp"
#include    "../../inc/FEWriterHelper.hpp"
#include    "../../inc/FEObjectHelper.hpp"
#include    "../../inc/FENodeHelper.hpp"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/animation/FEAnimationSys.hpp"
#include    "../../inc/animation/FEPlayback.hpp"
#include    <cmath>

namespace FE
{
    /// <summary>
    /// 把节点加入动画系统的更新列表,由场景在动画系统 update 完成后显式刷新
    /// </summary>
    static  void    addToUpdateList(FEContext& ctx,Object object)
    {
        if (object == nullptr)
            return;
        auto    scene   =   ctx.scene();
        auto    sys     =   scene ? scene->animationSystem() : nullptr;
        if (sys != nullptr)
            sys->updateList().addObject(object);
    }

    FEPlayback::FEPlayback(FEContext& ctx)  
        :FEObject(ctx)
        ,FEObjectsTemplate<Animation, AnimationLess>(AnimationLessFunc)
    {
        _playMode       =   PT_Loop;
        _timeMode       =   TM_Default;
        _status         =   PS_Stoped;
        _elapseTime     =   0.0;
        _timeScale      =   1;
        _clipTime       =   0;
        _range          =   {};
    }
    FEPlayback::FEPlayback(const FEPlayback& other)
        :FEObject(other)
        ,FEObjectsTemplate<Animation, AnimationLess>(other)
    {
        _playMode       =   other._playMode;
        _timeMode       =   other._timeMode;
        _status         =   other._status;
        _elapseTime     =   other._elapseTime;
        _timeScale      =   other._timeScale;
        _clipTime       =   other._clipTime;
        _range          =   other._range;
        _name           =   other._name;
    }

    FEPlayback::~FEPlayback()
    {
        _objects.clear();
        _cache.clear();
    }

    void    FEPlayback::update(const real& delta)
    {
        if (_status != PS_Running || _objects.empty() )
            return;
        _elapseTime +=  delta;
        real    deltaTime   =   delta * _timeScale;
        switch(_timeMode)
        {
        case TM_Default:
            _clipTime   +=  deltaTime;
            break;
        case TM_Invert:
            _clipTime   -=  deltaTime;
            break;
        }
        switch (_playMode)
        {
        case PT_Once:
            {
                if (_clipTime > _range.y)
                {
                    _clipTime   =   _range.y;
                    _status     =   PS_Stoped;
                }   
                else if (_clipTime < _range.x)
                {
                    _clipTime   =   _range.x;
                    _status     =   PS_Stoped;
                }
            }
            break;
        case PT_Loop:
            {
                if (_clipTime > _range.y)
                {
                    _clipTime   =   _range.x;
                }
                else if (_clipTime < _range.x)
                {
                    _clipTime   =   _range.y;
                }
            }
            break;
        case PT_PingPong:
            {
                if (_timeMode == TM_Default && _clipTime > _range.y)
                {
                    _clipTime   =   _range.y;
                    _timeMode   =   TM_Invert;
                }
                else if (_timeMode == TM_Invert && _clipTime < _range.x)
                {
                    _clipTime   =   _range.x;
                    _timeMode   =   TM_Default;
                }
            }
            break;
        }
        if (_cache.empty())
        {
            /// 循环播放按循环语义采样:每个动画在自己的区间内取模,偏移即相位
            const   bool    bWrap   =   (_playMode == PT_Loop);
            for (auto& var : _objects)
            {
                var->update(_clipTime,bWrap);
            }
        }
        else
        {
            updateBatch(_clipTime,delta);
        }
    }

    void    FEPlayback::setClipTime(const real& clipTime)
    {
        /// 不做播放器级裁剪:每个动画自行判断时间是否落在自己的范围内,
        /// 范围外保持节点当前姿态(空动画的 _range 是 (-1,-1),裁剪会把时间错误地夹到 -1)
        _clipTime   =   clipTime;

        for (auto& var : _objects)
        {
            var->update(_clipTime);
        }
    }

    void    FEPlayback::updateBatch(const real& clipTime,const real& delta)
    {
        if (_cache.empty())
        {
            buildCache();
        }
        RealsObject             timeLine    =   nullptr;
        FEKeyFrameTrack::KFOff  kfValue     =   {};
        KeyFrameTrack           sampledTrack=   nullptr;   ///< 上次插值的轨道(同构实例共享)
        real                    sampledTm   =   0.0;
        FETrackResult           sampledResult;
        Object                  owner       =   nullptr;
        /// 缓存一次系统指针,避免逐个宿主节点重复经 ctx->scene()->animationSystem() 查询
        auto    scene   =   _ctx.scene();
        auto    sys     =   scene ? scene->animationSystem() : nullptr;

        for (auto& var : _cache)
        {
            /// 禁用的动画不播放
            if (var._anim && !var._anim->isEnable())
                continue;
            auto    track   =   var._track;
            /// 采样时间 = 时间线时间 - 动画偏移
            real    sampleTm    =   clipTime - var._offTime;
            if (_playMode == PT_Loop && var._offTime != real(0))
            {
                /// 循环模式下把采样时间按轨道自身区间取模:偏移只改变相位,
                /// 动画照常反复播放。否则超出自身区间的轨道会停首帧/末帧(冻结),
                /// 一个播放器里错开相位的动画就无法各自循环
                const   real2   trng    =   track->range();
                const   real    dur     =   trng.y - trng.x;
                if (dur > real(0))
                {
                    const   real    local   =   sampleTm - trng.x;
                    sampleTm    =   trng.x + local - dur * std::floor(local / dur);
                }
            }
            else
            {
                auto    range   =   track->range() + real2(var._offTime);
                if (clipTime < (range.x - delta) || clipTime > range.y + delta)
                    continue;
            }
            if (owner != var._owner)
            {
                /// FENode 的 beginSetProp 为空、endSetProp 仅递归 update() 子树;
                /// 批量路径在全部轨道采样完成后由 FEComponentSys::updateObjectList
                /// 统一 update + fireChanged,此处不再逐宿主提前递归重算子树
                if (owner && owner->as<FENode>() == nullptr)
                    owner->endSetProp(clipTime,false);
                owner   =   var._owner;
                if (owner && owner->as<FENode>() == nullptr)
                    owner->beginSetProp();
            }
            if (track->times() != timeLine)
            {
                timeLine    =   track->times();
                kfValue     =   track->calcFrameOffset(sampleTm);
            }
            /// 多个同构实例共享同一条关键帧轨道与同一时刻:插值只需计算一次,
            /// 后续实例直接复用采样结果,只做属性写回
            if (track != sampledTrack || kfValue.clipTm != sampledTm)
            {
                sampledResult._track    =   track;
                sampledResult._prop     =   track->propertyIndex();
                sampledResult._valid    =   track->update(kfValue,sampledResult);
                sampledTrack            =   track;
                sampledTm               =   kfValue.clipTm;
            }
            if (!sampledResult._valid)
                continue;

            var._anim->setProperty(sampledResult._prop,sampledResult._value);
            /// O(1) 追加到更新列表,由 updateObjectList 统一排序去重,
            /// 不为每帧 52000 个宿主构造哈希集合
            if (var._owner == nullptr)
                continue;
            if (sys != nullptr)
                sys->addUpdateNode(var._owner);
            else
                addToUpdateList(_ctx,var._owner);
        }
        if (owner && owner->as<FENode>() == nullptr)
            owner->endSetProp(clipTime,false);
    }

    void    FEPlayback::buildCache()
    {
        size_t  cnt =   0;
        for (auto& var : _objects)
        {
            cnt +=  var->clip()->objects().size();
        }
        _cache.reserve(cnt);
        for (auto& var : _objects)
        {
            auto&   tracks  =   var->clip()->objects();
            auto    owner   =   var->owner();
            real    offTime =   var->offset();
            for (auto& track : tracks)
            {
                TrackObject obj =   {track,owner,offTime,var};
                _cache.emplace_back(obj);
            }
        }
        /// <summary>
        ///  Ȱ   ʱ      
        ///  ڰ   ʱ   ߶       ,    ͬһʱ   .  ͬtimeLine   󶼼     һ    , ڰ  ն       
        /// </summary>
        /// 按 offTime -> timeLine -> track -> owner 排序:
        /// 同一时间轴连续以复用 calcFrameOffset,同一轨道的多个实例连续以复用插值结果
        std::sort(_cache.begin(),_cache.end(),[](const TrackObject& l,const TrackObject& r)
        {
            if (l._offTime != r._offTime)
                return  l._offTime < r._offTime;
            if (l._track->times().get() != r._track->times().get())
                return  l._track->times().get() < r._track->times().get();
            if (l._track.get() != r._track.get())
                return  l._track.get() < r._track.get();
            return  l._owner.get() < r._owner.get();
        });
    }

    void    FEPlayback::clearCache()
    {
        _cache.clear();
    }

    real2   FEPlayback::calcRange()
    {
        real2   result(-1,-1);
        if (_objects.empty())
            return  result;
        else
            result  =   _objects.front()->range();

        for (size_t i = 1 ;i < _objects.size(); ++ i)
        {
            auto    rng =   _objects[i]->range();
            result.x    =   (std::min)(result.x,rng.x);
            result.y    =   (std::max)(result.y,rng.y);
        }
        return   result;
    }


    size_t  FEPlayback::queryDepends(ObjectUSet& uSet) const
    {
        auto    count   =   uSet.size();
        for (auto  var: objects())
        {
            uSet.emplace(var);
        }
        return  uSet.size() - count;
    }

    void    FEPlayback::serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const
    {
        UNUSED(version);
        FEChunkBits bits(chunk._flags);
        /// 播放器名仅在非默认值时写入;旧文件该位恒为 0,读取时回落 "default"
        bits._bit0      =   (_name.empty() || _name == "default") ? 0 : 1;
        chunk._flags    =   bits._value;

        writer.write(_playMode,   FEWriter::Tag{nullptr,"playMode",   "uint8",FEWriter::Tag::DD_ATTR});
        writer.write(_timeMode,   FEWriter::Tag{nullptr,"timeMode",   "uint8",FEWriter::Tag::DD_ATTR});
        writer.write(_timeScale,  FEWriter::Tag{nullptr,"timeScale",  "real",FEWriter::Tag::DD_ATTR});
        if (bits._bit0)
        {
            auto    result  =   writer.write(_name, FEWriter::Tag{nullptr,"name", "string",FEWriter::Tag::DD_ATTR});
            UNUSED(result);
        }
        
        const   uint    count   =   (uint)_objects.size();
        writer.write(count, FEWriter::Tag{ctx._hTag,"animCount", "uint32",FEWriter::Tag::DD_ATTR});
        for (auto& object: objects())
        {
            /// 每段动画单独一个子节点, 文本格式下多个引用不会互相覆盖
            const   auto    hTag    =   writer.beginTag(FEWriter::Tag{ctx._hTag,"animation","animation",FEWriter::Tag::DD_ATTR});
            writer.write(object->objectId(), FEWriter::Tag{hTag,"id", "ref",FEWriter::Tag::DD_ATTR});
            writer.endTag(hTag);
        }
    }
    void    FEPlayback::deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx)
    {
        UNUSED(version);

        FEChunkBits bits(chunk._flags);
        reader.read(_playMode,   FEWriter::Tag{nullptr,"playMode",   "uint8",FEWriter::Tag::DD_ATTR});
        reader.read(_timeMode,   FEWriter::Tag{nullptr,"timeMode",   "uint8",FEWriter::Tag::DD_ATTR});
        reader.read(_timeScale,  FEWriter::Tag{nullptr,"timeScale",  "real",FEWriter::Tag::DD_ATTR});
        /// 播放器名:默认值不落盘,旧文件无该位时保持默认名
        _name   =   "default";
        if (bits._bit0)
            reader.read(_name, FEWriter::Tag{nullptr,"name", "string",FEWriter::Tag::DD_ATTR});

        uint            count   =   0;
        reader.read(count, FEWriter::Tag{nullptr,"animCount", "uint32",FEWriter::Tag::DD_ATTR});
        /// 动画可能写在播放器之后,用共享状态收集,全部回填后再统一提交
        auto            objects =   std::make_shared<Animations>();
        bool            missing =   false;
        objects->reserve(count);
        for (uint i = 0; i < count; i++)
        {
            const   auto    hTag    =   reader.beginTag(FEWriter::Tag{ctx._hTag,"animation","animation",FEWriter::Tag::DD_ATTR});
            FEUuid          objectId;
            const   auto    result  =   reader.read(objectId, FEWriter::Tag{hTag,"id", "ref",FEWriter::Tag::DD_ATTR});
            reader.endTag(hTag);
            assert(result == sizeof(objectId));
            if (result != sizeof(objectId))
                continue;
            Object  temp    =   ctx.query(objectId,nullptr,FESerializeCtx::O_Query).first;
            if (temp != nullptr)
            {
                auto    object  =   temp->cast<FEAnimation>();
                if (object != nullptr)
                    objects->push_back(object);
                continue;
            }
            missing =   true;
            ctx.bindLater(objectId,[objects](Object object)->bool
            {
                auto    anim    =   object->cast<FEAnimation>();
                if (anim == nullptr)
                    return  false;
                objects->push_back(anim);
                return  true;
            });
        }
        if (!missing)
            setObjects(std::move(*objects));
        else
        {
            FEPlayback* self    =   this;
            ctx.afterResolve([self,objects]()
            {
                /// setObjects 内部会排序去重,回填顺序无关紧要
                self->setObjects(std::move(*objects));
            });
        }
    }
    
}
