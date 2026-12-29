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
        /// 数据更换后已采集的矩阵与缓冲内容全部作废,下一帧必须重新采集与上传
        _jointWorlds.clear();
        _inverseBinds.clear();
        _inverseRevision    =   ~uint64(0);
        _inverseDirty       =   true;
        _sourceStamp    =   ~uint64(0);
        _sourceRevision =   ~uint64(0);
        _worldRotRevision   =   ~uint64(0);
        _uploadDirty    =   true;
        ++_stamp;
    }

    const   mat4&   FESkinPalette::worldRotationMatrix()
    {
        const   uint64  rev =   (_data == nullptr) ? 0 : _data->revision();
        if (_worldRotRevision != rev)
        {
            _worldRotMatrix     =   (_data == nullptr) ? mat4(1.0) : mat4(_data->worldRotation());
            _worldRotRevision   =   rev;
        }
        return  _worldRotMatrix;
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

        /// 关节世界矩阵是唯一每帧变化的数据:直接采集上传,
        /// 与逆绑定矩阵的乘法下放到 compute,CPU 不再逐关节合成
        _jointWorlds    =   instance.jointWorlds();
        _sourceStamp    =   stamp;
        _sourceRevision =   rev;
        _uploadDirty    =   true;
        ++_stamp;
        return  true;
    }

    bool    FESkinPalette::upload(FEContext& ctx)
    {
        if (_jointWorlds.empty())
            return  false;
        const   uint64  length      =   uint64(_jointWorlds.size()) * sizeof(mat4);
        bool            recreated   =   false;
        if (!ensureHostStorage(ctx,_buffer,length,&recreated))
            return  false;
        if (recreated)
            ++_version;
        /// 缓冲重建后即使内容版本未变,也必须重新上传
        if (recreated || _uploadDirty)
        {
            if (!_buffer->update(_jointWorlds.data(),length,0))
                return  false;
            _uploadDirty    =   false;
        }
        /// 逆绑定矩阵是静态骨骼数据:按修订号重建,其余帧不参与上传
        if (!uploadInverseBind(ctx,length))
            return  false;
        return  true;
    }

    bool    FESkinPalette::uploadInverseBind(FEContext& ctx,const uint64 length)
    {
        const   uint64  rev =   _data->revision();
        if (_inverseRevision != rev)
        {
            const   Bones&  bones   =   _data->bones();
            const   size_t  count   =   _jointWorlds.size();
            _inverseBinds.resize(count);
            for (size_t i = 0;i < count;++i)
                _inverseBinds[i]    =   (i < bones.size()) ? mat4(bones[i].inverseBind) : mat4(1.0);
            _inverseRevision    =   rev;
            _inverseDirty       =   true;
        }
        bool    recreated   =   false;
        if (!ensureHostStorage(ctx,_inverseBuffer,length,&recreated))
            return  false;
        if (recreated)
            ++_inverseVersion;
        if (recreated || _inverseDirty)
        {
            if (!_inverseBuffer->update(_inverseBinds.data(),length,0))
                return  false;
            _inverseDirty   =   false;
        }
        return  true;
    }
}
