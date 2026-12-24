
#include    "../../inc/image/FEImage.h"
#include    "../../inc/FEReaderHelper.hpp"
#include    "../../inc/FEWriterHelper.hpp"
#include    "../../inc/FEObjectHelper.hpp"

namespace   FE
{
    FEImage::FEImage(FEContext& ctx,uint32_t w,uint32_t h,FEFormat fmt)
        :FEObject(ctx)
    {
        if (w && h && fmt != FMT_NONE)
        {
            CreateInfo  info;
            info._extent    =   uint3(w,h,1);
            info._format    =   fmt;
            auto    result  =   create(info);
            UNUSED(result);
            assert(result);
        }
    }

    FEImage::FEImage(const FEImage& other)
        :FEObject(other)
    {
        _cInfo  =   other._cInfo;
    }

    FEImage::~FEImage()
    {
        _cInfo._buffers.clear();
    }

    bool    FEImage::create(const FEImage::CreateInfo& info)
    {
        bool    bCheck  =       info._extent.x != 0 
                            &&  info._extent.y != 0 
                            &&  info._extent.z != 0
                            &&  info._levels   != 0
                            &&  info._layers   != 0
                            &&  info._format   != FMT_NONE;
        assert(bCheck);
        if (!bCheck)
            return  false;

        _cInfo  =   info;
        allocMemory(_ctx,_cInfo);
        
        return  bCheck && !_cInfo._buffers.empty();
    }

    bool    FEImage::allocMemory(FEContext& ctx,FEImage::CreateInfo& info)
    {   
        const auto  nByte   =   bytesOfLayer(info._extent,info._levels,info._align,info._format);

        if (!info._buffers.empty() && info._buffers.size() == info._layers)
            return  true;
        info._buffers.resize(info._layers);

        for (uint i = 0; i < info._layers; i++)
        {
            BufferPtr   buffer  =   new FEBuffer(ctx);
            info._buffers[i]    =   buffer;
            FEBuffer::CreateInfo    cInfo;
            cInfo._buffer.resize(nByte);
            buffer->create(cInfo);
        }
        return  !info._buffers.empty(); 
    }

    void    FEImage::serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const
    {
        UNUSED(chunk);
        auto&   cInf    =   cInfo();
        /// 图像元数据:文本格式按字段名展开, extent/format 是紧凑结构按 base64 保存
        writer.write(cInf._extent,FEWriter::Tag{ctx._hTag,  "extent",   "base64",   FEWriter::Tag::DD_ATTR});
        writer.write(cInf._format,FEWriter::Tag{ctx._hTag,  "format",   "FEFormat", FEWriter::Tag::DD_ATTR});
        writer.write(cInf._layers,FEWriter::Tag{ctx._hTag,  "layers",   "uint16",   FEWriter::Tag::DD_ATTR});
        writer.write(cInf._levels,FEWriter::Tag{ctx._hTag,  "levels",   "uint16",   FEWriter::Tag::DD_ATTR});
        writer.write(cInf._align, FEWriter::Tag{ctx._hTag,  "align",    "uint16",   FEWriter::Tag::DD_ATTR});
        for (uint16_t i = 0; i < cInf._layers; i++)
        {
            cInf._buffers[i]->serialize(writer,version,ctx);
        }
    }
    void    FEImage::deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx)
    {
        UNUSED(chunk);

        auto&   cInf    =   cInfo();
        reader.read(cInf._extent,FEWriter::Tag{ctx._hTag,   "extent",   "base64",   FEWriter::Tag::DD_ATTR});
        reader.read(cInf._format,FEWriter::Tag{ctx._hTag,   "format",   "FEFormat", FEWriter::Tag::DD_ATTR});
        reader.read(cInf._layers,FEWriter::Tag{ctx._hTag,   "layers",   "uint16",   FEWriter::Tag::DD_ATTR});
        reader.read(cInf._levels,FEWriter::Tag{ctx._hTag,   "levels",   "uint16",   FEWriter::Tag::DD_ATTR});
        reader.read(cInf._align, FEWriter::Tag{ctx._hTag,   "align",    "uint16",   FEWriter::Tag::DD_ATTR});
        for (uint16_t i = 0; i < cInf._layers; i++)
        {
            auto    object  =   FEObjectHelper::readObject(_ctx,reader,version,ctx);
            assert(object != nullptr);
            if (object == nullptr)
            {
                LOG_ERR("FEImage::deserialize/layer %u read failed,dropped",i);
                continue;
            }
            auto    buffer  =   object->as<FEBuffer>();
            if (buffer == nullptr)
            {
                LOG_ERR("FEImage::deserialize/layer %u is not a buffer,dropped",i);
                continue;
            }
            cInf._buffers.emplace_back(buffer);
        }
    }
}
