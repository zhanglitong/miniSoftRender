
#include    "../../inc/animation/FEInstancedAnimGroup.hpp"
#include    <cmath>

namespace   FE
{
    namespace
    {
        /// 一个动画组件及其宿主节点
        struct  AnimBind
        {
            Node        _node;
            Animation   _anim;
        };
        /// 递归收集子树上的动画组件,按剪辑名分组。
        /// DFS 前序遍历:父节点先于子节点,天然满足"父关节先刷新"的拓扑序
        void    collectAnimBinds(const Node& node,std::map<String,std::vector<AnimBind>>& out)
        {
            if (node == nullptr)
                return;
            for (Component com : node->components())
            {
                /// 必须用 cast(dynamic_cast):as() 是不做检查的直接转换,
                /// 同节点上的蒙皮组件会被误当成动画组件
                Animation   anim   =   (com != nullptr) ? com->cast<FEAnimation>() : nullptr;
                if (anim == nullptr || anim->clip() == nullptr)
                    continue;
                out[anim->name()].push_back(AnimBind{node,anim});
            }
            for (auto& child : node->children())
                collectAnimBinds(child,out);
        }
        /// 四元数线性插值(同半球校正后归一化)
        quatf   nlerpQuat(const quatf& a,const quatf& b,float t)
        {
            float   d   =   a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
            float   s   =   (d < 0.0f) ? -t : t;
            quatf   r(a.w + (b.w - a.w) * s,a.x + (b.x - a.x) * s,
                      a.y + (b.y - a.y) * s,a.z + (b.z - a.z) * s);
            float   len =   std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
            if (len > 1.0e-6f)
            {
                float   inv =   1.0f / len;
                r.x *= inv; r.y *= inv; r.z *= inv; r.w *= inv;
            }
            return  r;
        }
    }

    FEInstancedAnimGroup::FEInstancedAnimGroup(FEContext& ctx)
        :_ctx(ctx)
    {}

    void    FEInstancedAnimGroup::buildTable(JointTemplate& jt,const real& hz)
    {
        FEAnimClip*    clip =   jt._clip;
        if (clip == nullptr)
            return;
        const   real2   rng =   clip->range();
        const   real    dur =   rng.y - rng.x;
        if (dur <= real(0) || hz <= real(0))
        {
            jt._step   =   real(0);
            jt._count  =   1;
        }
        else
        {
            jt._step   =   real(1) / hz;
            jt._count  =   uint32(std::ceil(double(dur / jt._step))) + 1;
        }
        jt._table.assign(size_t(jt._count) * 10,0.0f);
        TrackResults     results;
        for (uint32 k = 0;k < jt._count;++k)
        {
            const   real    tm  =   (jt._count <= 1) ? rng.x : (rng.x + real(k) * jt._step);
            clip->update(tm,results);
            float*  dst =   &jt._table[size_t(k) * 10];
            /// 先填基底值:未被动画驱动的通道保持节点初始变换
            dst[0] =   float(jt._basePos.x);
            dst[1] =   float(jt._basePos.y);
            dst[2] =   float(jt._basePos.z);
            dst[3] =   jt._baseRot.x;
            dst[4] =   jt._baseRot.y;
            dst[5] =   jt._baseRot.z;
            dst[6] =   jt._baseRot.w;
            dst[7] =   float(jt._baseScale.x);
            dst[8] =   float(jt._baseScale.y);
            dst[9] =   float(jt._baseScale.z);
            for (auto& res : results)
            {
                if (!res._valid)
                    continue;
                const   KFValue& val =   res._value;
                /// 值类型由值数组决定(标量/向量/四元数都可能),
                /// 这里按实际类型兼容取值,类型不符只跳过该通道
                switch (res._prop)
                {
                case PROP_TRANSFORM_X:
                    if (const real* p = std::get_if<real>(&val))
                    {
                        dst[0] =   float(*p);
                        jt._mask |= CM_Position;
                    }
                    else if (const real3* p = std::get_if<real3>(&val))
                    {
                        dst[0] =   float(p->x);
                        dst[1] =   float(p->y);
                        dst[2] =   float(p->z);
                        jt._mask |= CM_Position;
                    }
                    break;
                case PROP_TRANSFORM_Y:
                    if (const real* p = std::get_if<real>(&val))
                    {
                        dst[1] =   float(*p);
                        jt._mask |= CM_Position;
                    }
                    break;
                case PROP_TRANSFORM_Z:
                    if (const real* p = std::get_if<real>(&val))
                    {
                        dst[2] =   float(*p);
                        jt._mask |= CM_Position;
                    }
                    break;
                case PROP_TRANSFORM_XYZ:
                    if (const real3* p = std::get_if<real3>(&val))
                    {
                        dst[0] =   float(p->x);
                        dst[1] =   float(p->y);
                        dst[2] =   float(p->z);
                        jt._mask |= CM_Position;
                    }
                    break;
                case PROP_SCALE_X:
                    if (const real* p = std::get_if<real>(&val))
                    {
                        dst[7] =   float(*p);
                        jt._mask |= CM_Scale;
                    }
                    break;
                case PROP_SCALE_Y:
                    if (const real* p = std::get_if<real>(&val))
                    {
                        dst[8] =   float(*p);
                        jt._mask |= CM_Scale;
                    }
                    break;
                case PROP_SCALE_Z:
                    if (const real* p = std::get_if<real>(&val))
                    {
                        dst[9] =   float(*p);
                        jt._mask |= CM_Scale;
                    }
                    break;
                case PROP_SCALE_XYZ:
                    if (const float3* p = std::get_if<float3>(&val))
                    {
                        dst[7] =   p->x;
                        dst[8] =   p->y;
                        dst[9] =   p->z;
                        jt._mask |= CM_Scale;
                    }
                    break;
                case PROP_QUAT:
                    {
                        quatf   q;
                        bool    ok  =   false;
                        if (const quatf* p = std::get_if<quatf>(&val))
                        {
                            q   =   *p;
                            ok  =   true;
                        }
                        else if (const quatr* p = std::get_if<quatr>(&val))
                        {
                            q   =   quatf(*p);
                            ok  =   true;
                        }
                        if (ok)
                        {
                            dst[3] =   q.x;
                            dst[4] =   q.y;
                            dst[5] =   q.z;
                            dst[6] =   q.w;
                            jt._mask |= CM_Rotation;
                        }
                    }
                    break;
                case PROP_ROTATE_XYZ:
                    if (const float3* p = std::get_if<float3>(&val))
                    {
                        quatf   q   =   quatf(glm::radians(*p));
                        dst[3] =   q.x;
                        dst[4] =   q.y;
                        dst[5] =   q.z;
                        dst[6] =   q.w;
                        jt._mask |= CM_Rotation;
                    }
                    break;
                default:
                    break;
                }
            }
        }
    }

