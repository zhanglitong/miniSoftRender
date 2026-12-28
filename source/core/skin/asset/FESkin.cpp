#include    "../../../inc/skin/asset/FESkin.hpp"
#include    "../../../inc/stream/FEReader.hpp"
#include    "../../../inc/stream/FEWriter.hpp"

namespace   FE
{
    void    FESkin::setData(const SkeletonPtr& data)
    {
        if (_skeleton.get() == data.get())
            return;
        /// 旧数据在此保持一次引用,保证交给通知方定位用的旧指针在回调期间不会析构
        SkeletonPtr  old     =   _skeleton;
        _skeleton            =   data;
        invalidateCompute();
        if (_dataNotify != nullptr)
            _dataNotify->onDataChanged(*this,old.get());
    }
    /// ==================== FESkin:蒙皮组件序列化 ====================
    size_t  FESkin::queryDepends(ObjectUSet& uSet) const
    {
        auto    count   =   uSet.size();
        if (_skeleton != nullptr)
            uSet.emplace(Object(const_cast<FESkeleton*>(_skeleton.get())));
        FEObject::queryDepends(uSet);
        return  uSet.size() - count;
    }
    void    FESkin::serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const
    {
        UNUSED(version,ctx);
        FEChunkBits     bits(chunk._flags);
        bits._bit0      =   _skeleton ? 1 : 0;
        chunk._flags    =   bits._value;

        if (bits._bit0)
        {
            auto    result  =   writer.write(_skeleton->objectId(), FEWriter::Tag{nullptr,"data", "ref",FEWriter::Tag::DD_ATTR});
            UNUSED(result);
        }
    }
    void    FESkin::deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx)
    {
        UNUSED(version);
        FEChunkBits     bits(chunk._flags);

        setData(nullptr);
        if (bits._bit0)
        {
            FEUuid  dataId  =   FEUuid::zero();
            reader.read(dataId, FEWriter::Tag{nullptr,"data", "ref",FEWriter::Tag::DD_ATTR});
            Object  object  =   ctx.query(dataId,nullptr,FESerializeCtx::O_Query).first;
            if (object != nullptr)
                setData(object->cast<FESkeleton>());
            else
            {
                /// 数据块可能写在组件之后,登记到读取器最后统一回填
                ctx.bindLater(dataId,[this](Object object)->bool
                {
                    auto    data    =   object->cast<FESkeleton>();
                    if (data == nullptr)
                        return  false;
                    setData(data);
                    return  true;
                });
            }
        }
    }
}
