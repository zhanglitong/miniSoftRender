#include    "../../../inc/skin/runtime/FESkinPalette.hpp"
#include    "../../../inc/skin/runtime/FESkinStorage.hpp"

namespace   FE
{
    FESkinPalette::FESkinPalette(SkeletonPtr data)
        :_data(std::move(data))
    {}

    void    FESkinPalette::setData(const SkeletonPtr& data)
    {
        if (_data.get() == data.get())
            return;
        _data           =   data;
        /// 数据更换后已合成的矩阵与缓冲内容全部作废,下一帧必须重新计算与上传
        _matrices.clear();
        _sourceStamp    =   ~uint64(0);
        _sourceRevision =   ~uint64(0);
        _uploadDirty    =   true;
        ++_stamp;
    }

    bool    FESkinPalette::update(const FESkeletonInstance& instance)
    {
        if (_data == nullptr)
            return  false;
        const   size_t  count   =   _data->jointCount();
        /// 关节快照尚未采集(例如数据就绪前被清除脏标记):不执行,不兜底
        if (count == 0 || instance.jointWorlds().size() != count)
            return  false;

        const   uint64  stamp   =   instance.jointInputStamp();
        const   uint64  rev     =   _data->revision();
        if (stamp == _sourceStamp && rev == _sourceRevision)
            return  false;

        /// 朝向修正属于共享骨骼数据,在这里左乘到 palette,节点级不再重复应用
        const   mat4    worldRot    =   mat4(_data->worldRotation());
        const   Bones&  bones       =   _data->bones();
        const   mat4s&  joints      =   instance.jointWorlds();
        _matrices.resize(count);
        for (size_t i = 0;i < count;++i)
            _matrices[i]    =   worldRot * joints[i] * mat4(bones[i].inverseBind);
        _sourceStamp    =   stamp;
        _sourceRevision =   rev;
        _uploadDirty    =   true;
        ++_stamp;
        return  true;
    }

    bool    FESkinPalette::upload(FEContext& ctx)
    {
        if (_matrices.empty())
            return  false;
        const   uint64  length      =   uint64(_matrices.size()) * sizeof(mat4);
        bool            recreated   =   false;
        if (!ensureHostStorage(ctx,_buffer,length,&recreated))
            return  false;
        if (recreated)
            ++_version;
        /// 缓冲重建后即使内容版本未变,也必须重新上传
        if (recreated || _uploadDirty)
        {
            if (!_buffer->update(_matrices.data(),length,0))
                return  false;
            _uploadDirty    =   false;
        }
        return  true;
    }
}
