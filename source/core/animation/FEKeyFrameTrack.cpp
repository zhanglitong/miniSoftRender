
#include    "../../inc/FEReaderHelper.hpp"
#include    "../../inc/FEWriterHelper.hpp"
#include    "../../inc/FEObjectHelper.hpp"
#include    "../../inc/FENodeHelper.hpp"
#include    "../../inc/animation/FEKeyFrameTrack.hpp"

#include    <type_traits>
#include    <variant>

namespace FE
{
    using   KFOff   =   FEKeyFrameTrack::KFOff;

    FEKeyFrameTrack::FEKeyFrameTrack(FEContext& ctx,PropIndex index)  
        :FEObject(ctx)
    {
        _propIndex  =   index;
        _name       =   "FEKeyFrameTrack";
    }
    FEKeyFrameTrack::FEKeyFrameTrack(const FEKeyFrameTrack& other)
        :FEObject(other)
    {
        _propIndex  =   other._propIndex;
        _times      =   other._times;
        _values     =   other._values;
        _type       =   other._type;
    }

    void    FEKeyFrameTrack::sortKeyFames()
    {
        switch(_values.index())
        {
        case 1:     return  sortImpl(std::get<RealsObject>(_values));
        case 2:     return  sortImpl(std::get<Real2sObject>(_values));
        case 3:     return  sortImpl(std::get<Real3sObject>(_values));
        case 4:     return  sortImpl(std::get<Real4sObject>(_values));
        case 5:     return  sortImpl(std::get<QuatrsObject>(_values));
        case 6:     return  sortImpl(std::get<FloatsObject>(_values));
        case 7:     return  sortImpl(std::get<Float2sObject>(_values));
        case 8:     return  sortImpl(std::get<Float3sObject>(_values));
        case 9:     return  sortImpl(std::get<Float4sObject>(_values));
        case 10:    return  sortImpl(std::get<QuatfsObject>(_values));
        case 11:    return  sortImpl(std::get<BoolsObject>(_values));
        case 12:    return  sortImpl(std::get<RgbaObject>(_values));
        case 13:    return  sortImpl(std::get<AlphaObject>(_values));
        case 14:    return  sortImpl(std::get<IntsObject>(_values));
        case 15:    return  sortImpl(std::get<Int2sObject>(_values));
        case 16:    return  sortImpl(std::get<Int3sObject>(_values));
        case 17:    return  sortImpl(std::get<Int4sObject>(_values));
        case 18:    return  sortImpl(std::get<UintsObject>(_values));
        case 19:    return  sortImpl(std::get<Uint2sObject>(_values));
        case 20:    return  sortImpl(std::get<Uint3sObject>(_values));
        case 21:    return  sortImpl(std::get<Uint4sObject>(_values));
        }
    }
    KFOff   FEKeyFrameTrack::calcFrameOffset(const real& clipTime) const
    {
        KFOff   result;
        result.clipTm   =   clipTime;
        if (!isValid())
            return  result;
        auto    rng     =   range();
        auto&   times   =   _times->values();
        if (clipTime <= rng.x)
        {
            result.index    =   0;
            return  result;
        }
        else if(clipTime >= rng.y)
        {
            result.index    =   times.size() - 1;
            return  result;
        }
        auto    itr =   std::lower_bound(times.begin(), times.end(), clipTime, [](const real& l, const real& tm)
        {
            return l < tm;
        });
            
        result.index    =   std::distance(times.begin(),itr) - 1;

        real    startTime   =   times[result.index + 0];
        real    endTime     =   times[result.index + 1];
        real    offset      =   real(clipTime - startTime) / real(endTime - startTime);
        result.offsetTm     =   std::clamp(offset,0.0,1.0);
        return  result;
    }
     
    bool    FEKeyFrameTrack::update(const real& clipTm,FETrackResult& result)
    {
        if (!isValid())
            return  false;
        switch(_values.index())
        {
        case 1:     return  updateImpl(clipTm,result,std::get<RealsObject>(_values));
        case 2:     return  updateImpl(clipTm,result,std::get<Real2sObject>(_values));
        case 3:     return  updateImpl(clipTm,result,std::get<Real3sObject>(_values));
        case 4:     return  updateImpl(clipTm,result,std::get<Real4sObject>(_values));
        case 5:     return  updateImpl(clipTm,result,std::get<QuatrsObject>(_values));
        case 6:     return  updateImpl(clipTm,result,std::get<FloatsObject>(_values));
        case 7:     return  updateImpl(clipTm,result,std::get<Float2sObject>(_values));
        case 8:     return  updateImpl(clipTm,result,std::get<Float3sObject>(_values));
        case 9:     return  updateImpl(clipTm,result,std::get<Float4sObject>(_values));
        case 10:    return  updateImpl(clipTm,result,std::get<QuatfsObject>(_values));
        case 11:    return  updateImpl(clipTm,result,std::get<BoolsObject>(_values));
        case 12:    return  updateImpl(clipTm,result,std::get<RgbaObject>(_values));
        case 13:    return  updateImpl(clipTm,result,std::get<AlphaObject>(_values));
        default:    return  false;
        }
    }
        
