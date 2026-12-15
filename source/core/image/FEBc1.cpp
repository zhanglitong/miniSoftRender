// ============================================================================
// FEBc1 - BC1(DXT1)块压缩:标量后端 + SSE2 后端 + 运行时调度
//
// 模块职责
//   把紧凑 RGBA8 像素编码为 BC1 块数据(每 4x4 texel 一块),不依赖任何第
//   三方库。本文件包含标量后端、SSE2 后端以及 FEBc1 的全部非 AVX2 成员函数;
//   AVX2 后端放在独立编译单元 FEBc1AVX2.cpp(该文件单独以 /arch:AVX2 编译),
//   本文件只做前置声明与运行期探测后的分派,因此整个库不要求 CPU 支持 AVX2。
//
// 三套后端(输出逐字节一致,接口签名完全一致)
//   - Scalar:通用 C++,算法基准实现,任何平台可用
//   - SSE2  :包围盒端点与索引匹配向量化,单块串行(仅 FEBC1_SSE2_AVAILABLE)
//   - AVX2  :同一算法的 256 位实现(仅 FEBC1_AVX2_AVAILABLE,需运行期探测)
//
// 输出布局(每块 8 字节,小端)
//   [0..1] 最大端点 RGB565 | [2..3] 最小端点 RGB565 | [4..7] 16 个 2bit 索引
//   (像素 i 的索引占第 2i..2i+1 位,像素 0 在最低位)
//
// 本模块与 FEBc2 / FEBc3 / FEBc4 / FEBc5 完全独立:量化表、端点搜索、索引
// 匹配与各后端实现都在各自文件内,互不包含、互不调用。
// ============================================================================

#include    "FEBc1.h"

#include    <cstring>
#include    <cmath>
#include    <vector>
#include    <algorithm>

#if defined(FEBC1_SSE2_AVAILABLE)
    #include    <emmintrin.h>
#endif

/// 端点向包围盒内部收拢的移位量(标量/SSE2/AVX2 三后端共用)
#ifndef INSET_SHIFT
    #define     INSET_SHIFT     4
#endif
/// RGB565 的 5bit / 6bit 量化掩码
#ifndef C565_5_MASK
    #define     C565_5_MASK     0xF8
#endif
#ifndef C565_6_MASK
    #define     C565_6_MASK     0xFC
#endif
/// 由 4 个 2bit 下标构造 _mm_shuffle_epi32 / _mm_shufflelo_epi16 的立即数
#ifndef R_SHUFFLE_D
    #define     R_SHUFFLE_D( x, y, z, w ) (( (w) & 3 ) << 6 | ( (z) & 3 ) << 4 | ( (y) & 3 ) << 2 | ( (x) & 3 ))
#endif

namespace   FE
{
#if defined(FEBC1_AVX2_AVAILABLE)
    /// <summary>
    /// AVX2 后端的运行期探测(实现在独立编译单元 FEBc1AVX2.cpp,结果内部缓存)
    /// </summary>
    /// <returns>true:可进入 AVX2 入口;false:回退 SSE2 或标量实现</returns>
    bool    bc1Avx2Supported();

    /// <summary>
    /// AVX2 版整图编码(实现在独立编译单元 FEBc1AVX2.cpp)
    /// 调用前必须确认 bc1Avx2Supported() 为 true
    /// </summary>
    /// <param name="inBuf">源图 RGBA8 紧凑像素(行距 width*4)</param>
    /// <param name="outBuf">目标块数据缓冲(每块 8 字节)</param>
    /// <param name="width">源图宽度(像素,4 的倍数)</param>
    /// <param name="height">源图高度(像素,4 的倍数)</param>
    void    compressImageBC1AVX2(const uint8* inBuf,uint8* outBuf,int width,int height);
#endif

    namespace
    {
#if defined(FEBC1_SSE2_AVAILABLE)
        /// <summary>
        /// SSE2 常量表:全 0 字节向量(用于字节→字扩展)
        /// </summary>
        alignas(16) static const uint8  k_sse2Byte0[16] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

        /// <summary>
        /// RGB565 量化掩码:R 与 B 取 5bit 掩码,G 取 6bit 掩码,其余字节置 0
        /// </summary>
        alignas(16) static const uint8  k_sse2ByteColorMask[16] = { C565_5_MASK, C565_6_MASK, C565_5_MASK, 0x00, 0x00, 0x00, 0x00, 0x00, C565_5_MASK, C565_6_MASK, C565_5_MASK, 0x00, 0x00, 0x00, 0x00, 0x00 };

