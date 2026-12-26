#include    "../../inc/node/FESkinRuntime.hpp"

namespace   FE
{
    void    FESkinRuntime::prepare(FESkinData& data)
    {
        const   size_t  count   =   data.jointCount();
        /// 只认外部脏标记:未标脏说明关节姿态未变,直接复用上次快照
        if (count == 0 || !data.isDirty())
            return;

        _jointWorlds.resize(count);
        const   Bones&  bones   =   data.bones();
        for (size_t i = 0;i < count;++i)
        {
            const   FENode* joint   =   bones[i].node.get();
            _jointWorlds[i] =   (joint == nullptr) ? mat4(1.0) : mat4(joint->globalTransform());
        }
        _jointWorldDirty    =   true;
        ++_jointInputStamp;
        /// 消费即清:本次快照已覆盖脏标记所指的变化;
        /// 下一帧若无人再标脏(暂停/静止骨架),快照与版本号都不变,蒙皮可整体跳过
        data.clearDirty();
    }

    bool    FESkinRuntime::prepareComputeInputs(FEContext& ctx,const FESkinData& data)
    {
        const   size_t  count   =   data.jointCount();
        /// 关节输入尚未采集(例如外部在数据就绪前清除了脏标记):不执行,不兜底
        if (count == 0 || _jointWorlds.size() != count)
            return  false;

        const   uint64  length  =   uint64(count) * sizeof(mat4);
        bool            recreated   =   false;
        if (!ensureHostStorage(ctx,_jointWorld,length,&recreated))
            return  false;
        if (recreated)
            ++_computeInputVersion;
        /// 新建/重建后即使输入版本未变,也必须重新上传
        if (recreated || _jointWorldDirty)
        {
            if (!_jointWorld->update(_jointWorlds.data(),length,0))
                return  false;
            _jointWorldDirty    =   false;
        }

        if (!ensureHostStorage(ctx,_inverseBind,length,&recreated))
            return  false;
        if (recreated)
            ++_computeInputVersion;
        const   uint64  revision    =   data.revision();
        if (recreated || _inverseBindUploadRevision != revision)
        {
            const   Bones&  bones   =   data.bones();
            _inverseBinds.resize(count);
            for (size_t i = 0;i < count;++i)
                _inverseBinds[i]    =   mat4(bones[i].inverseBind);
            if (!_inverseBind->update(_inverseBinds.data(),length,0))
                return  false;
            _inverseBindUploadRevision  =   revision;
        }
        return  true;
    }
}