    bool    FEKeyFrameTrack::update(const KFOff& kfOff,FETrackResult& result)
    {
        if (!isValid())
            return  false;
        switch(_values.index())
        {
        case 1:     return  updateImpl(kfOff,result,std::get<RealsObject>(_values));
        case 2:     return  updateImpl(kfOff,result,std::get<Real2sObject>(_values));
        case 3:     return  updateImpl(kfOff,result,std::get<Real3sObject>(_values));
        case 4:     return  updateImpl(kfOff,result,std::get<Real4sObject>(_values));
        case 5:     return  updateImpl(kfOff,result,std::get<QuatrsObject>(_values));
        case 6:     return  updateImpl(kfOff,result,std::get<FloatsObject>(_values));
        case 7:     return  updateImpl(kfOff,result,std::get<Float2sObject>(_values));
        case 8:     return  updateImpl(kfOff,result,std::get<Float3sObject>(_values));
        case 9:     return  updateImpl(kfOff,result,std::get<Float4sObject>(_values));
        case 10:    return  updateImpl(kfOff,result,std::get<QuatfsObject>(_values));
        case 11:    return  updateImpl(kfOff,result,std::get<BoolsObject>(_values));
        case 12:    return  updateImpl(kfOff,result,std::get<RgbaObject>(_values));
        case 13:    return  updateImpl(kfOff,result,std::get<AlphaObject>(_values));
        default:    return  false;
        }
    }

    size_t  FEKeyFrameTrack::queryDepends(ObjectUSet& uSet) const
    {
        assert(_times != nullptr);
        size_t      count   =   uSet.size();
        RealsObject object  =   _times;
        if (object != nullptr)
            uSet.emplace(object);
        return  uSet.size() - count;
        
    }

