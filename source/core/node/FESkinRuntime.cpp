#include    "../../inc/node/FESkinRuntime.hpp"

namespace   FE
{
    void    FESkinRuntime::prepare(FESkinData& data)
    {
        const   size_t  count   =   data.jointCount();
        /// 只认外部脏标记:不清除它,由外部在消费完成后显式 clearDirty()
        if (count == 0 || !data.isDirty())
            return;

        _jointWorlds.resize(count);
        auto&   bones   =   data.bones();
        for (size_t i = 0;i < count;++i)
        {
            FENode* joint   =   bones[i].node.get();
            _jointWorlds[i] =   (joint == nullptr) ? mat4(1.0) : mat4(joint->globalTransform());
        }
        ++_jointInputStamp;
    }

    bool    FESkinRuntime::prepareComputeInputs(FEContext& ctx,FESkinData& data)
    {
        const   size_t  count   =   data.jointCount();
        /// 关节输入尚未采集(例如外部在数据就绪前清除了脏标记):不执行,不兜底
        if (count == 0 || _jointWorlds.size() != count)
            return  false;

        auto    ensureStorage  =   [this,&ctx](SBO& buffer,uint64 length)->bool
        {
            if (buffer == nullptr)
            {
                buffer  =   ctx.device().createSBO();
                if (buffer == nullptr || !buffer->create({length,HOST_VISIBLE_BIT}))
                {
                    buffer  =   nullptr;
                    return  false;
                }
                ++_computeInputVersion;
                return  true;
            }
            if (buffer->cInfo()._length >= length)
                return  true;
            if (!buffer->resize(length))
            {
                buffer  =   nullptr;
                return  false;
            }
            ++_computeInputVersion;
            return  true;
        };

        const   uint64  length  =   uint64(count) * sizeof(mat4);
        uint64          version =   _computeInputVersion;
        if (!ensureStorage(_jointWorld,length) || _jointWorld == nullptr)
            return  false;
        const   bool    jointWorldRecreated =   version != _computeInputVersion;

        /// 新建/重建后即使输入版本未变,也必须重新上传。
        if (jointWorldRecreated || _jointWorldUploadStamp != _jointInputStamp)
        {
            if (!_jointWorld->update(_jointWorlds.data(),length,0))
                return  false;
            _jointWorldUploadStamp  =   _jointInputStamp;
        }

        version =   _computeInputVersion;
        if (!ensureStorage(_inverseBind,length) || _inverseBind == nullptr)
            return  false;
        const   bool    inverseBindRecreated    =   version != _computeInputVersion;
        const   uint64  revision    =   data.revision();
        if (inverseBindRecreated || _inverseBindUploadRevision != revision)
        {
            auto&   bones   =   data.bones();
            std::vector<mat4>   inverseBinds(count);
            for (size_t i = 0;i < count;++i)
                inverseBinds[i] =   mat4(bones[i].inverseBind);
            if (!_inverseBind->update(inverseBinds.data(),length,0))
                return  false;
            _inverseBindUploadRevision  =   revision;
        }
        return  true;
    }
}
