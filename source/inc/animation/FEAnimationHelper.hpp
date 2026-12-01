#pragma     once
#include    <functional>
#include    "../node/FENode.hpp"
#include    "../material/FEMaterialLibrary.hpp"
#include    "../FEPropertyIndex.hpp"
#include    "FEAnimation.hpp"
#include    "FEAnimClip.hpp"
#include    "FEKeyFrameTrack.hpp"
#include    "FEValueArrayObjects.hpp"
#include    "../FEEulerObject.hpp"


namespace   FE
{

    /// <summary>
    /// 动画编辑辅助工具:为节点创建动画、补建轨道、增删关键帧
    /// </summary>
    class   FEAnimationHelper :public FEComponent
    {
    public:
        /// <summary>
        /// 为节点创建动画对象(含clip),根据prop标志创建对应的轨道
        /// 轨道初始为空(无关键帧),由调用方后续填充
        /// </summary>
        /// <param name="_ctx">上下文</param>
        /// <param name="node">目标节点,动画将作为组件添加到该节点</param>
        /// <param name="prop">需要创建的轨道属性位掩码,默认位置+缩放+旋转</param>
        /// <returns>创建的动画对象</returns>
        static  Animation   createNodeAnimtion(FEContext& _ctx,NodeProperyBits prop = NP_Default)
        {
            auto    anim    =   new FEAnimation(_ctx);
            auto    clip    =   new FEAnimClip(_ctx);
            anim->setClip(clip);
            anim->setName("Animation");
            addDefaultTracks(clip, _ctx, prop);
            return  anim;
        }
        /// <summary>
        /// 向已存在的 clip 添加默认轨道(位置/缩放/旋转等),轨道初始为空(无关键帧)
        /// 用于动画 clip 没有任何 track 的场景
        /// </summary>
        /// <param name="clip">目标 clip</param>
        /// <param name="_ctx">上下文</param>
        /// <param name="prop">需要创建的轨道属性位掩码,默认位置+缩放+旋转</param>
        static  void    addDefaultTracks(AnimClip clip, FEContext& _ctx, NodeProperyBits prop = NP_Default)
        {
            if  (!clip)
                return;

            /// 创建共享的时间线(空),由各轨道引用
            /// 注意:track共享同一时间线对象时,FEPlayback::updateBatch 会做相同时间线优化
            /// 但编辑场景下,每条track独立时间线更直观,这里为每条track创建独立时间线
            auto    makeReal3Track = [&](PropIndex idx,const char* name)
            {
                KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx,idx);
                RealsObject     times   =   new FERealsObject(_ctx);
                Real3sObject    values  =   new FEReal3sObject(_ctx);
                track->setName(name);
                track->setTimeObject(times);
                track->setValueObject(values);
                clip->addTrack(track);
            };
            auto    makeRealTrack = [&](PropIndex idx,const char* name)
            {
                KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx,idx);
                RealsObject     times   =   new FERealsObject(_ctx);
                RealsObject     values  =   new FERealsObject(_ctx);
                track->setName(name);
                track->setTimeObject(times);
                track->setValueObject(values);
                clip->addTrack(track);
            };

            /// 位置轨道
            if (prop.hasFlag(NP_TRANSFORM_XYZ))
                makeReal3Track(PROP_TRANSFORM_XYZ,"Position");
            else
            {
                if (prop.hasFlag(NP_TRANSFORM_X))    makeRealTrack(PROP_TRANSFORM_X,"Position.X");
                if (prop.hasFlag(NP_TRANSFORM_Y))    makeRealTrack(PROP_TRANSFORM_Y,"Position.Y");
                if (prop.hasFlag(NP_TRANSFORM_Z))    makeRealTrack(PROP_TRANSFORM_Z,"Position.Z");
            }

            /// 缩放轨道
            if (prop.hasFlag(NP_SCALE_XYZ))
                makeReal3Track(PROP_SCALE_XYZ,"Scale");
            else
            {
                if (prop.hasFlag(NP_SCALE_X))    makeRealTrack(PROP_SCALE_X,"Scale.X");
                if (prop.hasFlag(NP_SCALE_Y))    makeRealTrack(PROP_SCALE_Y,"Scale.Y");
                if (prop.hasFlag(NP_SCALE_Z))    makeRealTrack(PROP_SCALE_Z,"Scale.Z");
            }

