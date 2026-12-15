#pragma     once
// ============================================================================
// FEBlockEncoder - 未压缩 8bit 像素 → 块压缩格式的 CPU 编码器
//
// 仅由 FEImageHelper.cpp 包含(实现宏在此展开;依赖包含者先行提供 FEFormat)。
// 直编目标(stb_dxt + 自研 BC2 alpha),共 10 种:
// - BC1_RGB / BC1_RGBA / BC2 / BC3 : stb_dxt 颜色块;
//   BC2 的显式 4bit alpha 为自研打包(stb 的 alpha 路径是 BC3 式端点+索引,
//   与 BC2 的显式 nibble 布局不同,不可复用)
// - BC4 / BC5 : stb_compress_bc4/bc5_block(端点+3bit 索引,raster 行序)
// - 对应 sRGB 变体(sRGB 版,如 BC1_RGB_SRGB):块字节与 UNORM 完全相同,
//   仅 GPU 采样时多做一次 sRGB→线性解码,编码复用 UNORM 分支
// ASTC(4x4/6x6/8x8)不在本 header 的逐块直编范围内:由 FEImageHelper.cpp 的
// encodeAstcPlane 整层交给 libktx 的 astcenc(ktxTexture2_CompressAstcEx)
//
// stb_dxt 输出保证 c0 >= c1(stb__CompressColorBlock 内部 swap):
// c0 == c1 的单色块索引仅取 {0,1},BC2/BC3 解码无三色模式歧义,无需修正。
// quality >= 160 → STB_DXT_HIGHQUAL(双轮细化,约慢 30~40%)。
// BC1/BC3 在 x86 可用时整图走 FEDXTCompressor 快速路径
// (AVX2 优先,回退 SSE2;见 isSSEAccelerated / encodeRGBA8Plane),其余格式仍逐块编码。
// ============================================================================

#define     STB_DXT_IMPLEMENTATION
#include    "../../external/stb/stb_dxt.h"

/// SSE2 整图直编(BC1/BC3);非 x86 或未启用 SSE2 时为空实现,自动回退逐块
#include    "FEDXTCompressor.h"

namespace   FE
{
    namespace   BlockEncoderImpl
    {
        /// <summary>
        /// 是否支持直编(非 Basis 间接路线)
        /// 这里的“变体”指同一套块数据布局的不同格式枚举值:压缩字节完全相同,
        /// 只有 GPU 采样时的解释方式不同,因此共享同一份编码逻辑。
        ///   - 色彩空间变体:*_SRGB ↔ *_UNORM,前者采样时由硬件做 sRGB→线性解码,
        ///     后者按线性数值直用(同一格式两者块字节一致,故 sRGB 版必须一并列出)
        ///   - 通道变体:BC1_RGB ↔ BC1_RGBA(相差 1bit 透明),BC4/BC5 的 UNORM/SNORM
        /// </summary>
        /// <param name="fmt">目标块压缩格式</param>
        /// <returns>true:走 stb_dxt 直编;false:走 Basis 间接路线或该格式不支持编码</returns>
        inline  bool    isEncodeSupported(FEFormat fmt)
        {
            switch (fmt)
            {
            case FMT_BC1_RGB_UNORM:
            case FMT_BC1_RGB_SRGB:
            case FMT_BC1_RGBA_UNORM:
            case FMT_BC1_RGBA_SRGB:
            case FMT_BC2_UNORM:
            case FMT_BC2_SRGB:
            case FMT_BC3_UNORM:
            case FMT_BC3_SRGB:
            case FMT_BC4_UNORM:
            case FMT_BC5_UNORM:
                return  true;
            default:
                return  false;
            }
        }