        /// <summary>
        /// SSE2 常量表:全 0 / 全 1 / 全 2 字向量
        /// </summary>
        alignas(16) static const uint16 k_sse2Word0[8] = { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 };
        alignas(16) static const uint16 k_sse2Word1[8] = { 0x0001, 0x0001, 0x0001, 0x0001, 0x0001, 0x0001, 0x0001, 0x0001 };
        alignas(16) static const uint16 k_sse2Word2[8] = { 0x0002, 0x0002, 0x0002, 0x0002, 0x0002, 0x0002, 0x0002, 0x0002 };

        /// <summary>
        /// 整数除法的 mulhi 魔数:65536/3+1,与标量 (2*a+b)/3、(a+2*b)/3 的整除结果逐位一致
        /// </summary>
        alignas(16) static const uint16 k_sse2WordDivBy3[8] = { (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1 };
#endif
        /// <summary>
        /// 把 RGB888 颜色打包为 RGB565
        /// </summary>
        /// <param name="color">4 字节颜色</param>
        /// <returns>RGB565 编码</returns>
        uint16  colorTo565(const uint8* color)
        {
            return ((color[0] >> 3) << 11) | ((color[1] >> 2) << 5) | (color[2] >> 3);
        }

        /// <summary>
        /// 向输出流写入 1 字节
        /// </summary>
        /// <param name="dest">输出游标,写入后前移</param>
        /// <param name="b">写入值</param>
        void    emitByte(uint8*& dest,uint8 b)
        {
            dest[0] = b;
            dest += 1;
        }

        /// <summary>
        /// 向输出流写入 2 字节(小端)
        /// </summary>
        /// <param name="dest">输出游标,写入后前移</param>
        /// <param name="s">写入值</param>
        void    emitWord(uint8*& dest,uint16 s)
        {
            dest[0] = (s >> 0) & 255;
            dest[1] = (s >> 8) & 255;
            dest += 2;
        }

        /// <summary>
        /// 向输出流写入 4 字节(小端)
        /// </summary>
        /// <param name="dest">输出游标,写入后前移</param>
        /// <param name="i">写入值</param>
        void    emitDoubleWord(uint8*& dest,uint32 i)
        {
            dest[0] = (i >> 0) & 255;
            dest[1] = (i >> 8) & 255;
            dest[2] = (i >> 16) & 255;
            dest[3] = (i >> 24) & 255;
            dest += 4;
        }

        /// <summary>
        /// 从源图取出 4x4 像素块(越界按边缘复制)
        /// </summary>
        /// <param name="inPtr">源图起始像素</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="colorBlock">输出块,64 字节 RGBA8</param>
        void    extractBlock(const uint8* inPtr,int width,uint8* colorBlock)
        {
            for (int j = 0; j < 4; j++)
            {
                memcpy(&colorBlock[j * 4 * 4], inPtr, 4 * 4);
                inPtr += width * 4;
            }
        }

        /// <summary>
        /// 计算颜色块的包围盒端点(不含 alpha)
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="minColor">输出最小颜色(4 字节)</param>
        /// <param name="maxColor">输出最大颜色(4 字节)</param>
        void    getMinMaxColors(const uint8* colorBlock,uint8* minColor,uint8* maxColor)
        {
            int i;
            uint8 inset[3];

            minColor[0] = minColor[1] = minColor[2] = 255;
            maxColor[0] = maxColor[1] = maxColor[2] = 0;

            for (i = 0; i < 16; i++)
            {
                if (colorBlock[i * 4 + 0] < minColor[0])
                {
                    minColor[0] = colorBlock[i * 4 + 0];
                }
                if (colorBlock[i * 4 + 1] < minColor[1])
                {
                    minColor[1] = colorBlock[i * 4 + 1];
                }
                if (colorBlock[i * 4 + 2] < minColor[2])
                {
                    minColor[2] = colorBlock[i * 4 + 2];
                }
                if (colorBlock[i * 4 + 0] > maxColor[0])
                {
                    maxColor[0] = colorBlock[i * 4 + 0];
                }
                if (colorBlock[i * 4 + 1] > maxColor[1])
                {
                    maxColor[1] = colorBlock[i * 4 + 1];
                }
                if (colorBlock[i * 4 + 2] > maxColor[2])
                {
                    maxColor[2] = colorBlock[i * 4 + 2];
                }
            }

            inset[0] = (maxColor[0] - minColor[0]) >> INSET_SHIFT;
            inset[1] = (maxColor[1] - minColor[1]) >> INSET_SHIFT;
            inset[2] = (maxColor[2] - minColor[2]) >> INSET_SHIFT;

            minColor[0] = (minColor[0] + inset[0] <= 255) ? minColor[0] + inset[0] : 255;
            minColor[1] = (minColor[1] + inset[1] <= 255) ? minColor[1] + inset[1] : 255;
            minColor[2] = (minColor[2] + inset[2] <= 255) ? minColor[2] + inset[2] : 255;

            maxColor[0] = (maxColor[0] >= inset[0]) ? maxColor[0] - inset[0] : 0;
            maxColor[1] = (maxColor[1] >= inset[1]) ? maxColor[1] - inset[1] : 0;
            maxColor[2] = (maxColor[2] >= inset[2]) ? maxColor[2] - inset[2] : 0;
        }

        /// <summary>
        /// 按端点选择表生成 16 像素的颜色索引
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="outBuf">输出游标,写入 4 字节索引后前移</param>
        /// <param name="minColor">最小颜色端点</param>
        /// <param name="maxColor">最大颜色端点</param>
        void    emitColorIndices(const uint8* colorBlock,uint8*& outBuf,const uint8* minColor,const uint8* maxColor)
        {
            uint16 colors[4][4];
            uint32 result = 0;

            colors[0][0] = (maxColor[0] & C565_5_MASK) | (maxColor[0] >> 5);
            colors[0][1] = (maxColor[1] & C565_6_MASK) | (maxColor[1] >> 6);
            colors[0][2] = (maxColor[2] & C565_5_MASK) | (maxColor[2] >> 5);
            colors[1][0] = (minColor[0] & C565_5_MASK) | (minColor[0] >> 5);
            colors[1][1] = (minColor[1] & C565_6_MASK) | (minColor[1] >> 6);
            colors[1][2] = (minColor[2] & C565_5_MASK) | (minColor[2] >> 5);
            colors[2][0] = (2 * colors[0][0] + 1 * colors[1][0]) / 3;
            colors[2][1] = (2 * colors[0][1] + 1 * colors[1][1]) / 3;
            colors[2][2] = (2 * colors[0][2] + 1 * colors[1][2]) / 3;
            colors[3][0] = (1 * colors[0][0] + 2 * colors[1][0]) / 3;
            colors[3][1] = (1 * colors[0][1] + 2 * colors[1][1]) / 3;
            colors[3][2] = (1 * colors[0][2] + 2 * colors[1][2]) / 3;

            for (int i = 15; i >= 0; i--)
            {
                int c0 = colorBlock[i * 4 + 0];
                int c1 = colorBlock[i * 4 + 1];
                int c2 = colorBlock[i * 4 + 2];

                int d0 = abs(colors[0][0] - c0) + abs(colors[0][1] - c1) + abs(colors[0][2] - c2);
                int d1 = abs(colors[1][0] - c0) + abs(colors[1][1] - c1) + abs(colors[1][2] - c2);
                int d2 = abs(colors[2][0] - c0) + abs(colors[2][1] - c1) + abs(colors[2][2] - c2);
                int d3 = abs(colors[3][0] - c0) + abs(colors[3][1] - c1) + abs(colors[3][2] - c2);

                int b0 = d0 > d3;
                int b1 = d1 > d2;
                int b2 = d0 > d2;
                int b3 = d1 > d3;
                int b4 = d2 > d3;

                int x0 = b1 & b2;
                int x1 = b0 & b3;
                int x2 = b0 & b4;

                result |= (x2 | ((x0 | x1) << 1)) << (i << 1);
            }

            emitDoubleWord(outBuf, result);
        }

        /// <summary>
        /// 标量版:把块对齐的 RGBA8 整图压缩为 BC1 块数据
        /// </summary>
        /// <param name="inBuf">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="outBuf">目标块数据缓冲(每块 8 字节)</param>
        /// <param name="width">源图宽度(像素,4 的倍数)</param>
        /// <param name="height">源图高度(像素,4 的倍数)</param>
        void    compressImageBC1(const uint8* inBuf,uint8* outBuf,int width,int height)
        {
            alignas(16) uint8 block[64];
            alignas(16) uint8 minColor[4];
            alignas(16) uint8 maxColor[4];

            for (int j = 0; j < height; j += 4, inBuf += width * 4 * 4)
            {
                for (int i = 0; i < width; i += 4)
                {
                    extractBlock(inBuf + i * 4, width, block);
                    getMinMaxColors(block, minColor, maxColor);
                    emitWord(outBuf, colorTo565(maxColor));
                    emitWord(outBuf, colorTo565(minColor));
                    emitColorIndices(block, outBuf, minColor, maxColor);
                }
            }
        }
#if defined(FEBC1_SSE2_AVAILABLE)
        /// <summary>
        /// SSE2 版 4x4 像素块提取,行为同 extractBlock(源指针需 16 字节对齐)
        /// </summary>
        /// <param name="inPtr">源图起始像素</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="colorBlock">输出块,64 字节 RGBA8</param>
        void    extractBlockSSE2(const uint8* inPtr,int width,uint8* colorBlock)
        {
            const int stride = width * 4;

            _mm_store_si128((__m128i*)colorBlock, _mm_load_si128((__m128i*)inPtr));
            inPtr += stride;

            _mm_store_si128((__m128i*)(colorBlock + 16), _mm_load_si128((__m128i*)inPtr));
            inPtr += stride;

            _mm_store_si128((__m128i*)(colorBlock + 32), _mm_load_si128((__m128i*)inPtr));
            inPtr += stride;

            _mm_store_si128((__m128i*)(colorBlock + 48), _mm_load_si128((__m128i*)inPtr));
        }

        /// <summary>
        /// SSE2 版颜色包围盒端点计算(不含 alpha),行为同 getMinMaxColors
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="minColor">输出最小颜色(4 字节)</param>
        /// <param name="maxColor">输出最大颜色(4 字节)</param>
        void    getMinMaxColorsSSE2(const uint8* colorBlock,uint8* minColor,uint8* maxColor)
        {
            __m128i min = _mm_load_si128((__m128i*)colorBlock);
            __m128i max = _mm_load_si128((__m128i*)colorBlock);
            min = _mm_min_epu8(min, *((__m128i*)(colorBlock + 16)));
            max = _mm_max_epu8(max, *((__m128i*)(colorBlock + 16)));
            min = _mm_min_epu8(min, *((__m128i*)(colorBlock + 32)));
            max = _mm_max_epu8(max, *((__m128i*)(colorBlock + 32)));
            min = _mm_min_epu8(min, *((__m128i*)(colorBlock + 48)));
            max = _mm_max_epu8(max, *((__m128i*)(colorBlock + 48)));

            __m128i minShuf = _mm_shuffle_epi32(min, R_SHUFFLE_D(2, 3, 2, 3));
            __m128i maxShuf = _mm_shuffle_epi32(max, R_SHUFFLE_D(2, 3, 2, 3));
            min     =   _mm_min_epu8(min, minShuf);
            max     =   _mm_max_epu8(max, maxShuf);

            minShuf =   _mm_shufflelo_epi16(min, R_SHUFFLE_D(2, 3, 2, 3));
            maxShuf =   _mm_shufflelo_epi16(max, R_SHUFFLE_D(2, 3, 2, 3));
            min     =   _mm_min_epu8(min, minShuf);
            max     =   _mm_max_epu8(max, maxShuf);

            min     =   _mm_unpacklo_epi8(min, *((__m128i*)k_sse2Byte0));
            max     =   _mm_unpacklo_epi8(max, *((__m128i*)k_sse2Byte0));
            __m128i inset = _mm_sub_epi16(max, min);
            inset   = _mm_srli_epi16(inset, INSET_SHIFT);

            min     =   _mm_add_epi16(min, inset);
            max     =   _mm_sub_epi16(max, inset);

            min     =   _mm_packus_epi16(min, min);
            max     =   _mm_packus_epi16(max, max);
            *((int*)minColor) = _mm_cvtsi128_si32(min);
            *((int*)maxColor) = _mm_cvtsi128_si32(max);
        }

        /// <summary>
        /// SSE2 版颜色索引生成,行为同 emitColorIndices
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="outBuf">输出游标,写入 4 字节索引后前移</param>
        /// <param name="minColor">最小颜色端点</param>
        /// <param name="maxColor">最大颜色端点</param>
        void    emitColorIndicesSSE2(const uint8* colorBlock,uint8*& outBuf,const uint8* minColor,const uint8* maxColor)
        {
            const __m128i RGB565Mask    =   _mm_load_si128((__m128i*)k_sse2ByteColorMask);
            const __m128i zero          =   _mm_setzero_si128();

            __m128i color0  =   _mm_cvtsi32_si128(*((int*)maxColor));
            color0          =   _mm_and_si128(color0, RGB565Mask);
            color0          =   _mm_unpacklo_epi8(color0, zero);
            __m128i redBlue =   _mm_shufflelo_epi16(color0, R_SHUFFLE_D(0, 3, 2, 3));
            __m128i green   =   _mm_shufflelo_epi16(color0, R_SHUFFLE_D(3, 1, 3, 3));
            redBlue         =   _mm_srli_epi16(redBlue, 5);
            green           =   _mm_srli_epi16(green, 6);
            color0          =   _mm_or_si128(color0, redBlue);
            color0          =   _mm_or_si128(color0, green);

            __m128i color1  =   _mm_cvtsi32_si128(*((int*)minColor));
            color1          =   _mm_and_si128(color1, RGB565Mask);
            color1          =   _mm_unpacklo_epi8(color1, zero);
            redBlue         =   _mm_shufflelo_epi16(color1, R_SHUFFLE_D(0, 3, 2, 3));
            green           =   _mm_shufflelo_epi16(color1, R_SHUFFLE_D(3, 1, 3, 3));
            redBlue         =   _mm_srli_epi16(redBlue, 5);
            green           =   _mm_srli_epi16(green, 6);
            color1          =   _mm_or_si128(color1, redBlue);
            color1          =   _mm_or_si128(color1, green);

            __m128i color3  =   _mm_add_epi16(color1, color1);
            color3          =   _mm_add_epi16(color0, color3);
            color3          =   _mm_mulhi_epi16(color3, *((__m128i*)k_sse2WordDivBy3));
            color3          =   _mm_packus_epi16(color3, zero);
            color3          =   _mm_shuffle_epi32(color3, R_SHUFFLE_D(0, 1, 0, 1));

            __m128i color2  =   _mm_add_epi16(color0, color0);
            color2          =   _mm_add_epi16(color2, color1);
            color2          =   _mm_mulhi_epi16(color2, *((__m128i*)k_sse2WordDivBy3));
            color2          =   _mm_packus_epi16(color2, zero);
            color2          =   _mm_shuffle_epi32(color2, R_SHUFFLE_D(0, 1, 0, 1));

            color1          =   _mm_packus_epi16(color1, zero);
            color1          =   _mm_shuffle_epi32(color1, R_SHUFFLE_D(0, 1, 0, 1));

            color0          =   _mm_packus_epi16(color0, zero);
            color0          =   _mm_shuffle_epi32(color0, R_SHUFFLE_D(0, 1, 0, 1));

            __m128i result = zero;
            for (int i = 32; i >= 0; i -= 32)
            {
                __m128i colorHi =   _mm_loadl_epi64((__m128i*)(colorBlock + i));
                colorHi         =   _mm_shuffle_epi32(colorHi, R_SHUFFLE_D(0, 2, 1, 3));
                __m128i colorLo =   _mm_loadl_epi64((__m128i*)(colorBlock + i + 8));
                colorLo         =   _mm_shuffle_epi32(colorLo, R_SHUFFLE_D(0, 2, 1, 3));

                __m128i dHi     =   _mm_sad_epu8(colorHi, color0);
                __m128i dLo     =   _mm_sad_epu8(colorLo, color0);
                __m128i d0      =   _mm_packs_epi32(dHi, dLo);
                dHi = _mm_sad_epu8(colorHi, color1);
                dLo = _mm_sad_epu8(colorLo, color1);
                __m128i d1 = _mm_packs_epi32(dHi, dLo);
                dHi = _mm_sad_epu8(colorHi, color2);
                dLo = _mm_sad_epu8(colorLo, color2);
                __m128i d2 = _mm_packs_epi32(dHi, dLo);
                dHi = _mm_sad_epu8(colorHi, color3);
                dLo = _mm_sad_epu8(colorLo, color3);
                __m128i d3 = _mm_packs_epi32(dHi, dLo);

                colorHi = _mm_loadl_epi64((__m128i*)(colorBlock + i + 16));
                colorHi = _mm_shuffle_epi32(colorHi, R_SHUFFLE_D(0, 2, 1, 3));
                colorLo = _mm_loadl_epi64((__m128i*)(colorBlock + i + 24));
                colorLo = _mm_shuffle_epi32(colorLo, R_SHUFFLE_D(0, 2, 1, 3));

                dHi     =   _mm_sad_epu8(colorHi, color0);
                dLo     =   _mm_sad_epu8(colorLo, color0);
                dLo     =   _mm_packs_epi32(dHi, dLo);
                d0      =   _mm_packs_epi32(d0, dLo);
                dHi     =   _mm_sad_epu8(colorHi, color1);
                dLo     =   _mm_sad_epu8(colorLo, color1);
                dLo     =   _mm_packs_epi32(dHi, dLo);
                d1      =   _mm_packs_epi32(d1, dLo);
                dHi     =   _mm_sad_epu8(colorHi, color2);
                dLo     =   _mm_sad_epu8(colorLo, color2);
                dLo     =   _mm_packs_epi32(dHi, dLo);
                d2      =   _mm_packs_epi32(d2, dLo);
                dHi     =   _mm_sad_epu8(colorHi, color3);
                dLo     =   _mm_sad_epu8(colorLo, color3);
                dLo     =   _mm_packs_epi32(dHi, dLo);
                d3      =   _mm_packs_epi32(d3, dLo);

                __m128i b0 = _mm_cmpgt_epi16(d0, d3);
                __m128i b1 = _mm_cmpgt_epi16(d1, d2);
                __m128i b2 = _mm_cmpgt_epi16(d0, d2);
                __m128i b3 = _mm_cmpgt_epi16(d1, d3);
                __m128i b4 = _mm_cmpgt_epi16(d2, d3);

                __m128i x0 = _mm_and_si128(b2, b1);
                __m128i x1 = _mm_and_si128(b3, b0);
                __m128i x2 = _mm_and_si128(b4, b0);
                __m128i indexBit0 = _mm_or_si128(x0, x1);
                indexBit0 = _mm_and_si128(indexBit0, *((__m128i*)k_sse2Word2));
                __m128i indexBit1 = _mm_and_si128(x2, *((__m128i*)k_sse2Word1));
                __m128i index = _mm_or_si128(indexBit1, indexBit0);

                __m128i indexHi = _mm_shuffle_epi32(index, R_SHUFFLE_D(2, 3, 0, 1));
                indexHi = _mm_unpacklo_epi16(indexHi, *((__m128i*)k_sse2Word0));
                indexHi = _mm_slli_epi32(indexHi, 8);
                __m128i indexLo = _mm_unpacklo_epi16(index, *((__m128i*)k_sse2Word0));
                result = _mm_slli_epi32(result, 16);
                result = _mm_or_si128(result, indexHi);
                result = _mm_or_si128(result, indexLo);
            }

            __m128i result1 = _mm_shuffle_epi32(result, R_SHUFFLE_D(1, 2, 3, 0));
            __m128i result2 = _mm_shuffle_epi32(result, R_SHUFFLE_D(2, 3, 0, 1));
            __m128i result3 = _mm_shuffle_epi32(result, R_SHUFFLE_D(3, 0, 1, 2));
            result1     =   _mm_slli_epi32(result1, 2);
            result2     =   _mm_slli_epi32(result2, 4);
            result3     =   _mm_slli_epi32(result3, 6);
            result      =   _mm_or_si128(result, result1);
            result      =   _mm_or_si128(result, result2);
            result      =   _mm_or_si128(result, result3);

            *((int*)outBuf) = _mm_cvtsi128_si32(result);

            outBuf += 4;
        }

        /// <summary>
        /// SSE2 版整图压缩,参数与结果同 compressImageBC1
        /// </summary>
        /// <param name="inBuf">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="outBuf">目标块数据缓冲(每块 8 字节)</param>
        /// <param name="width">源图宽度(像素,4 的倍数)</param>
        /// <param name="height">源图高度(像素,4 的倍数)</param>
        void    compressImageBC1SSE2(const uint8* inBuf,uint8* outBuf,int width,int height)
        {
            alignas(16) uint8 block[64];
            alignas(16) uint8 minColor[4];
            alignas(16) uint8 maxColor[4];

            for (int j = 0; j < height; j += 4, inBuf += width * 4 * 4)
            {
                for (int i = 0; i < width; i += 4)
                {
                    extractBlockSSE2(inBuf + i * 4, width, block);
                    getMinMaxColorsSSE2(block, minColor, maxColor);
                    emitWord(outBuf, colorTo565(maxColor));
                    emitWord(outBuf, colorTo565(minColor));
                    emitColorIndicesSSE2(block, outBuf, minColor, maxColor);
                }
            }
        }
#endif
        /// <summary>
        /// 把请求的后端解析为当前平台/CPU 真实可用的后端
        /// </summary>
        /// <param name="backend">请求的后端(可为 AUTO 或不可用后端)</param>
        /// <returns>实际执行的后端(不会返回 BACKEND_AUTO)</returns>
        FEBc1::EBackend     resolveBackend(FEBc1::EBackend backend)
        {
            if (backend == FEBc1::BACKEND_SCALAR || backend == FEBc1::BACKEND_SSE2 || backend == FEBc1::BACKEND_AVX2)
            {
                if (FEBc1::isBackendAvailable(backend))
                    return  backend;
            }
            return  FEBc1::bestBackend();
        }

        /// <summary>
        /// 用已解析出的后端编码块对齐(宽高均为 4 的倍数)的 RGBA8 图
        /// </summary>
        /// <param name="backend">已解析出的实际后端(不会为 BACKEND_AUTO)</param>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素,4 的倍数)</param>
        /// <param name="height">源图高度(像素,4 的倍数)</param>
        /// <param name="out">目标块缓冲(每块 8 字节)</param>
        void    encodeAligned(FEBc1::EBackend backend,const uint8* rgba,uint32 width,uint32 height,uint8* out)
        {
            switch (backend)
            {
            case    FEBc1::BACKEND_SSE2:
#if defined(FEBC1_SSE2_AVAILABLE)
                compressImageBC1SSE2(rgba, out, int(width), int(height));
#else
                compressImageBC1(rgba, out, int(width), int(height));
#endif
                break;
            case    FEBc1::BACKEND_AVX2:
#if defined(FEBC1_AVX2_AVAILABLE)
                compressImageBC1AVX2(rgba, out, int(width), int(height));
#else
                compressImageBC1(rgba, out, int(width), int(height));
#endif
                break;
            default:
                compressImageBC1(rgba, out, int(width), int(height));
                break;
            }
        }
    }