            /// 旋转轨道(欧拉角,单位角度)
            /// NP_ROTATE_XYZ 创建三条独立轨道(X/Y/Z),使用轴角方式
            if (prop.hasFlag(NP_ROTATE_XYZ))
            {
                makeReal3Track(PROP_ROTATE_XYZ,"Rotation.XYZ");
            }
            else
            {
                if (prop.hasFlag(NP_ROTATE_X))    makeRealTrack(PROP_ROTATE_X,"Rotation.X");
                if (prop.hasFlag(NP_ROTATE_Y))    makeRealTrack(PROP_ROTATE_Y,"Rotation.Y");
                if (prop.hasFlag(NP_ROTATE_Z))    makeRealTrack(PROP_ROTATE_Z,"Rotation.Z");
            }

            /// 四元数轨道(整旋转)
            if (prop.hasFlag(NP_QUAT))
            {
                KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx,PROP_QUAT);
                RealsObject     times   =   new FERealsObject(_ctx);
                QuatrsObject    values  =   new FEQuatrsObject(_ctx);
                track->setName("Rotation");
                track->setTimeObject(times);
                track->setValueObject(values);
                clip->addTrack(track);
            }

            /// 颜色轨道(RGBA, uint8x4)
            if (prop.hasFlag(NP_COLOR_RGB))
            {
                KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx,PROP_COLOR_RGB);
                RealsObject     times   =   new FERealsObject(_ctx);
                RgbaObject      values  =   new FEColorObject(_ctx);
                track->setName("Color");
                track->setTimeObject(times);
                track->setValueObject(values);
                clip->addTrack(track);
            }

            /// 透明度轨道(uint8)
            if (prop.hasFlag(NP_COLOR_ALPHA))
            {
                KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx,PROP_COLOR_ALPHA);
                RealsObject     times   =   new FERealsObject(_ctx);
                AlphaObject     values  =   new FEAlphaObject(_ctx);
                track->setName("Alpha");
                track->setTimeObject(times);
                track->setValueObject(values);
                clip->addTrack(track);
            }

            /// 可见性轨道(bool -> uint8)
            if (prop.hasFlag(NP_VISIBLE))
            {
                KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx,PROP_VISIBLE);
                RealsObject     times   =   new FERealsObject(_ctx);
                BoolsObject     values  =   new FEBoolsObject(_ctx);
                track->setName("Visible");
                track->setTimeObject(times);
                track->setValueObject(values);
                clip->addTrack(track);
            }
        }
        /// <summary>
        /// 确保 clip 中存在覆盖 propBits 的变换轨道,缺失时补建
        /// (clip 只有位置轨道时,拖动旋转打帧也能落帧)
        /// 同组已有整组轨道则跳过;同组已有部分轴轨道时只补缺失的轴;
        /// 同组没有任何轨道时补一条整组轨道
        /// </summary>
        /// <param name="clip">目标 clip</param>
        /// <param name="_ctx">上下文</param>
        /// <param name="propBits">需要覆盖的属性位</param>
        static  void    ensureTracks(AnimClip clip, FEContext& _ctx, NodeProperyBits propBits)
        {
            if (!clip)
                return;
            /// <summary>
            /// 一个变换分组:整组位/整组属性 + 三个轴位/轴属性
            /// </summary>
            struct  Group
            {
                /// <summary>
                /// 整组属性位
                /// </summary>
                NodeProperyBit  _groupBit;
                /// <summary>
                /// 三个轴属性位
                /// </summary>
                NodeProperyBit  _axisBits[3];
                /// <summary>
                /// 整组属性索引
                /// </summary>
                PropIndex       _groupProp;
                /// <summary>
                /// 三个轴属性索引
                /// </summary>
                PropIndex       _axisProps[3];
            };
            /// 每个分组:整组位/轴位 + 整组属性/轴属性
            static  const   Group   kGroups[3]  =
            {
                {   NP_TRANSFORM_XYZ,{   NP_TRANSFORM_X,NP_TRANSFORM_Y,NP_TRANSFORM_Z   },
                    PROP_TRANSFORM_XYZ,{   PROP_TRANSFORM_X,PROP_TRANSFORM_Y,PROP_TRANSFORM_Z   } },
                {   NP_SCALE_XYZ,{   NP_SCALE_X,NP_SCALE_Y,NP_SCALE_Z   },
                    PROP_SCALE_XYZ,{   PROP_SCALE_X,PROP_SCALE_Y,PROP_SCALE_Z   } },
                {   NP_ROTATE_XYZ,{   NP_ROTATE_X,NP_ROTATE_Y,NP_ROTATE_Z   },
                    PROP_ROTATE_XYZ,{   PROP_ROTATE_X,PROP_ROTATE_Y,PROP_ROTATE_Z   } },
            };
            /// 判断 clip 中是否已存在该属性索引的轨道
            auto    hasTrack    =   [&](PropIndex prop) -> bool
            {
                for (auto& track : clip->tracks())
                {
                    if (track && track->propertyIndex() == prop)
                        return  true;
                }
                return  false;
            };
            for (auto& group : kGroups)
            {
                bool    requested       =   propBits.hasFlag(group._groupBit);
                bool    axisRequested[3]=   {   false,false,false   };
                for (int i = 0; i < 3; ++i)
                {
                    if (propBits.hasFlag(group._axisBits[i]))
                    {
                        requested       =   true;
                        axisRequested[i]=   true;
                    }
                }
                if (!requested)
                    continue;
                /// 整组轨道已存在,全部通道都被覆盖
                if (hasTrack(group._groupProp))
                    continue;
                /// 四元数轨道同样覆盖整个旋转,避免重复写入旋转
                if (group._groupBit == NP_ROTATE_XYZ && hasTrack(PROP_QUAT))
                    continue;
                bool    hasAxis =   false;
                for (int i = 0; i < 3; ++i)
                    hasAxis =   hasAxis || hasTrack(group._axisProps[i]);
                /// 同组没有任何轨道:补一条整组轨道
                if (!hasAxis)
                {
                    addDefaultTracks(clip,_ctx,NodeProperyBits(group._groupBit));
                    continue;
                }
                /// 同组已有部分轴轨道:只补缺失的轴
                for (int i = 0; i < 3; ++i)
                {
                    if (axisRequested[i] && !hasTrack(group._axisProps[i]))
                        addDefaultTracks(clip,_ctx,NodeProperyBits(group._axisBits[i]));
                }
            }
        }
        /// <summary>
        /// 动画中添加关键帧数据,time 时间，如果时间点存在,返回失败,propBits 指定哪些属性轨道需要添加关键帧
        /// 动画数据来自node,如果anim 如果没有对应的属性track，即使 propBits 指定，也不需要添加
        /// 如果anim:clip 中没有 track,则返回false
        /// </summary>
        /// <param name="anim">目标动画对象</param>
        /// <param name="time">关键帧时间点(时间线时间)</param>
        /// <param name="node">节点对象,数据提供者</param>
        /// <param name="propBits">需要打帧的属性位掩码,默认全部</param>
        /// <returns>true 表示有轨道新增了关键帧</returns>
        static  bool        addNodeKeyFrame(Animation anim,real time,Node node,NodeProperyBits propBits = 0xFFFFFFFF)
        {
            if (anim == nullptr || node == nullptr)
                return  false;
            auto    clip    =   anim->clip();
            if (clip == nullptr || clip->tracks().empty())
                return  false;
            /// <summary>
            /// 时间线时间转内部时间
            /// </summary>
            real    internalTime    =   time - anim->offset();

            /// <summary>
            /// 取当前显示姿态:一律读 owner(节点的本地通道值)。
            /// 编辑只写 owner,动画本地副本仅用于采样与回放,可能落后于一次尚未采样的编辑;
            /// 关键帧记录本地通道值,不能用 globalTransform 分解,否则父子层级会重复叠加父变换
            /// </summary>
            real3   pos         =   node->localTranslation();
            real3   scale       =   node->localScaling();
            quatr   rot         =   node->localRotation();

            /// 读节点的累计欧拉角账本(度,可超过 ±180°、可多圈),而不是从四元数换算:
            /// 四元数只表示朝向,换算结果固定在 ±180°,打帧会把圈数丢掉
            real3   eulerDeg    =   node->localEuler();

            /// 颜色/透明度/可见性
            auto    nodeColor   =   node->color();
            uint8x4 colorVal    =   nodeColor.value();
            uint8   alphaVal    =   colorVal.w;
            uint8   visibleVal  =   node->flags().hasFlag(FLAG_VISIBLE) ? 1 : 0;

            /// 将属性索引映射到位标记,判断是否需要处理该轨道
            auto    propToBit = [](PropIndex idx) -> uint32
            {
                switch (idx)
                {
                case    PROP_TRANSFORM_X:    return  NP_TRANSFORM_X;
                case    PROP_TRANSFORM_Y:    return  NP_TRANSFORM_Y;
                case    PROP_TRANSFORM_Z:    return  NP_TRANSFORM_Z;
                case    PROP_TRANSFORM_XYZ:  return  NP_TRANSFORM_XYZ;
                case    PROP_SCALE_X:        return  NP_SCALE_X;
                case    PROP_SCALE_Y:        return  NP_SCALE_Y;
                case    PROP_SCALE_Z:        return  NP_SCALE_Z;
                case    PROP_SCALE_XYZ:      return  NP_SCALE_XYZ;
                case    PROP_ROTATE_X:       return  NP_ROTATE_X;
                case    PROP_ROTATE_Y:       return  NP_ROTATE_Y;
                case    PROP_ROTATE_Z:       return  NP_ROTATE_Z;
                case    PROP_ROTATE_XYZ:     return  NP_ROTATE_XYZ;
                case    PROP_QUAT:           return  NP_QUAT;
                case    PROP_COLOR_RGB:      return  NP_COLOR_RGB;
                case    PROP_COLOR_ALPHA:    return  NP_COLOR_ALPHA;
                case    PROP_VISIBLE:        return  NP_VISIBLE;
                default:                     return  0;
                }
            };

            /// <summary>
            /// 标记是否有轨道已存在该时间点(用于决定返回值)
            /// </summary>
            bool    bTimeExisted    =   false;

            for (auto track : clip->tracks())
            {
                PropIndex   propIdx =   track->propertyIndex();
                uint32      bit     =   propToBit(propIdx);
                /// 该属性不在 propBits 中,跳过
                if (bit == 0 || !propBits.hasFlag((NodeProperyBit)bit))
                    continue;

                /// 时间点已存在,跳过该轨道并标记
                if (track->_times)
                {
                    auto&   times   =   track->_times->values();
                    if (std::find(times.begin(),times.end(),internalTime) != times.end())
                    {
                        bTimeExisted    =   true;
                        continue;
                    }
                }

                /// 确保时间对象存在
                if (!track->_times)
                    track->setTimeObject(RealsObject(new FERealsObject(node->ctx())));

                /// 先检查值类型是否匹配,不匹配则跳过(避免 times/values 尺寸不一致)
                auto    valIdx  =   track->_values.index();
                bool    bTypeMatch  =   false;
                switch (propIdx)
                {
                case    PROP_TRANSFORM_X:
                case    PROP_TRANSFORM_Y:
                case    PROP_TRANSFORM_Z:
                case    PROP_SCALE_X:
                case    PROP_SCALE_Y:
                case    PROP_SCALE_Z:
                case    PROP_ROTATE_X:
                case    PROP_ROTATE_Y:
                case    PROP_ROTATE_Z:
                    bTypeMatch  =   (valIdx == 1);  break;
                case    PROP_TRANSFORM_XYZ:
                case    PROP_SCALE_XYZ:
                case    PROP_ROTATE_XYZ:
                    bTypeMatch  =   (valIdx == 3);  break;
                case    PROP_QUAT:
                    bTypeMatch  =   (valIdx == 5);  break;
                case    PROP_COLOR_RGB:
                    bTypeMatch  =   (valIdx == 12); break;
                case    PROP_COLOR_ALPHA:
                    bTypeMatch  =   (valIdx == 13); break;
                case    PROP_VISIBLE:
                    bTypeMatch  =   (valIdx == 11); break;
                default:    break;
                }
                if  (!bTypeMatch)
                    continue;

                track->_times->values().push_back(internalTime);

                /// 根据属性索引写入对应的值
                switch (propIdx)
                {
                case    PROP_TRANSFORM_X:
                    if (valIdx == 1) std::get<1>(track->_values)->values().push_back(pos.x);
                    break;
                case    PROP_TRANSFORM_Y:
                    if (valIdx == 1) std::get<1>(track->_values)->values().push_back(pos.y);
                    break;
                case    PROP_TRANSFORM_Z:
                    if (valIdx == 1) std::get<1>(track->_values)->values().push_back(pos.z);
                    break;
                case    PROP_TRANSFORM_XYZ:
                    if (valIdx == 3) std::get<3>(track->_values)->values().push_back(pos);
                    break;
                case    PROP_SCALE_X:
                    if (valIdx == 1) std::get<1>(track->_values)->values().push_back(scale.x);
                    break;
                case    PROP_SCALE_Y:
                    if (valIdx == 1) std::get<1>(track->_values)->values().push_back(scale.y);
                    break;
                case    PROP_SCALE_Z:
                    if (valIdx == 1) std::get<1>(track->_values)->values().push_back(scale.z);
                    break;
                case    PROP_SCALE_XYZ:
                    if (valIdx == 3) std::get<3>(track->_values)->values().push_back(scale);
                    break;
                case    PROP_ROTATE_X:
                    if (valIdx == 1) std::get<1>(track->_values)->values().push_back(eulerDeg.x);
                    break;
                case    PROP_ROTATE_Y:
                    if (valIdx == 1) std::get<1>(track->_values)->values().push_back(eulerDeg.y);
                    break;
                case    PROP_ROTATE_Z:
                    if (valIdx == 1) std::get<1>(track->_values)->values().push_back(eulerDeg.z);
                    break;
                case    PROP_ROTATE_XYZ:
                    if (valIdx == 3) std::get<3>(track->_values)->values().push_back(eulerDeg);
                    break;
                case    PROP_QUAT:
                    if (valIdx == 5) std::get<5>(track->_values)->values().push_back(rot);
                    break;
                case    PROP_COLOR_RGB:
                    if (valIdx == 12) std::get<12>(track->_values)->values().push_back(colorVal);
                    break;
                case    PROP_COLOR_ALPHA:
                    if (valIdx == 13) std::get<13>(track->_values)->values().push_back(alphaVal);
                    break;
                case    PROP_VISIBLE:
                    if (valIdx == 11) std::get<11>(track->_values)->values().push_back(visibleVal);
                    break;
                default:
                    break;
                }

                track->sortKeyFames();
                track->flags().addFlag(FEKeyFrameTrack::TrackChanged);
            }
            /// 有轨道已存在该时间点 -> 返回失败,由调用方决定是否 update
            return  !bTimeExisted;
        }
        /// <summary>
        /// 移除指定时间点的关键帧
        /// 遍历anim的所有track,移除时间等于time的关键帧数据
        /// </summary>
        /// <param name="anim">动画对象</param>
        /// <param name="time">关键帧时间</param>
        /// <returns>是否有任意track移除了关键帧</returns>
        static  bool        removeNodeKeyFrame(Animation anim,real time)
        {
            if (anim == nullptr)
                return  false;
            auto    clip    =   anim->clip();
            if (clip == nullptr)
                return  false;
            /// <summary>
            /// 时间线时间转内部时间
            /// </summary>
            real    internalTime    =   time - anim->offset();

            bool    bRemoved    =   false;
            for (auto track : clip->tracks())
            {
                if (!track->_times)
                    continue;
                auto&   times   =   track->_times->values();
                auto    itr     =   std::find(times.begin(),times.end(),internalTime);
                if (itr == times.end())
                    continue;
                size_t  idx =   (size_t)std::distance(times.begin(),itr);

                /// 同步移除 times 和 values 中对应索引的元素
                times.erase(times.begin() + idx);
                auto    valIdx  =   track->_values.index();
                switch (valIdx)
                {
                case 1:     std::get<1>(track->_values)->values().erase(std::get<1>(track->_values)->values().begin() + idx);    break;
                case 2:     std::get<2>(track->_values)->values().erase(std::get<2>(track->_values)->values().begin() + idx);    break;
                case 3:     std::get<3>(track->_values)->values().erase(std::get<3>(track->_values)->values().begin() + idx);    break;
                case 4:     std::get<4>(track->_values)->values().erase(std::get<4>(track->_values)->values().begin() + idx);    break;
                case 5:     std::get<5>(track->_values)->values().erase(std::get<5>(track->_values)->values().begin() + idx);    break;
                case 6:     std::get<6>(track->_values)->values().erase(std::get<6>(track->_values)->values().begin() + idx);    break;
                case 7:     std::get<7>(track->_values)->values().erase(std::get<7>(track->_values)->values().begin() + idx);    break;
                case 8:     std::get<8>(track->_values)->values().erase(std::get<8>(track->_values)->values().begin() + idx);    break;
                case 9:     std::get<9>(track->_values)->values().erase(std::get<9>(track->_values)->values().begin() + idx);    break;
                case 10:    std::get<10>(track->_values)->values().erase(std::get<10>(track->_values)->values().begin() + idx);  break;
                case 11:    std::get<11>(track->_values)->values().erase(std::get<11>(track->_values)->values().begin() + idx);  break;
                case 12:    std::get<12>(track->_values)->values().erase(std::get<12>(track->_values)->values().begin() + idx);  break;
                case 13:    std::get<13>(track->_values)->values().erase(std::get<13>(track->_values)->values().begin() + idx);  break;
                default:    break;
                }
                track->flags().addFlag(FEKeyFrameTrack::TrackChanged);
                bRemoved    =   true;
            }
            return  bRemoved;
        }
        /// <summary>
        /// 更新指定时间点的关键帧数据,数据来自node
        /// 如果该时间点不存在,返回false;存在则用node当前属性覆盖
        /// propBits 指定哪些属性轨道需要更新
        /// </summary>
        /// <param name="anim">动画对象</param>
        /// <param name="time">关键帧时间</param>
        /// <param name="node">节点对象,数据提供者</param>
        /// <param name="propBits">需要更新的属性位掩码,默认全部</param>
        /// <returns>是否有任意track更新了关键帧</returns>
        static  bool        updateNodeKeyFrame(Animation anim,real time,Node node,NodeProperyBits propBits = 0xFFFFFFFF)
        {
            if (anim == nullptr || node == nullptr)
                return  false;
            auto    clip    =   anim->clip();
            if (clip == nullptr || clip->tracks().empty())
                return  false;
            /// <summary>
            /// 时间线时间转内部时间
            /// </summary>
            real    internalTime    =   time - anim->offset();

            /// <summary>
            /// 取当前显示姿态:一律读 owner(节点本地通道值);编辑只写 owner,
            /// 动画本地副本可能落后于一次尚未采样的编辑
            /// </summary>
            real3   pos         =   node->localTranslation();
            real3   scale       =   node->localScaling();
            quatr   rot         =   node->localRotation();
            /// 读节点的累计欧拉角账本(度),保留圈数;不要用 quatToEuler 换算
            real3   eulerDeg    =   node->localEuler();

            /// 颜色/透明度/可见性
            auto    nodeColor   =   node->color();
            uint8x4 colorVal    =   nodeColor.value();
            uint8   alphaVal    =   colorVal.w;
            uint8   visibleVal  =   node->flags().hasFlag(FLAG_VISIBLE) ? 1 : 0;

            /// 属性索引到位标记映射
            auto    propToBit = [](PropIndex idx) -> uint32
            {
                switch (idx)
                {
                case    PROP_TRANSFORM_X:    return  NP_TRANSFORM_X;
                case    PROP_TRANSFORM_Y:    return  NP_TRANSFORM_Y;
                case    PROP_TRANSFORM_Z:    return  NP_TRANSFORM_Z;
                case    PROP_TRANSFORM_XYZ:  return  NP_TRANSFORM_XYZ;
                case    PROP_SCALE_X:        return  NP_SCALE_X;
                case    PROP_SCALE_Y:        return  NP_SCALE_Y;
                case    PROP_SCALE_Z:        return  NP_SCALE_Z;
                case    PROP_SCALE_XYZ:      return  NP_SCALE_XYZ;
                case    PROP_ROTATE_X:       return  NP_ROTATE_X;
                case    PROP_ROTATE_Y:       return  NP_ROTATE_Y;
                case    PROP_ROTATE_Z:       return  NP_ROTATE_Z;
                case    PROP_ROTATE_XYZ:     return  NP_ROTATE_XYZ;
                case    PROP_QUAT:           return  NP_QUAT;
                case    PROP_COLOR_RGB:      return  NP_COLOR_RGB;
                case    PROP_COLOR_ALPHA:    return  NP_COLOR_ALPHA;
                case    PROP_VISIBLE:        return  NP_VISIBLE;
                default:                     return  0;
                }
            };

            bool    bUpdated    =   false;
            for (auto track : clip->tracks())
            {
                PropIndex   propIdx =   track->propertyIndex();
                uint32      bit     =   propToBit(propIdx);
                if (bit == 0 || !propBits.hasFlag((NodeProperyBit)bit))
                    continue;

                /// 查找时间点,不存在则跳过
                if (!track->_times)
                    continue;
                auto&   times   =   track->_times->values();
                auto    itr     =   std::find(times.begin(),times.end(),internalTime);
                if (itr == times.end())
                    continue;
                size_t  idx =   (size_t)std::distance(times.begin(),itr);

                /// 用 node 当前属性值覆盖该索引处的值
                auto    valIdx  =   track->_values.index();
                switch (propIdx)
                {
                case    PROP_TRANSFORM_X:
                    if (valIdx == 1) std::get<1>(track->_values)->values()[idx] = pos.x;
                    break;
                case    PROP_TRANSFORM_Y:
                    if (valIdx == 1) std::get<1>(track->_values)->values()[idx] = pos.y;
                    break;
                case    PROP_TRANSFORM_Z:
                    if (valIdx == 1) std::get<1>(track->_values)->values()[idx] = pos.z;
                    break;
                case    PROP_TRANSFORM_XYZ:
                    if (valIdx == 3) std::get<3>(track->_values)->values()[idx] = pos;
                    break;
                case    PROP_SCALE_X:
                    if (valIdx == 1) std::get<1>(track->_values)->values()[idx] = scale.x;
                    break;
                case    PROP_SCALE_Y:
                    if (valIdx == 1) std::get<1>(track->_values)->values()[idx] = scale.y;
                    break;
                case    PROP_SCALE_Z:
                    if (valIdx == 1) std::get<1>(track->_values)->values()[idx] = scale.z;
                    break;
                case    PROP_SCALE_XYZ:
                    if (valIdx == 3) std::get<3>(track->_values)->values()[idx] = scale;
                    break;
                case    PROP_ROTATE_X:
                    if (valIdx == 1) std::get<1>(track->_values)->values()[idx] = eulerDeg.x;
                    break;
                case    PROP_ROTATE_Y:
                    if (valIdx == 1) std::get<1>(track->_values)->values()[idx] = eulerDeg.y;
                    break;
                case    PROP_ROTATE_Z:
                    if (valIdx == 1) std::get<1>(track->_values)->values()[idx] = eulerDeg.z;
                    break;
                case    PROP_ROTATE_XYZ:
                    if (valIdx == 3) std::get<3>(track->_values)->values()[idx] = eulerDeg;
                    break;
                case    PROP_QUAT:
                    if (valIdx == 5) std::get<5>(track->_values)->values()[idx] = rot;
                    break;
                case    PROP_COLOR_RGB:
                    if (valIdx == 12) std::get<12>(track->_values)->values()[idx] = colorVal;
                    break;
                case    PROP_COLOR_ALPHA:
                    if (valIdx == 13) std::get<13>(track->_values)->values()[idx] = alphaVal;
                    break;
                case    PROP_VISIBLE:
                    if (valIdx == 11) std::get<11>(track->_values)->values()[idx] = visibleVal;
                    break;
                default:
                    break;
                }

                track->flags().addFlag(FEKeyFrameTrack::TrackChanged);
                bUpdated    =   true;
            }
            return  bUpdated;
        }
    };
}