    void    FEInstancedAnimGroup::collectMeshNodes(const Node& node,std::vector<Node>& out) const
    {
        if (node == nullptr)
            return;
        bool    hasSkin   =   false;
        for (FESkin* skin : node->objects<FESkin>())
        {
            if (skin != nullptr && skin->data() != nullptr)
            {
                hasSkin    =   true;
                break;
            }
        }
        if (hasSkin)
            out.push_back(node);
        for (auto& child : node->children())
            collectMeshNodes(child,out);
    }

    bool    FEInstancedAnimGroup::build(const Nodes& roots,const real& resampleHz)
    {
        if (roots.empty())
            return  false;
        /// 第一个实例提供模板:动画组件按剪辑名分组,组内顺序为 DFS 前序(父在前)
        std::map<String,std::vector<AnimBind>>    groups;
        collectAnimBinds(roots.front(),groups);
        if (groups.empty())
            return  false;

        _clips.clear();
        _clipNames.clear();
        for (auto& kv : groups)
        {
            ClipGroup cg;
            cg._name   =   kv.first;
            cg._joints.reserve(kv.second.size());
            for (auto& bind : kv.second)
            {
                JointTemplate jt;
                jt._clip       =   bind._anim->clip().get();
                FENode*    node    =   const_cast<FENode*>(bind._node.get());
                jt._basePos    =   node->transform().position();
                jt._baseRot    =   node->transform().rotation();
                jt._baseScale  =   node->transform().scale();
                buildTable(jt,resampleHz);
                cg._joints.push_back(std::move(jt));
            }
            /// 剪辑时长取各关节表的最大值:循环回绕以最长者为准
            real    dur =   real(0);
            for (auto& jt : cg._joints)
            {
                const   real    span    =   (jt._count > 0 && jt._step > real(0))
                                            ? real(jt._count - 1) * jt._step
                                            : real(0);
                dur =   (std::max)(dur,span);
            }
            cg._duration    =   dur;
            _clipNames.push_back(kv.first);
            _clips.push_back(std::move(cg));
        }

        _instances.clear();
        _paused.clear();
        for (auto& root : roots)
        {
            std::map<String,std::vector<AnimBind>>    gs;
            collectAnimBinds(root,gs);
            Instance inst;
            inst._clipIndex    =   0;
            const   ClipGroup& cg  =   _clips.front();
            const   auto&      list=   gs[cg._name];
            inst._joints.reserve((std::min)(list.size(),cg._joints.size()));
            for (size_t i = 0;i < list.size() && i < cg._joints.size();++i)
                inst._joints.push_back(list[i]._node);
            collectMeshNodes(root,inst._meshNodes);
            _instances.push_back(std::move(inst));
            _paused.push_back(false);
        }
        return  true;
    }