    /// <summary>
    /// 该格式是否由本模块处理
    /// </summary>
    /// <param name="fmt">目标块压缩格式</param>
    /// <returns>true:BC1 的四个变体(UNORM/sRGB、RGB/RGBA);false:其它格式</returns>
    bool    FEBc1::isValidFormat(FEFormat fmt)
    {
        switch (fmt)
        {
        case    FMT_BC1_RGB_UNORM:
        case    FMT_BC1_RGB_SRGB:
        case    FMT_BC1_RGBA_UNORM:
        case    FMT_BC1_RGBA_SRGB:
            return  true;
        default:
            return  false;
        }
    }

    /// <summary>
    /// 该格式单块字节数
    /// </summary>
    /// <param name="fmt">块压缩格式</param>
    /// <returns>8;非本模块格式返回 0</returns>
    uint32  FEBc1::blockByteOf(FEFormat fmt)
    {
        return  isValidFormat(fmt) ? BLOCK_BYTES : 0;
    }

    /// <summary>
    /// 该后端在当前平台/CPU 上是否可用
    /// </summary>
    /// <param name="backend">后端(传 BACKEND_AUTO 恒为 true)</param>
    /// <returns>true:可调用对应实现;false:需回退到其它后端</returns>
    bool    FEBc1::isBackendAvailable(EBackend backend)
    {
        switch (backend)
        {
        case    BACKEND_AUTO:
        case    BACKEND_SCALAR:
            return  true;
        case    BACKEND_SSE2:
#if defined(FEBC1_SSE2_AVAILABLE)
            return  true;
#else
            return  false;
#endif
        case    BACKEND_AVX2:
#if defined(FEBC1_AVX2_AVAILABLE)
            /// AVX2 必须做运行期探测(含 OS 对 YMM 上下文的保存能力)
            return  bc1Avx2Supported();
#else
            return  false;
#endif
        default:
            return  false;
        }
    }