    void    FEKeyFrameTrack::serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const 
    {
        UNUSED(chunk,version,ctx);
        writer.write(_tension,   FEWriter::Tag{nullptr,"tension", "real",FEWriter::Tag::DD_ATTR});   ///< real = double 8字节
        writer.write(_propIndex, FEWriter::Tag{nullptr,"prop",    "int32",FEWriter::Tag::DD_ATTR});
        writer.write(_type,      FEWriter::Tag{nullptr,"interp",  "uint8",FEWriter::Tag::DD_ATTR});    ///< InterpolateType : uint8_t 1字节
        uint    vIndex = (uint)_values.index();
        writer.write(vIndex,     FEWriter::Tag{nullptr,"valueKind", "uint32",FEWriter::Tag::DD_ATTR});

        FEChunkBits bits(chunk._flags);
        bits._bit0      =   _times ? 1:0;
        chunk._flags    =   bits._value;
        if (bits._bit0)
        {
            writer.write(_times->objectId(), FEWriter::Tag{nullptr,"times", "ref",FEWriter::Tag::DD_ATTR});
        }

        /// values 是 RealsObject/Real2sObject/... 之类对象: 二进制写成内嵌块,
        /// 文本格式写成当前轨道节点下的嵌套对象节点, 读取端统一走 readObject
        switch(_values.index())
        {
        case 1:     std::get<RealsObject>(_values)   ->serialize(writer,version,ctx);   break;
        case 2:     std::get<Real2sObject>(_values)  ->serialize(writer,version,ctx);   break;
        case 3:     std::get<Real3sObject>(_values)  ->serialize(writer,version,ctx);   break;
        case 4:     std::get<Real4sObject>(_values)  ->serialize(writer,version,ctx);   break;
        case 5:     std::get<QuatrsObject>(_values)  ->serialize(writer,version,ctx);   break;
        case 6:     std::get<FloatsObject>(_values)  ->serialize(writer,version,ctx);   break;
        case 7:     std::get<Float2sObject>(_values) ->serialize(writer,version,ctx);   break;
        case 8:     std::get<Float3sObject>(_values) ->serialize(writer,version,ctx);   break;
        case 9:     std::get<Float4sObject>(_values) ->serialize(writer,version,ctx);   break;
        case 10:    std::get<QuatfsObject>(_values)  ->serialize(writer,version,ctx);   break;
        case 11:    std::get<BoolsObject>(_values)   ->serialize(writer,version,ctx);   break;
        case 12:    std::get<RgbaObject>(_values)    ->serialize(writer,version,ctx);   break;
        case 13:    std::get<AlphaObject>(_values)   ->serialize(writer,version,ctx);   break;
        }
            
    }
    void    FEKeyFrameTrack::deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx) 
    {   
        UNUSED(chunk,version,ctx);
        reader.read(_tension,    FEWriter::Tag{nullptr,"tension",  "real",FEWriter::Tag::DD_ATTR});
        reader.read(_propIndex,  FEWriter::Tag{nullptr,"prop",     "int32",FEWriter::Tag::DD_ATTR});
        reader.read(_type,       FEWriter::Tag{nullptr,"interp",   "uint8",FEWriter::Tag::DD_ATTR});    ///< uint8_t 1字节
        uint   vIndex = 0;    
        reader.read(vIndex,      FEWriter::Tag{nullptr,"valueKind","uint32",FEWriter::Tag::DD_ATTR});

        FEChunkBits bits(chunk._flags);
        ///          һ   и     
        ///      Ƿ  б  
        if (bits._bit0)
        {
            OBJId   objectId ;
            auto    result  =   reader.read(objectId, FEWriter::Tag{nullptr,"times", "ref",FEWriter::Tag::DD_ATTR});
            UNUSED(result);
            assert(result == sizeof(objectId));
            if(result == sizeof(objectId))
            {
                auto    object  =   ctx.query(objectId,nullptr,FESerializeCtx::O_Query).first;
                if (object != nullptr)
                    _times  =   object->cast<FERealsObject>();
                else
                {
                    /// 时间序列可能写在轨道之后,登记到读取器最后统一回填
                    ctx.bindLater(objectId,[this](Object object)->bool
                    {
                        auto    times   =   object->cast<FERealsObject>();
                        if (times == nullptr)
                            return  false;
                        _times          =   times;
                        return  true;
                    });
                }
            }
        }

        /// 值数组对象在两种格式下都以内嵌对象形式写出, 文本格式同样需要读回
        if (vIndex != 0)
        {
            auto    ptr =   FEObjectHelper::readObject(_ctx,reader,version,ctx);
            if (ptr)
            {
                switch(vIndex)
                {
                case 1:     _values =   RealsObject(ptr->as<FERealsObject>());      break;
                case 2:     _values =   Real2sObject(ptr->as<FEReal2sObject>());    break;
                case 3:     _values =   Real3sObject(ptr->as<FEReal3sObject>());    break;
                case 4:     _values =   Real4sObject(ptr->as<FEReal4sObject>());    break;
                case 5:     _values =   QuatrsObject(ptr->as<FEQuatrsObject>());    break;
                case 6:     _values =   FloatsObject(ptr->as<FEFloatsObject>());    break;
                case 7:     _values =   Float2sObject(ptr->as<FEFloat2sObject>());  break;
                case 8:     _values =   Float3sObject(ptr->as<FEFloat3sObject>());  break;
                case 9:     _values =   Float4sObject(ptr->as<FEFloat4sObject>());  break;
                case 10:    _values =   QuatfsObject(ptr->as<FEQuatfsObject>());    break;
                case 11:    _values =   BoolsObject(ptr->as<FEBoolsObject>());      break;
                case 12:    _values =   RgbaObject(ptr->as<FEColorObject>());       break;
                case 13:    _values =   AlphaObject(ptr->as<FEAlphaObject>());      break;
                }
                /// <summary>
                /// 类型与文件中记录的不一致时值为空,后续采样会得到空值,这里上报便于定位损坏数据
                /// </summary>
                const   bool    castOk  =   std::visit([](auto&& val) -> bool
                {
                    using   T   =   std::decay_t<decltype(val)>;
                    if constexpr (std::is_same_v<T,std::monostate>)
                        return  false;
                    else
                        return  val != nullptr;
                },_values);
                if (!castOk)
                    LOG_ERR("FEKeyFrameTrack::deserialize/value array type %u mismatch",vIndex);
            }
            else
            {
                LOG_ERR("FEKeyFrameTrack::deserialize/value array type %u read failed",vIndex);
            }
        }
            
    }
    
}
