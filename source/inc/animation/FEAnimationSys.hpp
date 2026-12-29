#pragma     once
#include    <unordered_map>
#include    "../FEComponentSys.hpp"
#include    "FEPlayback.hpp"
namespace   FE
{
    DEFINE_CLASS_UUID(FEAnimationSys, "{B9034F58-6040-45E5-AA5D-6954A55971AD}");
    /// <summary>
    /// 管理多个Action
    /// </summary>
    class   FE_API  FEAnimationSys :public FEComponentSys
    {
    public:
        /// <summary>
        /// 播放器名到播放器的映射表
        /// </summary>
        using   PlaybackMap =   std::map<String, Playback>;
    public:
        IMPLEMENT_CLASS_REFLECT(FEAnimationSys)
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEAnimationSys(FEContext& ctx);
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源动画系统</param>
        FEAnimationSys(const FEAnimationSys& other);
    public:
        /// <summary>
        /// 获取播放器映射表
        /// </summary>
        /// <returns>播放器映射表引用</returns>
        inline  auto&   playbacks()
        {
            return  _playbacks;
        }
        /// <summary>
        /// 获取播放器映射表(const)
        /// </summary>
        /// <returns>播放器映射表常量引用</returns>
        inline  auto&   playbacks() const
        {
            return  _playbacks;
        }
        /// <summary>
        /// 查找节点上登记的第一个动画组件(按播放器顺序,查找由播放器完成)
        /// </summary>
        /// <param name="owner">动画宿主对象</param>
        /// <returns>找到的动画组件,未登记时返回 nullptr</returns>
        Animation   animationOf(Object owner);
        /// <summary>
        /// 编辑写值:只修改目标对象(节点)属性,不写关键帧;
        /// 打帧由时间线的“打帧”动作负责
        /// </summary>
        /// <param name="node">目标节点</param>
        /// <param name="prop">属性索引</param>
        /// <param name="value">属性值</param>
        /// <returns>true 表示有修改</returns>
        bool    setNodeProperty(Object node,int prop,const KFValue& value);
        /// <summary>
        /// 创建或者获取
        /// </summary>
        /// <param name="name">播放器名,默认 "default"</param>
        /// <returns>已存在或新建的播放器</returns>
        Playback    getOrCreate(const String& name = "default");
    public:
        /// <summary>
        /// 添加动画组件:playbackName 为播放器名,默认 "default";
        /// 已归属某个播放器的动画保持原归属(打开工程后由播放器恢复的分组不被冲掉),
        /// 显式指定其它名字时才从原播放器移动到目标播放器
        /// </summary>
        /// <param name="com">动画组件</param>
        /// <param name="playbackName">播放器名,空串表示 default</param>
        /// <returns>返回登记成功的动画数</returns>
        virtual size_t  addObject(Component com,const String& playbackName = "default");
        /// <summary>
        /// 登记一个已存在的播放器(从工程文件加载时使用):
        /// 同名播放器已存在时自动加后缀,避免覆盖
        /// </summary>
        /// <param name="playback">播放器对象</param>
        /// <returns>1 登记成功,0 已登记或对象无效</returns>
        size_t  addPlayback(Playback playback);
        /// <summary>
        /// 批量登记动画组件:按名称分组后交给对应播放器批量追加
        /// </summary>
        /// <param name="coms">待登记的组件列表</param>
        /// <returns>返回登记成功的动画数</returns>
        virtual size_t  addObjects(const Components&  coms) override;
        /// <summary>
        /// 删除Animation
        /// </summary>
        /// <param name="com">待删除的动画组件</param>
        /// <returns>返回实际移除的动画数</returns>
        virtual size_t  removeObject(Component com) override;
        /// <summary>
        /// 删除多个Animation
        /// </summary>
        /// <param name="coms">待删除的动画组件列表</param>
        /// <returns>返回实际移除的动画数</returns>
        virtual size_t  removeObjects(const Components& coms) override;
        /// <summary>
        /// 清空所有播放器与反查索引
        /// </summary>
        virtual void    clear() override;
        /// <summary>
        /// 组件每一帧更新:只有播放中的播放器才推进并采样,
        /// 采样结果由动画自身在 update 内实时写入节点本地变换;
        /// 暂停时不做任何处理,节点保持当前姿态
        /// </summary>
        /// <param name="tmDelta">帧时间增量(秒)</param>
        virtual void    update(const real& tmDelta) override;
        /// <summary>
        /// 设置时间(时间线时间)
        /// </summary>
        /// <param name="clipTime">时间线时间(秒)</param>
        virtual void    setClipTime(const real& clipTime);
        /// <summary>
        /// 刷新所有动画的范围,在编辑模式下修改关键帧后调用
        /// </summary>
        virtual void    refreshRange();
        /// <summary>
        /// 只刷新"顶层脏节点":祖先同样在脏集合里的节点不再单独刷新,
        /// 由祖先的 update 与 fireChanged 的子树递归覆盖。
        /// 同一棵骨骼子树在一帧内因此只被遍历一次,避免逐节点重复整树遍历
        /// </summary>
        virtual void    updateObjectList() override;
    protected:
        /// <summary>
        /// 判断节点的祖先是否也在本帧脏集合中(集合已按指针排序,祖先用二分查找)
        /// </summary>
        /// <param name="first">去重后脏节点集合的起始迭代器</param>
        /// <param name="last">去重后脏节点集合的逻辑尾迭代器</param>
        /// <param name="node">待判断的脏节点</param>
        /// <returns>祖先也在集合中返回 true</returns>
        static  bool    hasDirtyAncestor(Objects::const_iterator first,Objects::const_iterator last,const FENode* node);
        /// <summary>
        /// 查找动画所属的播放器:动画是被播放器管理的对象,最多归属一个播放器
        /// </summary>
        /// <param name="anim">动画组件</param>
        /// <returns>所属播放器,未登记时返回 nullptr</returns>
        Playback    playbackOf(const Animation& anim) const;
        /// <summary>
        /// 从所有播放器中摘除这些组件对应的动画:
        /// 组件可能被登记在任意命名播放器下,删除时只遍历已有播放器,不创建新播放器
        /// </summary>
        /// <param name="coms">要摘除的动画组件</param>
        /// <returns>返回实际移除的动画数</returns>
        size_t  removeFromPlaybacks(const Components& coms);
        /// <summary>
        /// 播放器名到播放器的映射表
        /// </summary>
        PlaybackMap     _playbacks;
        /// <summary>
        /// 动画 -> 所属播放器 的反查索引:大规模实例下避免逐播放器线性扫描
        /// </summary>
        std::unordered_map<const FEAnimation*,Playback>    _owners;
        /// <summary>
        /// 本帧顶层脏节点缓存:刷新期间复用,避免每帧临时分配
        /// </summary>
        Nodes           _tops;
    };

    using   AnimSys   =   SharedPtr<FEAnimationSys>;
}