        /// <summary>
        /// 是否具备 SSE2 整图直编快速路径(仅 BC1/BC3 系列)
        /// SSE2 编码器与 stb_dxt 的压缩字节不逐位一致,但块布局与解码语义相同
        /// </summary>
        /// <param name="fmt">目标块压缩格式</param>
        /// <returns>true:可整图走 SSE2;false:沿用逐块 stb_dxt</returns>
        inline  bool    isSSEAccelerated(FEFormat fmt)
        {
#if defined(DXTC_SSE2_AVAILABLE)
            switch (fmt)
            {
            case FMT_BC1_RGB_UNORM:
            case FMT_BC1_RGB_SRGB:
            case FMT_BC1_RGBA_UNORM:
            case FMT_BC1_RGBA_SRGB:
            case FMT_BC3_UNORM:
            case FMT_BC3_SRGB:
                return  true;
            default:
                return  false;
            }
#else
            (void)fmt;
            return  false;
#endif
        }

#if defined(DXTC_SSE2_AVAILABLE)
        /// <summary>
        /// 整图 RGBA8 紧凑源(raster 行序,行距 width*4)→ BC1/BC3 块数据
        /// 调用前须用 isSSEAccelerated 过滤格式;quality 仅对逐块 stb 路径有效
        /// x86 下若 CPU 支持 AVX2,自动改走 AVX2 实现(块字节与 SSE2 一致)
        /// </summary>
        /// <param name="dstFmt">目标块压缩格式(BC1/BC3 系列)</param>
        /// <param name="rgba">源图 RGBA8 起始地址</param>
        /// <param name="width">源图宽度(像素,需为 4 的倍数)</param>
        /// <param name="height">源图高度(像素,需为 4 的倍数)</param>
        /// <param name="out">目标块数据缓冲,大小为 (w/4)*(h/4)*块字节</param>
        /// <param name="quality">质量参数(SSE2/AVX2 路径忽略)</param>
        inline  void    encodeRGBA8Plane(FEFormat dstFmt,const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
        {
            (void)quality;
#if defined(DXTC_AVX2_AVAILABLE)
            /// AVX2 为 256 位宽实现,优先使用;不支持时继续走 SSE2
            if  (DXTC::avx2Supported())
            {
                switch (dstFmt)
                {
                case FMT_BC1_RGB_UNORM:
                case FMT_BC1_RGB_SRGB:
                case FMT_BC1_RGBA_UNORM:
                case FMT_BC1_RGBA_SRGB:
                    DXTC::compressImageDXT1AVX2(rgba,out,int(width),int(height));
                    return;
                case FMT_BC3_UNORM:
                case FMT_BC3_SRGB:
                    DXTC::compressImageDXT5AVX2(rgba,out,int(width),int(height),width * 4);
                    return;
                default:
                    break;
                }
            }
#endif
            switch (dstFmt)
            {
            case FMT_BC1_RGB_UNORM:
            case FMT_BC1_RGB_SRGB:
            case FMT_BC1_RGBA_UNORM:
            case FMT_BC1_RGBA_SRGB:
                DXTC::compressImageDXT1SSE2(rgba,out,int(width),int(height));
                break;
            case FMT_BC3_UNORM:
            case FMT_BC3_SRGB:
                DXTC::compressImageDXT5SSE2(rgba,out,int(width),int(height),width * 4);
                break;
            default:
                break;
            }
        }
#endif

        /// <summary>
        /// 把 4x4 块的 alpha 打包为 BC2 显式 4bit nibble:
        /// 16 字节 = 16 像素 × 4bit,行主序(i = y*4 + x),偶数像素在字节低位(LE);
        /// 解码侧按 u16(LE) 读出,两侧一致;量化 (a+8)/17 四舍五入
        /// </summary>
        /// <param name="a">块首像素的 alpha 字节(src+3),按 i*4 步进</param>
        /// <param name="out">目标块首地址,写入前 8 字节</param>
        inline  void    encodeBC2Alpha(const uint8* a,uint8* out)
        {
            for (int i = 0; i < 16; ++i)
            {
                /// a 指向块首像素的 alpha 字节(src+3),按像素步进 i*4
                const uint8     v   =   (uint8)((a[i * 4] + 8) / 17) & 0xF;
                const int       bi  =   i >> 1;
                /// 顺序写:i 递增,偶数 nibble 整字节重写(清高位),
                /// 奇数 nibble 合并到已清零字节;不能对调用方缓冲做保留式读改写
                if ((i & 1) == 0)   out[bi] =   v;
                else                out[bi] =   (uint8)(out[bi] | (v << 4));
            }
        }

        /// <summary>
        /// 单块直编:src 为 gather 好的 4x4 完整 RGBA8 块(raster 行序,64B);
        /// BC4/BC5 在内部抽取 R / RG 平面(stb 期望 1B/px 与 2B/px 输入)
        /// </summary>
        /// <param name="dstFmt">目标块压缩格式(须先由 isEncodeSupported 过滤)</param>
        /// <param name="src">64 字节 RGBA8 块</param>
        /// <param name="out">输出块缓冲,大小由 sizeOf(dstFmt) 决定</param>
        /// <param name="quality">质量参数,&gt;=160 使用 STB_DXT_HIGHQUAL</param>
        inline  void    encodeBlock(FEFormat dstFmt,const uint8* src,uint8* out,int quality)
        {
            const int   mode    =   (quality >= 160) ? STB_DXT_HIGHQUAL : STB_DXT_NORMAL;
            switch (dstFmt)
            {
            case FMT_BC1_RGB_UNORM:
            case FMT_BC1_RGB_SRGB:
            case FMT_BC1_RGBA_UNORM:
            case FMT_BC1_RGBA_SRGB:
                /// BC1_RGB / BC1_RGBA 是通道变体,*_SRGB 是色彩空间变体:
                /// 三者的压缩字节完全一致,颜色块编码与 RGB 相同
                stb_compress_dxt_block(out,src,0,mode);
                break;
            case FMT_BC2_UNORM:
            case FMT_BC2_SRGB:
                /// 布局:[8B 显式 alpha][8B 颜色];颜色按无 alpha 压缩
                stb_compress_dxt_block(out + 8,src,0,mode);
                encodeBC2Alpha(src + 3,out);
                break;
            case FMT_BC3_UNORM:
            case FMT_BC3_SRGB:
                /// 布局:[8B 端点+索引 alpha][8B 颜色];stb alpha 路径即 BC3 式
                stb_compress_dxt_block(out,src,1,mode);
                break;
            case FMT_BC4_UNORM:
                {
                    uint8 r[16];
                    for (int i = 0; i < 16; ++i)    r[i]    =   src[i * 4 + 0];
                    stb_compress_bc4_block(out,r);
                }
                break;
            case FMT_BC5_UNORM:
                {
                    uint8 rg[32];
                    for (int i = 0; i < 16; ++i)
                    {
                        rg[i * 2 + 0]   =   src[i * 4 + 0];
                        rg[i * 2 + 1]   =   src[i * 4 + 1];
                    }
                    stb_compress_bc5_block(out,rg);
                }
                break;
            default:
                break;
            }
        }
    }
}
