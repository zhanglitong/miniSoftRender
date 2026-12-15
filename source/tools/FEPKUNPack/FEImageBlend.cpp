#include	"FEImageBlend.hpp"

#define     STB_IMAGE_IMPLEMENTATION
#include	"../../inc/fileFormat/model/gltf/stb_image.h"

#define     STB_IMAGE_WRITE_IMPLEMENTATION
#include	"../../inc/fileFormat/model/gltf/stb_image_write.h"

namespace   FE
{
    namespace
    {
        /// <summary>
        /// jpg 编码回调，把编码结果追加到缓冲区
        /// </summary>
        /// <param name="context">接收数据的缓冲区</param>
        /// <param name="data">编码后的数据</param>
        /// <param name="size">数据长度</param>
        void    writeCallback(void* context, void* data, int size)
        {
            if (context == nullptr || data == nullptr || size <= 0)
            {
                return  ;
            }
            auto        bytes   =   static_cast<Bytes*>(context);
            const char* begin   =   static_cast<const char*>(data);
            bytes->insert(bytes->end(), begin, begin + size);
        }
    }

    int     FEImageBlend::blendToJpg( const Bytes& imageData
                                    , const Bytes& labelData
                                    , int          quality
                                    , Bytes&       jpgData)
    {
        if (imageData.empty() || labelData.empty())
        {
            return  BlendFailed;
        }

        int         imgWidth    =   0;
        int         imgHeight   =   0;
        int         imgChanel   =   0;
        int         labWidth    =   0;
        int         labHeight   =   0;
        int         labChanel   =   0;
        /// 影像按 RGB 解码，标签按 RGBA 解码(调色板 png 会被展开成 RGBA)
        stbi_uc*    imgPixels   =   stbi_load_from_memory( reinterpret_cast<const stbi_uc*>(imageData.data())
                                                          , static_cast<int>(imageData.size())
                                                          , &imgWidth
                                                          , &imgHeight
                                                          , &imgChanel
                                                          , 3);
        if (imgPixels == nullptr)
        {
            return  BlendFailed;
        }
        stbi_uc*    labPixels   =   stbi_load_from_memory( reinterpret_cast<const stbi_uc*>(labelData.data())
                                                          , static_cast<int>(labelData.size())
                                                          , &labWidth
                                                          , &labHeight
                                                          , &labChanel
                                                          , 4);
        if (labPixels == nullptr)
        {
            stbi_image_free(imgPixels);
            return  BlendFailed;
        }

        if (imgWidth != labWidth || imgHeight != labHeight)
        {
            stbi_image_free(imgPixels);
            stbi_image_free(labPixels);
            return  BlendFailed;
        }

        /// 标签全透明时无需重编码，直接让调用方使用原始影像
        const int   count   =   imgWidth * imgHeight;
        bool        visible =   false;
        for (int i = 0; i < count; ++ i)
        {
            if (labPixels[i * 4 + 3] != 0)
            {
                visible =   true;
                break;
            }
        }
        if (!visible)
        {
            stbi_image_free(imgPixels);
            stbi_image_free(labPixels);
            return  BlendNoVisible;
        }

        for (int i = 0; i < count; ++ i)
        {
            stbi_uc*        dst =   imgPixels + i * 3;
            const stbi_uc*  src =   labPixels + i * 4;
            const unsigned  a   =   src[3];
            if (a == 0)
            {
                continue;
            }
            if (a == 255)
            {
                dst[0]  =   src[0];
                dst[1]  =   src[1];
                dst[2]  =   src[2];
                continue;
            }
            dst[0]  =   static_cast<stbi_uc>((src[0] * a + dst[0] * (255 - a) + 127) / 255);
            dst[1]  =   static_cast<stbi_uc>((src[1] * a + dst[1] * (255 - a) + 127) / 255);
            dst[2]  =   static_cast<stbi_uc>((src[2] * a + dst[2] * (255 - a) + 127) / 255);
        }

        jpgData.clear();
        const bool  ok  =   stbi_write_jpg_to_func( writeCallback
                                                 , &jpgData
                                                 , imgWidth
                                                 , imgHeight
                                                 , 3
                                                 , imgPixels
                                                 , quality) != 0;
        stbi_image_free(imgPixels);
        stbi_image_free(labPixels);
        return  ok ? BlendSuccess : BlendFailed;
    }

