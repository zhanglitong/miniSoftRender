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

        /// 朝向修正已并入各节点的 compute 参数(inverse(meshGlobal) * worldRotation),
        /// 共享 palette 只做 jointGlobal * inverseBind,避免每关节多一次矩阵乘法;
        /// inverseBind 以单精度存储,热循环不再做逐关节的 double->float 转换
        const   Bones&  bones       =   _data->bones();
        const   mat4s&  joints      =   instance.jointWorlds();
        _matrices.resize(count);
        for (size_t i = 0;i < count;++i)
            _matrices[i]    =   joints[i] * bones[i].inverseBind;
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
