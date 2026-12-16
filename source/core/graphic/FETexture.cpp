#include    "../../inc/graphic/FETexture.h"
#include    "../../inc/FEFileBuffer.hpp"
#include    "../../inc/image/FEImage.h"

namespace   FE
{
    FEMd5Key    FETexture::sourceFingerprint(const Object& source)
    {
        if  (source == nullptr)
            return  FEMd5Key();
        FEMD5   md5;
        md5.init();
        /// 压缩文件字节:同一字节流解码结果确定,直接按字节哈希
        if  (auto* file = source->cast<FEFileBuffer>())
        {
            const   uint64  length  =   file->length();
            md5.update(&length,unsigned(sizeof(length)));
            md5.update64(file->data(),size_t(length));
        }
        /// CPU 图像:尺寸/格式/层数与各层像素共同决定内容
        else if  (auto* image = source->cast<FEImage>())
        {
            const   auto&   cInfo   =   image->cInfo();
            md5.update(&cInfo._extent,unsigned(sizeof(cInfo._extent)));
            md5.update(&cInfo._format,unsigned(sizeof(cInfo._format)));
            md5.update(&cInfo._layers,unsigned(sizeof(cInfo._layers)));
            md5.update(&cInfo._levels,unsigned(sizeof(cInfo._levels)));
            for (auto& buffer : cInfo._buffers)
            {
                const   uint64  length  =   buffer ? buffer->length() : 0;
                md5.update(&length,unsigned(sizeof(length)));
                if (length > 0 && buffer->data() != nullptr)
                    md5.update64(buffer->data(),size_t(length));
            }
        }
        /// 未知来源无法判定内容:返回空键,由调用方回退到对象标识复用
        else
        {
            return  FEMd5Key();
        }
        md5.finalize();
        return  md5.getKey();
    }
}