    int     FEImageBlend::blendToJpgFromParent( const Bytes& imageData
                                              , const Bytes& parentLabelData
                                              , int          quadX
                                              , int          quadY
                                              , int          quality
                                              , Bytes&       jpgData)
    {
        if (imageData.empty() || parentLabelData.empty())
        {
            return  BlendFailed;
        }

        int         imgWidth    =   0;
        int         imgHeight   =   0;
        int         imgChanel   =   0;
        int         labWidth    =   0;
        int         labHeight   =   0;
        int         labChanel   =   0;
        stbi_uc*    imgPixels   =   stbi_load_from_memory( reinterpret_cast<const stbi_uc*>(imageData.data())
                                                          , static_cast<int>(imageData.size())
                                                          , &imgWidth
                                                          , &imgHeight
                                                          , &imgChanel
                                                          , 3);
        if (imgPixels == nullptr || imgWidth <= 0 || imgHeight <= 0)
        {
            if (imgPixels != nullptr)
            {
                stbi_image_free(imgPixels);
            }
            return  BlendFailed;
        }
        stbi_uc*    labPixels   =   stbi_load_from_memory( reinterpret_cast<const stbi_uc*>(parentLabelData.data())
                                                          , static_cast<int>(parentLabelData.size())
                                                          , &labWidth
                                                          , &labHeight
                                                          , &labChanel
                                                          , 4);
        if (labPixels == nullptr || labWidth <= 0 || labHeight <= 0)
        {
            stbi_image_free(imgPixels);
            if (labPixels != nullptr)
            {
                stbi_image_free(labPixels);
            }
            return  BlendFailed;
        }

        /// 父瓦片一半宽高即子瓦片对应的象限，象限取整时把多余像素归到右/下半边
        quadX   =   quadX != 0 ? 1 : 0;
        quadY   =   quadY != 0 ? 1 : 0;
        const int   sx0 =   quadX != 0 ? (labWidth + 1) / 2 : 0;
        const int   sy0 =   quadY != 0 ? (labHeight + 1) / 2 : 0;
        const int   qW  =   quadX != 0 ? labWidth - sx0 : (labWidth + 1) / 2;
        const int   qH  =   quadY != 0 ? labHeight - sy0 : (labHeight + 1) / 2;

        /// 最近邻放大：每个目标像素取父标签象限内对应像素，再按 Alpha 混合
        bool    visible =   false;
        for (int y = 0; y < imgHeight; ++ y)
        {
            const int       sy      =   sy0 + static_cast<int>(static_cast<long long>(y) * qH / imgHeight);
            const stbi_uc*  srcRow  =   labPixels + static_cast<size_t>(sy) * labWidth * 4;
            stbi_uc*        dstRow  =   imgPixels + static_cast<size_t>(y) * imgWidth * 3;
            for (int x = 0; x < imgWidth; ++ x)
            {
                const int       sx  =   sx0 + static_cast<int>(static_cast<long long>(x) * qW / imgWidth);
                const stbi_uc*  src =   srcRow + static_cast<size_t>(sx) * 4;
                stbi_uc*        dst =   dstRow + static_cast<size_t>(x) * 3;
                const unsigned  a   =   src[3];
                if (a == 0)
                {
                    continue;
                }
                visible =   true;
                if (a == 255)
                {
                    dst[0]  =   src[0];
                    dst[1]  =   src[1];
                    dst[2]  =   src[2];
                    continue;
                }
                dst[0]  =   static_cast<stbi_uc>((src[0] * a + dst[0] * (255 - a) + 127) / 255);
                dst[1]  =   static_cast<stbi_uc>((src[1] * a + dst[1] * (255 - a) + 127) / 255);
                dst[2]  =   static_cast<stbi_uc>((src[2] * a + dst[2] * (255 - a) + 127) / 255);
            }
        }

        /// 该象限全透明时无需重编码，直接让调用方使用原始影像
        if (!visible)
        {
            stbi_image_free(imgPixels);
            stbi_image_free(labPixels);
            return  BlendNoVisible;
        }

        jpgData.clear();
        const bool  ok  =   stbi_write_jpg_to_func( writeCallback
                                                 , &jpgData
                                                 , imgWidth
                                                 , imgHeight
                                                 , 3
                                                 , imgPixels
                                                 , quality) != 0;

        stbi_image_free(imgPixels);
        stbi_image_free(labPixels);
        return  ok ? BlendSuccess : BlendFailed;
    }
}
