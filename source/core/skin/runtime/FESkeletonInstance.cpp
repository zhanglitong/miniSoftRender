#include    "../../../inc/skin/runtime/FESkeletonInstance.hpp"

namespace   FE
{
    void    FESkeletonInstance::prepare(FESkeleton& data)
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
        ++_jointInputStamp;
        /// 消费即清:本次快照已覆盖脏标记所指的变化;
        /// 下一帧若无人再标脏(暂停/静止骨架),快照与版本号都不变,蒙皮可整体跳过
        data.clearDirty();
    }
}