    void    FEInstancedAnimGroup::update(const real& deltaTm)
    {
        for (size_t i = 0;i < _instances.size();++i)
        {
            if (i < _paused.size() && _paused[i])
                continue;
            Instance&         inst =   _instances[i];
            if (inst._clipIndex >= _clips.size())
                continue;
            const   ClipGroup& cg  =   _clips[inst._clipIndex];
            if (cg._joints.empty() || inst._joints.empty())
                continue;
            /// 每实例独立时间线:推进并按剪辑时长回绕
            inst._time +=  deltaTm;
            if (cg._duration > real(0))
            {
                while (inst._time >= cg._duration)
                    inst._time -=  cg._duration;
                if (inst._time < real(0))
                    inst._time =   real(0);
            }
            const   real    tm  =   inst._time;
            /// 采样 + 批量写回
            for (size_t j = 0;j < cg._joints.size() && j < inst._joints.size();++j)
            {
                const   JointTemplate& jt =   cg._joints[j];
                FENode*    node    =   const_cast<FENode*>(inst._joints[j].get());
                if (node == nullptr || jt._count == 0)
                    continue;
                float   f       =   (jt._step > real(0)) ? float(tm / jt._step) : 0.0f;
                uint32  i0      =   uint32(std::floor(double(f)));
                if (i0 >= jt._count)
                    i0      =   jt._count - 1;
                const   uint32  i1  =   (i0 + 1 < jt._count) ? (i0 + 1) : i0;
                float   frac    =   f - float(i0);
                if (frac < 0.0f)
                    frac    =   0.0f;
                if (frac > 1.0f)
                    frac    =   1.0f;
                const   float*  a   =   &jt._table[size_t(i0) * 10];
                const   float*  b   =   &jt._table[size_t(i1) * 10];
                const   float   u   =   float(frac);
                const   real3   pos(   real(a[0] + (b[0] - a[0]) * u),
                                     real(a[1] + (b[1] - a[1]) * u),
                                     real(a[2] + (b[2] - a[2]) * u));
                const   float3  scl(   float(a[7] + (b[7] - a[7]) * u),
                                     float(a[8] + (b[8] - a[8]) * u),
                                     float(a[9] + (b[9] - a[9]) * u));
                const   quatf   rot    =   nlerpQuat(quatf(a[6],a[3],a[4],a[5]),
                                                     quatf(b[6],b[3],b[4],b[5]),u);
                node->setLocalTRS(pos,rot,scl);
            }
            /// 拓扑序刷新世界矩阵:关节列表已是 DFS 前序,父关节先算
            for (auto& node : inst._joints)
            {
                if (node != nullptr)
                    const_cast<FENode*>(node.get())->updateGlobalFromParent();
            }
            /// 通知蒙皮等下游系统:关节节点在事件索引内,一次通知即可标脏整副骨架
            if (inst._joints.front() != nullptr)
                _ctx.nodeTree().eventsChangedNode().fireNotify(const_cast<FENode*>(inst._joints.front().get()),this,false);
        }
    }

    bool    FEInstancedAnimGroup::setClip(size_t instIndex,size_t clipIndex)
    {
        if (instIndex >= _instances.size() || clipIndex >= _clips.size())
            return  false;
        Instance& inst =   _instances[instIndex];
        const   real    phase   =   (_clips[inst._clipIndex]._duration > real(0))
                                        ? (inst._time / _clips[inst._clipIndex]._duration)
                                        : real(0);
        inst._clipIndex    =   clipIndex;
        const   real    dur =   _clips[clipIndex]._duration;
        inst._time         =   dur * phase;
        return  true;
    }

    void    FEInstancedAnimGroup::setPhase(size_t instIndex,const real& phase)
    {
        if (instIndex >= _instances.size())
            return;
        Instance&         inst =   _instances[instIndex];
        if (inst._clipIndex >= _clips.size())
            return;
        const   real    dur =   _clips[inst._clipIndex]._duration;
        inst._time         =   dur * phase;
    }

    void    FEInstancedAnimGroup::setStartTime(size_t instIndex,const real& tm)
    {
        if (instIndex >= _instances.size())
            return;
        _instances[instIndex]._time    =   tm;
    }

    void    FEInstancedAnimGroup::setPaused(size_t instIndex,bool bPause)
    {
        if (instIndex >= _paused.size())
            return;
        _paused[instIndex]    =   bPause;
    }
}