    /// <summary>
    /// 当前平台/CPU 上性能最优的可用后端
    /// </summary>
    /// <returns>AVX2(CPU 支持时)→ SSE2 → 标量</returns>
    FEBc1::EBackend    FEBc1::bestBackend()
    {
        if (isBackendAvailable(BACKEND_AVX2))
            return  BACKEND_AVX2;
        if (isBackendAvailable(BACKEND_SSE2))
            return  BACKEND_SSE2;
        return  BACKEND_SCALAR;
    }

    /// <summary>
    /// 后端名称(用于日志/测试输出)
    /// </summary>
    /// <param name="backend">后端</param>
    /// <returns>静态字符串</returns>
    const char* FEBc1::backendName(EBackend backend)
    {
        switch (backend)
        {
        case    BACKEND_AUTO:   return  "Auto";
        case    BACKEND_SCALAR: return  "Scalar";
        case    BACKEND_SSE2:   return  "SSE2";
        case    BACKEND_AVX2:   return  "AVX2";
        default:                return  "Unknown";
        }
    }

    /// <summary>
    /// 整图编码(统一入口,指定后端)
    /// 宽高不是 4 的倍数时先按边缘复制补齐到块对齐,再递归编码
    /// </summary>
    /// <param name="backend">后端;不可用或传 BACKEND_AUTO 时回退到最优可用实现</param>
    /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
    /// <param name="width">源图宽度(像素,&gt;0)</param>
    /// <param name="height">源图高度(像素,&gt;0)</param>
    /// <param name="out">目标块缓冲,大小为 ceil(w/4)*ceil(h/4)*8</param>
    /// <param name="quality">质量参数(BC1 不使用,保留统一签名)</param>
    void    FEBc1::encodeImage(EBackend backend,const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        /// 入参校验:空指针或零尺寸直接返回,不写目标缓冲
        if (rgba == nullptr || out == nullptr || width == 0 || height == 0)
            return;

        /// 后端先解析一次,补齐后的递归调用沿用它,避免重复探测
        const   EBackend    active  =   resolveBackend(backend);

        /// 宽高非 4 的倍数:按边缘复制补齐成 pw x ph 的紧凑 RGBA8,再递归编码
        if ((width & 3) != 0 || (height & 3) != 0)
        {
            const   uint32      pw  =   ((width + 3) / 4) * 4;
            const   uint32      ph  =   ((height + 3) / 4) * 4;

            std::vector<uint8>  padded(size_t(pw) * ph * 4);
            for (uint32 y = 0; y < ph; ++y)
            {
                /// 纵向越界复制最后一行,横向越界复制最后一个有效像素
                const   uint32  sy      =   (std::min)(y, height - 1);
                const   uint8*  srow    =   rgba + size_t(sy) * width * 4;
                uint8*          drow    =   padded.data() + size_t(y) * pw * 4;
                std::memcpy(drow, srow, size_t(width) * 4);
                for (uint32 x = width; x < pw; ++x)
                    std::memcpy(drow + size_t(x) * 4, drow + size_t(width - 1) * 4, 4);
            }

            encodeImage(active, padded.data(), pw, ph, out, quality);
            return;
        }

        /// 已块对齐:块内 extractBlock → 包围盒端点 → 2 个 565 端点 → 索引
        encodeAligned(active, rgba, width, height, out);
    }

