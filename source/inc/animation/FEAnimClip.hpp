#pragma     once
#include    "FEKeyFrameTrack.hpp"
#include    "FETrackResult.hpp"
#include    "../FEObjectsTemplate.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEAnimClip, "{4DC5CFDD-59F2-4715-A852-10C8A76D06E6}");

    /// <summary>
    /// 轨道排序比较器:按时间对象指针排序
    /// </summary>
    constexpr   auto    TrackLessFunc = [](const KeyFrameTrack& l, const KeyFrameTrack& r)
    {
        return  l->times().get() < r->times().get();
    };
    /// <summary>
    /// 轨道排序比较器类型
    /// </summary>
    using   TrackLess    =   decltype(TrackLessFunc);

    class   FEAnimation;

    /// <summary>
    /// 设计上要求clip可以被重用，例如车的四个轮子对象,clip是一样的
    /// 但如果每一个轮子开始转动的时间不一样，其他行为一样，需要把track的时间轴局部化,把起始时间作为被动画对象的属性数据
    /// 创建track时候,开始时间都是从0开始
    /// 就可以实现一份数据，在不同的时间上，被多次复用
    /// </summary>
    class   FE_API  FEAnimClip
        :public FEObject
        ,public FEObjectsTemplate<KeyFrameTrack, TrackLess>
    {
    public:
        /// <summary>
        /// 动画剪辑状态标志位
        /// </summary>
        enum    ClipFlag
        {
            /// <summary>
            /// 标记数据变更
            /// </summary>
            ClipChanged    =   FLAG_LAST,
        };
    public:
        IMPLEMENT_CLASS_REFLECT(FEAnimClip)
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEAnimClip(FEContext& ctx);
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源动画剪辑</param>
        FEAnimClip(const FEAnimClip& other);
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEAnimClip();
    public:
        /// <summary>
        /// 向 clip 中所有轨道添加关键帧
        /// 值类型不匹配的轨道会被跳过(track->addKeyFrame 返回 false)
        /// </summary>
        /// <param name="time">关键帧时间点</param>
        /// <param name="val">关键帧值</param>
        /// <returns>是否有任意轨道添加成功</returns>
        bool    addKeyFrame(const real& time,const KFValue& val);
        /// <summary>
        /// 在指定索引位置向 clip 中所有轨道插入关键帧
        /// 值类型不匹配或索引越界的轨道会被跳过
        /// </summary>
        /// <param name="idx">插入位置索引</param>
        /// <param name="time">关键帧时间点</param>
        /// <param name="val">关键帧值</param>
        /// <returns>是否有任意轨道插入成功</returns>
        bool    insertKeyFrame(size_t idx,const real& time,const KFValue& val);
        /// <summary>
        /// 从 clip 中所有轨道移除指定时间点的关键帧
        /// </summary>
        /// <param name="time">关键帧时间点</param>
        /// <returns>是否有任意轨道移除成功</returns>
        bool    removeKeyFrame(const real& time);
        /// <summary>
        /// 从 clip 中所有轨道移除指定索引的关键帧
        /// </summary>
        /// <param name="idx">关键帧索引</param>
        /// <returns>是否有任意轨道移除成功</returns>
        bool    removeKeyFrame(size_t idx);
        /// <summary>
        /// 更新 clip 中所有轨道指定时间点的关键帧值
        /// </summary>
        /// <param name="time">关键帧时间点</param>
        /// <param name="val">新关键帧值</param>
        /// <returns>是否有任意轨道更新成功</returns>
        bool    updateKeyFrame(const real& time,const KFValue& val);
        /// <summary>
        /// 更新 clip 中所有轨道指定索引的关键帧值
        /// </summary>
        /// <param name="idx">关键帧索引</param>
        /// <param name="val">新关键帧值</param>
        /// <returns>是否有任意轨道更新成功</returns>
        bool    updateKeyFrame(size_t idx,const KFValue& val);
        /// <summary>
        /// 优化时间线:检测所有 track,若 times 值相同则共享同一个 RealsObject
        /// 保留第一份,其余 track 通过 setTimeObject 引用同一份
        /// 共享后可启用 FEPlayback::updateBatch 中"相同时间线只算一次 calcFrameOffset"的优化
        /// </summary>
        void    simplifyTimeline();
        /// <summary>
        /// 是否发生变更
        /// </summary>
        /// <returns>true 表示存在变更</returns>
        bool    isChanged() const;
        /// <summary>
        /// 清除变更标志
        /// </summary>
        void    clearChanged()
        {
            flags().removeFlag(ClipChanged);
        }
        /// <summary>
        /// 获取帧范围
        /// </summary>
        /// <returns>动画的帧时间区间(min,max),所有轨道为空时返回默认值</returns>
        real2   range() const;
        /// <summary>
        /// 获取所有track,只读
        /// </summary>
        /// <returns>轨道列表常量引用</returns>
        auto&   tracks() const
        {
            return  _objects;
        }

        /// <summary>
        /// 添加track
        /// </summary>
        /// <param name="track">待添加的轨道</param>
        /// <returns>添加的track对象数</returns>
        size_t  addTrack(KeyFrameTrack track)
        {
            return  addObject(track);
        }
        /// <summary>
        /// 添加track
        /// </summary>
        /// <param name="tracks">待添加的轨道列表</param>
        /// <returns>添加的track对象数</returns>
        size_t  addTracks(const KeyFrameTracks& tracks)
        {
            return  addObjects(tracks);
        }
        /// <summary>
        /// update() 用 calcFrameOffset() 缓存了二分查找结果（针对共享 timeline 的优化），然后走 3 参数重载。
        /// 相同时间线的track更新计算中，减少了二分查找开销
        /// </summary>
        /// <param name="clipTime">时间线时间(从开始播放开始计时),单位秒</param>
        /// <param name="results">输出的各轨道采样结果</param>
        void    update(const real& clipTime,TrackResults& results);
    protected:
        /// <summary>
        /// 传统流程,速度慢
        /// </summary>
        /// <param name="frame">剪辑时间(秒)</param>
        /// <param name="results">输出的各轨道采样结果</param>
        void    update0(const real& frame,TrackResults& results)
        {
            results.resize(_objects.size());
            /// 注意这里
            for (size_t i = 0 ;i < _objects.size() ; ++ i)
            {
                auto        track   =   _objects[i];
                results[i]._track   =   track;
                results[i]._prop    =   track->propertyIndex();
                results[i]._valid   =   track->update(frame,results[i]);
            }
        }
    protected:
        /// <summary>
        /// 子类可以重写，添加对象的回调函数
        /// </summary>
        virtual void    onAddObject (KeyFrameTrack) override
        {
            flags().addFlag(ClipChanged);
        }
        /// <summary>
        /// 移除对象通知，子类重写
        /// </summary>
        virtual void    onRemoveObject(KeyFrameTrack) override
        {
            flags().addFlag(ClipChanged);
        }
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
    };


    using   AnimClip    =   SharedPtr<FEAnimClip>;
    using   AnimClips   =   std::vector<AnimClip>;
}
