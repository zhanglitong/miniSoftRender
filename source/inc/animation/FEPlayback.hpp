#pragma     once
#include    <functional>
#include    "FEAnimClip.hpp"
#include    "FEAnimation.hpp"
#include    "../FEObjectsTemplate.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEPlayback, "{0AFD2EDB-C83A-49F4-ACC6-52E6060D54E4}");

    /// <summary>
    /// lambda,按照动画的在时间线上的偏移量,从小到大排序
    /// </summary>
    constexpr   auto    AnimationLessFunc = [](const Animation& l, const Animation& r)
    {
        return  l->offset() < r->offset();
    };
    /// <summary>
    /// 动画排序比较器类型
    /// </summary>
    using   AnimationLess   =   decltype(AnimationLessFunc);

    /// <summary>
    /// 用来控制动画的播放
    /// 还没有想好如何统一编辑模式与非编辑模式
    /// TODO: 本质上是: 数据发生变化后如何重构cache,避免脏数据
    /// </summary>
    class   FE_API  FEPlayback
        :public FEObject
        ,public FEObjectsTemplate<Animation, AnimationLess>
    {
    public:
        using   FEObjectsTemplate<Animation, AnimationLess>::objects;
        /// <summary>
        /// 获取对象列表(非const版本)
        /// </summary>
        /// <returns>动画对象列表引用</returns>
        auto&   objects()
        {
            return  _objects;
        }
        /// <summary>
        /// 查找作用于指定对象的动画(播放器记录的动画列表顺序即查找顺序)
        /// </summary>
        /// <param name="owner">动画作用的对象(节点)</param>
        /// <returns>动画组件,没有时返回 nullptr</returns>
        Animation   animationOf(Object owner) const
        {
            if (owner == nullptr)
                return  nullptr;
            for (const Animation& anim : _objects)
            {
                if (anim != nullptr && anim->owner() == owner)
                    return  anim;
            }
            return  nullptr;
        }
    public:
        /// <summary>
        /// cache 中的一项:一条轨道应用到某个对象上的播放信息
        /// </summary>
        struct  TrackObject
        {
            /// <summary>
            /// keyframe track
            /// </summary>
            KeyFrameTrack   _track;
            /// <summary>
            /// 应用到哪个对象上
            /// </summary>
            Object          _owner;
            /// <summary>
            /// 开始播放时间
            /// </summary>
            real            _offTime;
            /// <summary>
            /// 所属动画,用于检查 isEnable
            /// </summary>
            Animation       _anim;
        };
        /// <summary>
        /// cache 项列表
        /// </summary>
        using   TrackObjects    =   std::vector<TrackObject>;
    public:
        IMPLEMENT_CLASS_REFLECT(FEPlayback)
    public:
        enum    PlayMode :uint8_t
        {
            /// <summary>
            /// 播放一次
            /// </summary>
            PT_Once,
            /// <summary>
            /// 循环播放，可设置循环次数
            /// </summary>
            PT_Loop,
            /// <summary>
            /// 乒乓循环模式，可以设置循环次数
            /// </summary>
            PT_PingPong
        };
        enum    TimeMode:uint8_t
        {
            /// <summary>
            /// 正向播放
            /// </summary>
            TM_Default,
            /// <summary>
            /// 倒放
            /// </summary>
            TM_Invert
        };
        /// <summary>
        /// 播放状态
        /// </summary>
        enum    PlayStatus:uint8_t
        {
            /// <summary>
            /// 播放中
            /// </summary>
            PS_Running  ,
            /// <summary>
            /// 已停止
            /// </summary>
            PS_Stoped
        };
        /// <summary>
        /// 播放器通知回调
        /// </summary>
        using   Notify  =   std::function<void(FEPlayback*)>;
        /// <summary>
        /// 通知回调映射表
        /// </summary>
        using   Notifys =   std::map<void*,Notify>;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEPlayback(FEContext& ctx);
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源播放器</param>
        FEPlayback(const FEPlayback& other);
        /// <summary>
        /// 析构函数
        /// </summary>
        ~FEPlayback();
    public:

        /// <summary>
        /// 编辑模式下,性能较差
        /// </summary>
        /// <returns>true 表示当前使用 cache 播放</returns>
        bool        isCacheMode() const
        {
            return  !_cache.empty();
        }
        /// <summary>
        /// 生成cache,可以提升动画的播放性能,但会影响编辑状态
        /// 所以典型的应用场景是: 在浏览播放动画场景中使用
        /// </summary>
        void        buildCache();
        /// <summary>
        /// 清除cache,动画更新过程会恢复到普通模式,性能会有所降低
        /// </summary>
        void        clearCache();
        /// <summary>
        /// 刷新动画范围,在编辑模式下修改关键帧后调用
        /// 重算_range并清空cache,确保后续setClipTime/update使用最新数据
        /// </summary>
        void        refreshRange()
        {
            _range  =   calcRange();
            clearCache();
        }
        /// <summary>
        /// 设置播放模式
        /// </summary>
        /// <param name="mode">播放模式(一次/循环/乒乓)</param>
        void        setMode(PlayMode mode)
        {
            _playMode   =   mode;
        }
        /// <summary>
        /// 播放
        /// </summary>
        void        play()
        {
            _status =   PS_Running;
        }
        /// <summary>
        /// 停止
        /// </summary>
        void        stop()
        {
            _status =   PS_Stoped;
        }

        /// <summary>
        /// 播放状态
        /// </summary>
        /// <returns>当前播放状态</returns>
        auto        status() const
        {
            return  _status;
        }
        /// <summary>
        /// 播放器名:动画系统以该名作为索引键,播放器记录自己持有的动画列表
        /// </summary>
        const   String& name() const
        {
            return  _name;
        }
        /// <summary>
        /// 设置播放器名
        /// </summary>
        /// <param name="name">新名称</param>
        void        setName(const String& name)
        {
            _name   =   name;
        }
        /// <summary>
        /// 更新
        /// </summary>
        /// <param name="delta">帧循环时间</param>
        void        update(const real& delta);
        /// <summary>
        /// 设置时间,动画直接跳转到对应的时间上
        /// </summary>
        /// <param name="clipTime">时间线时间(秒)</param>
        void        setClipTime(const real& clipTime);
    protected:
        /// <summary>
        /// 相同时间线同时计算
        /// </summary>
        /// <param name="clipTime">时间线时间(秒)</param>
        /// <param name="delta">帧时间增量(秒)</param>
        void        updateBatch(const real& clipTime,const real& delta);
        /// <summary>
        /// 添加对象通知
        /// </summary>
        virtual void    onAddObject(Animation anim) override
        {
            if (anim == nullptr)
                return;
            /// 增量合并范围:批量登记成千上万个动画时,
            /// 每次全量 calcRange 会退化成 O(n^2)
            if (_objects.size() <= 1)
                _range  =   anim->range();
            else
            {
                const   real2   rng =   anim->range();
                _range.x    =   (std::min)(_range.x,rng.x);
                _range.y    =   (std::max)(_range.y,rng.y);
            }
            /// 成员变化后轨道缓存里的宿主/偏移已过期,丢弃并在下次更新时重建
            clearCache();
        }
        /// <summary>
        /// 移除对象通知
        /// </summary>
        virtual void    onRemoveObject(Animation anim) override
        {
            UNUSED(anim);
            _range  =   calcRange();
            /// 同上:缓存里可能还留着已移除动画的轨道,必须丢弃
            clearCache();
        }
        /// <summary>
        /// 计算范围
        /// </summary>
        /// <returns>所有动画合并后的时间范围(min,max)</returns>
        real2       calcRange();
    protected:
        /// <summary>
        /// 获取依赖的对象,子类实现
        /// </summary>
        /// <param name="uSet">输出的依赖对象集合</param>
        /// <returns>返回依赖的对象个数</returns>
        virtual size_t  queryDepends(ObjectUSet& uSet) const override;
        /// <summary>
        /// 子类实现
        /// </summary>
        /// <param name="writer">写入器</param>
        /// <param name="chunk">数据头，子类可根据情况修改(flags字段)，实现一些优化处理</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        virtual void    serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const override;
        /// <summary>
        /// 子类实现,只关注自己需要读取的数据
        /// </summary>
        /// <param name="reader">读取器</param>
        /// <param name="chunk">数据头，子类可根据chunk._flags字段控制读取</param>
        /// <param name="ctx">上下文对象</param>
        virtual void    deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx) override;
    protected:
        /// <summary>
        /// 播放器名(动画系统中的索引键)
        /// </summary>
        String          _name;
        /// <summary>
        /// 播放模式(一次/循环/乒乓)
        /// </summary>
        PlayMode        _playMode;
        /// <summary>
        /// 时间模式(正放/倒放)
        /// </summary>
        TimeMode        _timeMode;
        /// <summary>
        /// 当前播放状态
        /// </summary>
        PlayStatus      _status;
        /// <summary>
        /// 从开始播放到停止经过过的所有时间和,真实时间
        /// </summary>
        real            _elapseTime;
        /// <summary>
        /// 时间线缩放，快放，慢放
        /// </summary>
        real            _timeScale;
        /// <summary>
        /// 从播放开始计算,不是真实的时间，是逻辑时间，带有缩放控制信息
        /// </summary>
        real            _clipTime;
        /// <summary>
        /// 帧时间范围
        /// </summary>
        real2           _range;
        /// <summary>
        /// 本帧各轨道的采样结果缓存
        /// </summary>
        TrackResults    _result;
        /// <summary>
        /// 缓冲所有_tracks / object;
        /// animtion 贡献 owner
        /// clip 贡献 track
        /// </summary>
        TrackObjects    _cache;
    };

    using   Playback    =   SharedPtr<FEPlayback>;
    using   Playbacks   =   std::vector<Playback>;
}