    /// <summary>
    /// 单块编码(统一入口,指定后端),等价于 4x4 整图
    /// </summary>
    /// <param name="backend">后端;不可用或传 BACKEND_AUTO 时回退到最优可用实现</param>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(8 字节)</param>
    /// <param name="quality">质量参数(BC1 不使用,保留统一签名)</param>
    void    FEBc1::encodeBlock(EBackend backend,const uint8* block,uint8* out,int quality)
    {
        /// 入参校验:空指针直接返回,不写目标缓冲
        if (block == nullptr || out == nullptr)
            return;

        encodeImage(backend, block, 4, 4, out, quality);
    }

    /// <summary>
    /// 整图编码(自动调度到最优可用后端)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
    /// <param name="width">源图宽度(像素,&gt;0)</param>
    /// <param name="height">源图高度(像素,&gt;0)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数(BC1 不使用,保留统一签名)</param>
    void    FEBc1::encodeImage(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_AUTO, rgba, width, height, out, quality);
    }

    /// <summary>
    /// 单块编码(自动调度到最优可用后端)
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(8 字节)</param>
    /// <param name="quality">质量参数(BC1 不使用,保留统一签名)</param>
    void    FEBc1::encodeBlock(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_AUTO, block, out, quality);
    }

    /// <summary>
    /// 通用 C++ 版整图编码(绕过自动调度)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数(BC1 不使用,保留统一签名)</param>
    void    FEBc1::encodeImageScalar(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_SCALAR, rgba, width, height, out, quality);
    }

    /// <summary>
    /// 通用 C++ 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(8 字节)</param>
    /// <param name="quality">质量参数(BC1 不使用,保留统一签名)</param>
    void    FEBc1::encodeBlockScalar(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_SCALAR, block, out, quality);
    }

#if defined(FEBC1_SSE2_AVAILABLE)
    /// <summary>
    /// SSE2 版整图编码(绕过自动调度)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数(BC1 不使用,保留统一签名)</param>
    void    FEBc1::encodeImageSSE2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_SSE2, rgba, width, height, out, quality);
    }

    /// <summary>
    /// SSE2 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(8 字节)</param>
    /// <param name="quality">质量参数(BC1 不使用,保留统一签名)</param>
    void    FEBc1::encodeBlockSSE2(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_SSE2, block, out, quality);
    }
#endif

#if defined(FEBC1_AVX2_AVAILABLE)
    /// <summary>
    /// AVX2 版整图编码(绕过自动调度)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数(BC1 不使用,保留统一签名)</param>
    void    FEBc1::encodeImageAVX2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_AVX2, rgba, width, height, out, quality);
    }

    /// <summary>
    /// AVX2 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(8 字节)</param>
    /// <param name="quality">质量参数(BC1 不使用,保留统一签名)</param>
    void    FEBc1::encodeBlockAVX2(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_AVX2, block, out, quality);
    }
#endif
}
