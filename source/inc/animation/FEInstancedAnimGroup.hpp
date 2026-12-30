#pragma once
#include    "../FEContext.hpp"
#include    "../FEReference.hpp"
#include    "../node/FENode.hpp"
#include    "../node/FENodeTree.hpp"
#include    "../skin/asset/FESkin.hpp"
#include    "FEAnimClip.hpp"
#include    "FEAnimation.hpp"

namespace   FE
{
    /// <summary>
    /// 实例组动画批处理:把"每实例一个播放器 + 每骨骼一个动画组件"的逐组件通用属性管线,
    /// 换成"整组一次连续内存读写"。
    ///
    /// 设计要点:
    ///   1. 与骨骼无关的通用框架。组内实例必须同构(相同拓扑、相同通道集);
    ///      驱动哪些通道(位置/旋转/缩放)由各剪辑的数据决定。
    ///   2. 每实例仍保留独立时间线与相位,组只负责把 N 个实例的推进与写回批量化,
    ///      不共享时间线。
    ///   3. 所有状态都在本类(系统侧),FENode 只新增方法、不新增成员。
    ///   4. 采样用"重采样表":把剪辑按固定步长预先采样成规则时间网格,
    ///      每帧查表 + 插值,避开逐帧的关键帧区间查找与通用属性往返。
    ///   5. 蒙皮等后续处理仍走既有事件链路:组驱动完变换后通知一个关节节点,
    ///      由 FESkinSys 之类的系统自行标脏并刷新。
    /// </summary>
    class   FE_API  FEInstancedAnimGroup :public FEReference<uint32_t>
    {
    public:
        /// <summary>
        /// 通道掩码:标记该关节哪些变换通道由动画驱动
        /// </summary>
        enum ChannelMask
        {
            CM_Position =   1 << 0,
            CM_Rotation =   1 << 1,
            CM_Scale   =   1 << 2,
        };
    public:
        /// <summary>
        /// 一个关节的通道模板与重采样表
        /// </summary>
        struct  JointTemplate
        {
            FEAnimClip*          _clip       =   nullptr;    ///< 共享的只读剪辑
            uint8                _mask       =   0;          ///< 动画驱动的通道
            real                 _step       =   real(0);    ///< 重采样步长(秒)
            uint32               _count      =   0;          ///< 表内步数
            std::vector<float>   _table;                     ///< 每步 10 个 float: pos3, quat4(x,y,z,w), scale3
            real3                _basePos    =   real3(0);   ///< 未驱动通道的基底值
            quatf                _baseRot    =   quatf(1,0,0,0);
            float3               _baseScale  =   float3(1);
        };
        /// <summary>
        /// 一个剪辑(动画名)在全组上的通道集合
        /// </summary>
        struct  ClipGroup
        {
            String                      _name;
            std::vector<JointTemplate>  _joints;
            real                        _duration  =   real(0);
        };
        /// <summary>
        /// 一个实例的运行时状态
        /// </summary>
        struct  Instance
        {
            std::vector<Node>    _joints;       ///< 与 ClipGroup._joints 一一对应(拓扑序:父在前)
            std::vector<Node>    _meshNodes;    ///< 带蒙皮的 mesh 节点
            size_t                _clipIndex    =   0;
            real                  _time         =   real(0);
        };
    public:
        /// <summary>
        /// 构造
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        explicit FEInstancedAnimGroup(FEContext& ctx);
    public:
        /// <summary>
        /// 构建组:roots 为同构实例根节点(每个根下挂一套同名动画组件)
        /// </summary>
        /// <param name="roots">实例根节点列表</param>
        /// <param name="resampleHz">重采样频率(Hz),0 表示不建表(直接按关键帧采样)</param>
        /// <returns>构建是否成功</returns>
        bool    build(const Nodes& roots,const real& resampleHz = real(60));
        /// <summary>
        /// 每帧推进:推进各实例时间、查表采样、批量写回、按拓扑序刷新世界矩阵
        /// </summary>
        /// <param name="deltaTm">帧间隔(秒)</param>
        void    update(const real& deltaTm);
        /// <summary>
        /// 切换某实例使用的剪辑(保留该实例当前相位)
        /// </summary>
        /// <param name="instIndex">实例下标</param>
        /// <param name="clipIndex">剪辑下标</param>
        /// <returns>切换是否成功</returns>
        bool    setClip(size_t instIndex,size_t clipIndex);
        /// <summary>
        /// 设置某实例的起步相位(0~1),按剪辑时长换算成起始时间
        /// </summary>
        /// <param name="instIndex">实例下标</param>
        /// <param name="phase">相位(0~1)</param>
        void    setPhase(size_t instIndex,const real& phase);
        /// <summary>
        /// 设置某实例的起始时间(秒)
        /// </summary>
        /// <param name="instIndex">实例下标</param>
        /// <param name="tm">起始时间(秒)</param>
        void    setStartTime(size_t instIndex,const real& tm);
        /// <summary>
        /// 暂停/继续某实例(暂停时该实例时间不推进)
        /// </summary>
        /// <param name="instIndex">实例下标</param>
        /// <param name="bPause">true 暂停,false 继续</param>
        void    setPaused(size_t instIndex,bool bPause);
        /// <summary>
        /// 查询某实例是否处于暂停状态
        /// </summary>
        /// <param name="instIndex">实例下标</param>
        bool    isPaused(size_t instIndex) const
        {
            return  (instIndex < _paused.size()) ? _paused[instIndex] : false;
        }
    public:
        /// <summary>
        /// 剪辑数量
        /// </summary>
        size_t  clipCount() const
        {
            return  _clips.size();
        }
        /// <summary>
        /// 剪辑名称列表
        /// </summary>
        const   std::vector<String>&  clipNames() const
        {
            return  _clipNames;
        }
        /// <summary>
        /// 实例数量
        /// </summary>
        size_t  instanceCount() const
        {
            return  _instances.size();
        }
        /// <summary>
        /// 取某实例的状态
        /// </summary>
        /// <param name="index">实例下标</param>
        const   Instance&   instance(size_t index) const
        {
            return  _instances[index];
        }
    private:
        /// <summary>
        /// 为一个关节构建重采样表
        /// </summary>
        /// <param name="jt">关节模板</param>
        /// <param name="hz">重采样频率(Hz)</param>
        void    buildTable(JointTemplate& jt,const real& hz);
        /// <summary>
        /// 收集子树中带蒙皮组件的 mesh 节点
        /// </summary>
        /// <param name="node">子树根</param>
        /// <param name="out">输出节点列表</param>
        void    collectMeshNodes(const Node& node,std::vector<Node>& out) const;
    private:
        FEContext&              _ctx;
        std::vector<ClipGroup>  _clips;
        std::vector<String>     _clipNames;
        std::vector<Instance>   _instances;
        std::vector<bool>       _paused;
    };
}
