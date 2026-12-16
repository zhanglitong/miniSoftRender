// ============================================================================
// FEBc3 - BC3(DXT5)块压缩:标量后端 + SSE2 后端 + 运行时调度
//
// 模块职责
//   把紧凑 RGBA8 像素编码为 BC3 块数据(每 4x4 texel 一块 16 字节),不依赖任何
//   第三方库。本文件包含标量后端、SSE2 后端以及 FEBc3 的全部非 AVX2 成员函数;
//   AVX2 后端放在本文件的 AVX2 段(该段用 pragma GCC target 局部开启指令集),
//   本文件只做前置声明与运行期探测后的分派,因此整个库不要求 CPU 支持 AVX2。
//
// 三套后端(输出逐字节一致,接口签名完全一致)
//   - Scalar:通用 C++,算法基准实现,任何平台可用
//   - SSE2  :alpha 端点与颜色包围盒端点向量化,单块串行(仅 FEBC3_SSE2_AVAILABLE)
//   - AVX2  :同一算法的 256 位实现(仅 FEBC3_AVX2_AVAILABLE,需运行期探测)
//
// 输出布局(每块 16 字节,小端)
//   [0]     最大 alpha 端点
//   [1]     最小 alpha 端点
//   [2..7]  16 个 3bit alpha 索引(alpha 样本 i 占第 3i..3i+2 位)
//   [8..9]  最大端点 RGB565 | [10..11] 最小端点 RGB565
//   [12..15]16 个 2bit 颜色索引(像素 i 的索引占第 2i..2i+1 位,像素 0 在最低位)
//
// 本模块与 FEBc1 / FEBc2 / FEBc4 / FEBc5 完全独立:alpha 量化、端点搜索、索引
// 匹配与各后端实现都在各自文件内,互不包含、互不调用。
// ============================================================================

#include    "FEBc3.h"

#include    <cstring>
#include    <cmath>
#include    <vector>
#include    <algorithm>

#if defined(FEBC3_SSE2_AVAILABLE)
    #include    <emmintrin.h>
#endif

#if defined(FEBC3_AVX2_AVAILABLE)
    #include    <immintrin.h>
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
#if defined(FEBC3_AVX2_AVAILABLE)
    /// <summary>
    /// AVX2 后端的运行期探测(实现在本文件的 AVX2 段,结果内部缓存)
    /// </summary>
    /// <returns>true:可进入 AVX2 入口;false:回退 SSE2 或标量实现</returns>
    bool    bc3Avx2Supported();

    /// <summary>
    /// AVX2 版整图编码(实现在本文件的 AVX2 段)
    /// 调用前必须确认 bc3Avx2Supported() 为 true
    /// </summary>
    /// <param name="inBuf">源图 RGBA8 紧凑像素(行距 width*4)</param>
    /// <param name="outBuf">目标块数据缓冲(每块 16 字节)</param>
    /// <param name="width">源图宽度(像素,4 的倍数)</param>
    /// <param name="height">源图高度(像素,4 的倍数)</param>
    void    compressImageBC3AVX2(const uint8* inBuf,uint8* outBuf,int width,int height);
#endif

    namespace
    {
#if defined(FEBC3_SSE2_AVAILABLE)
        /// <summary>
        /// SSE2 常量表:全 0 / 全 1 / 全 2 / 全 7 字节向量
        /// </summary>
        alignas(16) static const uint8  k_sse2Byte0[16] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
        alignas(16) static const uint8  k_sse2Byte1[16] = { 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01 };
        alignas(16) static const uint8  k_sse2Byte2[16] = { 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02 };
        alignas(16) static const uint8  k_sse2Byte7[16] = { 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07 };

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
        /// 整数除法的 mulhi 魔数:65536/3+1、65536/7+1、65536/14+1,
        /// 与标量的整数除法和“alpha 中点 mid = (max-min)/(2*7)”逐位一致
        /// </summary>
        alignas(16) static const uint16 k_sse2WordDivBy3[8] = { (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1, (1 << 16) / 3 + 1 };
        alignas(16) static const uint16 k_sse2WordDivBy7[8] = { (1 << 16) / 7 + 1, (1 << 16) / 7 + 1, (1 << 16) / 7 + 1, (1 << 16) / 7 + 1, (1 << 16) / 7 + 1, (1 << 16) / 7 + 1, (1 << 16) / 7 + 1, (1 << 16) / 7 + 1 };
        alignas(16) static const uint16 k_sse2WordDivBy14[8] = { (1 << 16) / 14 + 1, (1 << 16) / 14 + 1, (1 << 16) / 14 + 1, (1 << 16) / 14 + 1, (1 << 16) / 14 + 1, (1 << 16) / 14 + 1, (1 << 16) / 14 + 1, (1 << 16) / 14 + 1 };

        /// <summary>
        /// alpha 阈值插值的端点权重表:ab2..ab4 用 6/5/4 配 1/2/3,ab5..ab7 用 1/2/3 配 6/5/4
        /// </summary>
        alignas(16) static const uint16 k_sse2WordScale66554400[8] = { 6, 6, 5, 5, 4, 4, 0, 0 };
        alignas(16) static const uint16 k_sse2WordScale11223300[8] = { 1, 1, 2, 2, 3, 3, 0, 0 };

        /// <summary>
        /// 3bit alpha 索引的 8 组打包掩码:每个 64 位通道掩出 8 个索引
        /// </summary>
        alignas(16) static const uint32 k_sse2DwordAlphaBitMask0[4] = { 7 << 0, 0, 7 << 0, 0 };
        alignas(16) static const uint32 k_sse2DwordAlphaBitMask1[4] = { 7 << 3, 0, 7 << 3, 0 };
        alignas(16) static const uint32 k_sse2DwordAlphaBitMask2[4] = { 7 << 6, 0, 7 << 6, 0 };
        alignas(16) static const uint32 k_sse2DwordAlphaBitMask3[4] = { 7 << 9, 0, 7 << 9, 0 };
        alignas(16) static const uint32 k_sse2DwordAlphaBitMask4[4] = { 7 << 12, 0, 7 << 12, 0 };
        alignas(16) static const uint32 k_sse2DwordAlphaBitMask5[4] = { 7 << 15, 0, 7 << 15, 0 };
        alignas(16) static const uint32 k_sse2DwordAlphaBitMask6[4] = { 7 << 18, 0, 7 << 18, 0 };
        alignas(16) static const uint32 k_sse2DwordAlphaBitMask7[4] = { 7 << 21, 0, 7 << 21, 0 };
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
        /// 计算颜色块的包围盒端点(含 alpha,BC3 的 alpha 与颜色共用同一次收拢)
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="minColor">输出最小颜色(4 字节,第 4 字节为最小 alpha)</param>
        /// <param name="maxColor">输出最大颜色(4 字节,第 4 字节为最大 alpha)</param>
        void    getMinMaxColorsWithAlpha(const uint8* colorBlock,uint8* minColor,uint8* maxColor)
        {
            int i;
            uint8 inset[4];

            minColor[0] = minColor[1] = minColor[2] = minColor[3] = 255;
            maxColor[0] = maxColor[1] = maxColor[2] = maxColor[3] = 0;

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
                if (colorBlock[i * 4 + 3] < minColor[3])
                {
                    minColor[3] = colorBlock[i * 4 + 3];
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
                if (colorBlock[i * 4 + 3] > maxColor[3])
                {
                    maxColor[3] = colorBlock[i * 4 + 3];
                }
            }

            inset[0] = (maxColor[0] - minColor[0]) >> INSET_SHIFT;
            inset[1] = (maxColor[1] - minColor[1]) >> INSET_SHIFT;
            inset[2] = (maxColor[2] - minColor[2]) >> INSET_SHIFT;
            inset[3] = (maxColor[3] - minColor[3]) >> INSET_SHIFT;

            minColor[0] = (minColor[0] + inset[0] <= 255) ? minColor[0] + inset[0] : 255;
            minColor[1] = (minColor[1] + inset[1] <= 255) ? minColor[1] + inset[1] : 255;
            minColor[2] = (minColor[2] + inset[2] <= 255) ? minColor[2] + inset[2] : 255;
            minColor[3] = (minColor[3] + inset[3] <= 255) ? minColor[3] + inset[3] : 255;

            maxColor[0] = (maxColor[0] >= inset[0]) ? maxColor[0] - inset[0] : 0;
            maxColor[1] = (maxColor[1] >= inset[1]) ? maxColor[1] - inset[1] : 0;
            maxColor[2] = (maxColor[2] >= inset[2]) ? maxColor[2] - inset[2] : 0;
            maxColor[3] = (maxColor[3] >= inset[3]) ? maxColor[3] - inset[3] : 0;
        }

        /// <summary>
        /// 按 alpha 端点生成 16 像素的 3bit alpha 索引
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="outBuf">输出游标,写入 6 字节索引后前移</param>
        /// <param name="minAlpha">最小 alpha 端点</param>
        /// <param name="maxAlpha">最大 alpha 端点</param>
        void    emitAlphaIndices(const uint8* colorBlock,uint8*& outBuf,const uint8 minAlpha,const uint8 maxAlpha)
        {
            assert(maxAlpha >= minAlpha);

            uint8 indices[16];

            uint8 mid = (maxAlpha - minAlpha) / (2 * 7);

            uint8 ab1 = minAlpha + mid;
            uint8 ab2 = (6 * maxAlpha + 1 * minAlpha) / 7 + mid;
            uint8 ab3 = (5 * maxAlpha + 2 * minAlpha) / 7 + mid;
            uint8 ab4 = (4 * maxAlpha + 3 * minAlpha) / 7 + mid;
            uint8 ab5 = (3 * maxAlpha + 4 * minAlpha) / 7 + mid;
            uint8 ab6 = (2 * maxAlpha + 5 * minAlpha) / 7 + mid;
            uint8 ab7 = (1 * maxAlpha + 6 * minAlpha) / 7 + mid;

            colorBlock += 3;

            for (int i = 0; i < 16; i++)
            {
                uint8 a = colorBlock[i * 4];
                int b1 = (a <= ab1);
                int b2 = (a <= ab2);
                int b3 = (a <= ab3);
                int b4 = (a <= ab4);
                int b5 = (a <= ab5);
                int b6 = (a <= ab6);
                int b7 = (a <= ab7);
                int index = (b1 + b2 + b3 + b4 + b5 + b6 + b7 + 1) & 7;
                indices[i] = uint8(index ^ (2 > index));
            }

            emitByte(outBuf, (indices[0] >> 0) | (indices[1] << 3) | (indices[2] << 6));
            emitByte(outBuf, (indices[2] >> 2) | (indices[3] << 1) | (indices[4] << 4) | (indices[ 5] << 7));
            emitByte(outBuf, (indices[5] >> 1) | (indices[6] << 2) | (indices[7] << 5));
            emitByte(outBuf, (indices[8] >> 0) | (indices[9] << 3) | (indices[10] << 6));
            emitByte(outBuf, (indices[10] >> 2) | (indices[11] << 1) | (indices[12] << 4) | (indices[13] << 7));
            emitByte(outBuf, (indices[13] >> 1) | (indices[14] << 2) | (indices[15] << 5));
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
        /// 标量版:把块对齐的 RGBA8 整图压缩为 BC3 块数据
        /// </summary>
        /// <param name="inBuf">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="outBuf">目标块数据缓冲(每块 16 字节)</param>
        /// <param name="width">源图宽度(像素,4 的倍数)</param>
        /// <param name="height">源图高度(像素,4 的倍数)</param>
        void    compressImageBC3(const uint8* inBuf,uint8* outBuf,int width,int height)
        {
            alignas(16) uint8 block[64];
            alignas(16) uint8 minColor[4];
            alignas(16) uint8 maxColor[4];

            for (int j = 0; j < height; j += 4, inBuf += width * 4 * 4)
            {
                for (int i = 0; i < width; i += 4)
                {
                    extractBlock(inBuf + i * 4, width, block);
                    getMinMaxColorsWithAlpha(block, minColor, maxColor);
                    emitByte(outBuf, maxColor[3]);
                    emitByte(outBuf, minColor[3]);
                    emitAlphaIndices(block, outBuf, minColor[3], maxColor[3]);
                    emitWord(outBuf, colorTo565(maxColor));
                    emitWord(outBuf, colorTo565(minColor));
                    emitColorIndices(block, outBuf, minColor, maxColor);
                }
            }
        }
#if defined(FEBC3_SSE2_AVAILABLE)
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
        /// SSE2 版颜色包围盒端点计算(4 通道一起算,含 alpha),行为同 getMinMaxColorsWithAlpha
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="minColor">输出最小颜色(4 字节,第 4 字节为最小 alpha)</param>
        /// <param name="maxColor">输出最大颜色(4 字节,第 4 字节为最大 alpha)</param>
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
        /// SSE2 版 alpha 索引生成,行为同 emitAlphaIndices
        /// 先取 16 个 alpha 打包到低 16 字节,再用 7 个阈值做无符号字节比较逐级累加
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="outBuf">输出游标,写入 6 字节索引后前移</param>
        /// <param name="minAlpha">最小 alpha 端点</param>
        /// <param name="maxAlpha">最大 alpha 端点</param>
        void    emitAlphaIndicesSSE2(const uint8* colorBlock,uint8*& outBuf,const uint8 minAlpha,const uint8 maxAlpha)
        {
            __m128i alpha1 = _mm_load_si128((__m128i*)colorBlock);
            alpha1 = _mm_srli_epi32(alpha1, 24);
            __m128i alpha2 = _mm_load_si128((__m128i*)(colorBlock + 16));
            alpha2 = _mm_srli_epi32(alpha2, 24);
            alpha1 = _mm_packus_epi16(alpha1, alpha2);

            __m128i alpha3 = _mm_load_si128((__m128i*)(colorBlock + 32));
            alpha3 = _mm_srli_epi32(alpha3, 24);
            __m128i alpha4 = _mm_load_si128((__m128i*)(colorBlock + 48));
            alpha4 = _mm_srli_epi32(alpha4, 24);
            alpha3 = _mm_packus_epi16(alpha3, alpha4);

            __m128i alpha = _mm_packus_epi16(alpha1, alpha3);

            __m128i max = _mm_cvtsi32_si128(maxAlpha);
            max = _mm_shufflelo_epi16(max, R_SHUFFLE_D(0, 0, 0, 0));
            max = _mm_shuffle_epi32(max, R_SHUFFLE_D(0, 0, 0, 0));

            __m128i min = _mm_cvtsi32_si128(minAlpha);
            min = _mm_shufflelo_epi16(min, R_SHUFFLE_D(0, 0, 0, 0));
            min = _mm_shuffle_epi32(min, R_SHUFFLE_D(0, 0, 0, 0));

            __m128i mid = _mm_sub_epi16(max, min);
            mid = _mm_mulhi_epi16(mid, *((__m128i*)k_sse2WordDivBy14));

            __m128i ab1 = min;
            ab1 = _mm_add_epi16(ab1, mid);
            ab1 = _mm_packus_epi16(ab1, ab1);

            __m128i max456 = _mm_mullo_epi16(max, *((__m128i*)k_sse2WordScale66554400));
            __m128i min123 = _mm_mullo_epi16(min, *((__m128i*)k_sse2WordScale11223300));
            __m128i ab234 = _mm_add_epi16(max456, min123);
            ab234 = _mm_mulhi_epi16(ab234, *((__m128i*)k_sse2WordDivBy7));
            ab234 = _mm_add_epi16(ab234, mid);
            __m128i ab2 = _mm_shuffle_epi32(ab234, R_SHUFFLE_D(0, 0, 0, 0));
            ab2 = _mm_packus_epi16(ab2, ab2);
            __m128i ab3 = _mm_shuffle_epi32(ab234, R_SHUFFLE_D(1, 1, 1, 1));
            ab3 = _mm_packus_epi16(ab3, ab3);
            __m128i ab4 = _mm_shuffle_epi32(ab234, R_SHUFFLE_D(2, 2, 2, 2));
            ab4 = _mm_packus_epi16(ab4, ab4);

            __m128i max123 = _mm_mullo_epi16(max, *((__m128i*)k_sse2WordScale11223300));
            __m128i min456 = _mm_mullo_epi16(min, *((__m128i*)k_sse2WordScale66554400));
            __m128i ab567 = _mm_add_epi16(max123, min456);
            ab567 = _mm_mulhi_epi16(ab567, *((__m128i*)k_sse2WordDivBy7));
            ab567 = _mm_add_epi16(ab567, mid);
            __m128i ab5 = _mm_shuffle_epi32(ab567, R_SHUFFLE_D(2, 2, 2, 2));
            ab5 = _mm_packus_epi16(ab5, ab5);
            __m128i ab6 = _mm_shuffle_epi32(ab567, R_SHUFFLE_D(1, 1, 1, 1));
            ab6 = _mm_packus_epi16(ab6, ab6);
            __m128i ab7 = _mm_shuffle_epi32(ab567, R_SHUFFLE_D(0, 0, 0, 0));
            ab7 = _mm_packus_epi16(ab7, ab7);

            __m128i b1 = _mm_min_epu8(ab1, alpha);
            b1 = _mm_cmpeq_epi8(b1, alpha);
            b1 = _mm_and_si128(b1, *((__m128i*)k_sse2Byte1));
            __m128i b2 = _mm_min_epu8(ab2, alpha);
            b2 = _mm_cmpeq_epi8(b2, alpha);
            b2 = _mm_and_si128(b2, *((__m128i*)k_sse2Byte1));
            __m128i b3 = _mm_min_epu8(ab3, alpha);
            b3 = _mm_cmpeq_epi8(b3, alpha);
            b3 = _mm_and_si128(b3, *((__m128i*)k_sse2Byte1));
            __m128i b4 = _mm_min_epu8(ab4, alpha);
            b4 = _mm_cmpeq_epi8(b4, alpha);
            b4 = _mm_and_si128(b4, *((__m128i*)k_sse2Byte1));
            __m128i b5 = _mm_min_epu8(ab5, alpha);
            b5 = _mm_cmpeq_epi8(b5, alpha);
            b5 = _mm_and_si128(b5, *((__m128i*)k_sse2Byte1));
            __m128i b6 = _mm_min_epu8(ab6, alpha);
            b6 = _mm_cmpeq_epi8(b6, alpha);
            b6 = _mm_and_si128(b6, *((__m128i*)k_sse2Byte1));
            __m128i b7 = _mm_min_epu8(ab7, alpha);
            b7 = _mm_cmpeq_epi8(b7, alpha);
            b7 = _mm_and_si128(b7, *((__m128i*)k_sse2Byte1));

            __m128i index = _mm_adds_epu8(b1, b2);
            index = _mm_adds_epu8(index, b3);
            index = _mm_adds_epu8(index, b4);
            index = _mm_adds_epu8(index, b5);
            index = _mm_adds_epu8(index, b6);
            index = _mm_adds_epu8(index, b7);

            __m128i byte1 = _mm_load_si128((__m128i*)k_sse2Byte1);
            index = _mm_adds_epu8(index, byte1);
            __m128i byte7 = _mm_load_si128((__m128i*)k_sse2Byte7);
            index = _mm_and_si128(index, byte7);
            __m128i byte2 = _mm_load_si128((__m128i*)k_sse2Byte2);
            __m128i swapMinMax = _mm_cmpgt_epi8(byte2, index);
            swapMinMax = _mm_and_si128(swapMinMax, byte1);
            index = _mm_xor_si128(index, swapMinMax);

            __m128i alphaBitMask0 = _mm_load_si128((__m128i*)k_sse2DwordAlphaBitMask0);
            __m128i index0 = _mm_and_si128(index, alphaBitMask0);
            __m128i index1 = _mm_srli_epi64(index, 8 - 3);
            __m128i alphaBitMask1 = _mm_load_si128((__m128i*)k_sse2DwordAlphaBitMask1);
            index1 = _mm_and_si128(index1, alphaBitMask1);
            __m128i index2 = _mm_srli_epi64(index, 16 - 6);
            __m128i alphaBitMask2 = _mm_load_si128((__m128i*)k_sse2DwordAlphaBitMask2);
            index2 = _mm_and_si128(index2, alphaBitMask2);
            __m128i index3 = _mm_srli_epi64(index, 24 - 9);
            __m128i alphaBitMask3 = _mm_load_si128((__m128i*)k_sse2DwordAlphaBitMask3);
            index3 = _mm_and_si128(index3, alphaBitMask3);
            __m128i index4 = _mm_srli_epi64(index, 32 - 12);
            __m128i alphaBitMask4 = _mm_load_si128((__m128i*)k_sse2DwordAlphaBitMask4);
            index4 = _mm_and_si128(index4, alphaBitMask4);
            __m128i index5 = _mm_srli_epi64(index, 40 - 15);
            __m128i alphaBitMask5 = _mm_load_si128((__m128i*)k_sse2DwordAlphaBitMask5);
            index5 = _mm_and_si128(index5, alphaBitMask5);
            __m128i index6 = _mm_srli_epi64(index, 48 - 18);
            __m128i alphaBitMask6 = _mm_load_si128((__m128i*)k_sse2DwordAlphaBitMask6);
            index6 = _mm_and_si128(index6, alphaBitMask6);
            __m128i index7 = _mm_srli_epi64(index, 56 - 21);
            __m128i alphaBitMask7 = _mm_load_si128((__m128i*)k_sse2DwordAlphaBitMask7);
            index7 = _mm_and_si128(index7, alphaBitMask7);
            index = _mm_or_si128(index0, index1);
            index = _mm_or_si128(index, index2);
            index = _mm_or_si128(index, index3);
            index = _mm_or_si128(index, index4);
            index = _mm_or_si128(index, index5);
            index = _mm_or_si128(index, index6);
            index = _mm_or_si128(index, index7);

            *((int*)outBuf) = _mm_cvtsi128_si32(index);
            index = _mm_shuffle_epi32(index, R_SHUFFLE_D(2, 3, 0, 1));
            *((int*)(outBuf + 3)) = _mm_cvtsi128_si32(index);

            outBuf += 6;
        }

        /// <summary>
        /// SSE2 版整图压缩,参数与结果同 compressImageBC3
        /// </summary>
        /// <param name="inBuf">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="outBuf">目标块数据缓冲(每块 16 字节)</param>
        /// <param name="width">源图宽度(像素,4 的倍数)</param>
        /// <param name="height">源图高度(像素,4 的倍数)</param>
        void    compressImageBC3SSE2(const uint8* inBuf,uint8* outBuf,int width,int height)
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
                    emitByte(outBuf, maxColor[3]);
                    emitByte(outBuf, minColor[3]);
                    emitAlphaIndicesSSE2(block, outBuf, minColor[3], maxColor[3]);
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
        FEBc3::EBackend     resolveBackend(FEBc3::EBackend backend)
        {
            if (backend == FEBc3::BACKEND_SCALAR || backend == FEBc3::BACKEND_SSE2 || backend == FEBc3::BACKEND_AVX2)
            {
                if (FEBc3::isBackendAvailable(backend))
                    return  backend;
            }
            return  FEBc3::bestBackend();
        }

        /// <summary>
        /// 用已解析出的后端编码块对齐(宽高均为 4 的倍数)的 RGBA8 图
        /// </summary>
        /// <param name="backend">已解析出的实际后端(不会为 BACKEND_AUTO)</param>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素,4 的倍数)</param>
        /// <param name="height">源图高度(像素,4 的倍数)</param>
        /// <param name="out">目标块缓冲(每块 16 字节)</param>
        void    encodeAligned(FEBc3::EBackend backend,const uint8* rgba,uint32 width,uint32 height,uint8* out)
        {
            switch (backend)
            {
            case    FEBc3::BACKEND_SSE2:
#if defined(FEBC3_SSE2_AVAILABLE)
                compressImageBC3SSE2(rgba, out, int(width), int(height));
#else
                compressImageBC3(rgba, out, int(width), int(height));
#endif
                break;
            case    FEBc3::BACKEND_AVX2:
#if defined(FEBC3_AVX2_AVAILABLE)
                compressImageBC3AVX2(rgba, out, int(width), int(height));
#else
                compressImageBC3(rgba, out, int(width), int(height));
#endif
                break;
            default:
                compressImageBC3(rgba, out, int(width), int(height));
                break;
            }
        }
    }

    /// <summary>
    /// 该格式是否由本模块处理
    /// </summary>
    /// <param name="fmt">目标块压缩格式</param>
    /// <returns>true:BC3 的 UNORM/sRGB 两个变体;false:其它格式</returns>
    bool    FEBc3::isValidFormat(FEFormat fmt)
    {
        switch (fmt)
        {
        case    FMT_BC3_UNORM:
        case    FMT_BC3_SRGB:
            return  true;
        default:
            return  false;
        }
    }

    /// <summary>
    /// 该格式单块字节数
    /// </summary>
    /// <param name="fmt">块压缩格式</param>
    /// <returns>16;非本模块格式返回 0</returns>
    uint32  FEBc3::blockByteOf(FEFormat fmt)
    {
        return  isValidFormat(fmt) ? BLOCK_BYTES : 0;
    }

    /// <summary>
    /// 该后端在当前平台/CPU 上是否可用
    /// </summary>
    /// <param name="backend">后端(传 BACKEND_AUTO 恒为 true)</param>
    /// <returns>true:可调用对应实现;false:需回退到其它后端</returns>
    bool    FEBc3::isBackendAvailable(EBackend backend)
    {
        switch (backend)
        {
        case    BACKEND_AUTO:
        case    BACKEND_SCALAR:
            return  true;
        case    BACKEND_SSE2:
#if defined(FEBC3_SSE2_AVAILABLE)
            return  true;
#else
            return  false;
#endif
        case    BACKEND_AVX2:
#if defined(FEBC3_AVX2_AVAILABLE)
            /// AVX2 必须做运行期探测(含 OS 对 YMM 上下文的保存能力)
            return  bc3Avx2Supported();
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
    FEBc3::EBackend    FEBc3::bestBackend()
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
    const char* FEBc3::backendName(EBackend backend)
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
    /// <param name="out">目标块缓冲,大小为 ceil(w/4)*ceil(h/4)*16</param>
    /// <param name="quality">质量参数(BC3 不使用,保留统一签名)</param>
    void    FEBc3::encodeImage(EBackend backend,const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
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

        /// 已块对齐:块内 extractBlock → 含 alpha 的包围盒端点 → 2 个 alpha 端点
        /// → 6 字节 alpha 索引 → 2 个 565 端点 → 4 字节颜色索引
        encodeAligned(active, rgba, width, height, out);
    }

    /// <summary>
    /// 单块编码(统一入口,指定后端),等价于 4x4 整图
    /// </summary>
    /// <param name="backend">后端;不可用或传 BACKEND_AUTO 时回退到最优可用实现</param>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数(BC3 不使用,保留统一签名)</param>
    void    FEBc3::encodeBlock(EBackend backend,const uint8* block,uint8* out,int quality)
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
    /// <param name="quality">质量参数(BC3 不使用,保留统一签名)</param>
    void    FEBc3::encodeImage(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_AUTO, rgba, width, height, out, quality);
    }

    /// <summary>
    /// 单块编码(自动调度到最优可用后端)
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数(BC3 不使用,保留统一签名)</param>
    void    FEBc3::encodeBlock(const uint8* block,uint8* out,int quality)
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
    /// <param name="quality">质量参数(BC3 不使用,保留统一签名)</param>
    void    FEBc3::encodeImageScalar(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_SCALAR, rgba, width, height, out, quality);
    }

    /// <summary>
    /// 通用 C++ 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数(BC3 不使用,保留统一签名)</param>
    void    FEBc3::encodeBlockScalar(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_SCALAR, block, out, quality);
    }

#if defined(FEBC3_SSE2_AVAILABLE)
    /// <summary>
    /// SSE2 版整图编码(绕过自动调度)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数(BC3 不使用,保留统一签名)</param>
    void    FEBc3::encodeImageSSE2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_SSE2, rgba, width, height, out, quality);
    }

    /// <summary>
    /// SSE2 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数(BC3 不使用,保留统一签名)</param>
    void    FEBc3::encodeBlockSSE2(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_SSE2, block, out, quality);
    }
#endif

#if defined(FEBC3_AVX2_AVAILABLE)
    /// <summary>
    /// AVX2 版整图编码(绕过自动调度)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数(BC3 不使用,保留统一签名)</param>
    void    FEBc3::encodeImageAVX2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_AVX2, rgba, width, height, out, quality);
    }

    /// <summary>
    /// AVX2 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数(BC3 不使用,保留统一签名)</param>
    void    FEBc3::encodeBlockAVX2(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_AVX2, block, out, quality);
    }
#endif

#if defined(FEBC3_AVX2_AVAILABLE)
    // AVX2 实现已并入本文件:GCC/Clang 需函数级目标特性,用 pragma 包住整段;MSVC 不校验 intrinsic 的目标特性
    #if defined(__clang__)
        #pragma clang attribute push (__attribute__((target("avx2"))), apply_to = function)
    #elif defined(__GNUC__)
        #pragma GCC push_options
        #pragma GCC target("avx2")
    #endif

    namespace
    {
        /// <summary>
        /// 3bit alpha 索引的 8 组打包掩码:与 SSE2 版同构,每个 64 位通道掩出 8 个索引
        /// </summary>
        alignas(16) static const uint32 AVX2_alphaBitMask0[4] = { 7 << 0, 0, 7 << 0, 0 };
        alignas(16) static const uint32 AVX2_alphaBitMask1[4] = { 7 << 3, 0, 7 << 3, 0 };
        alignas(16) static const uint32 AVX2_alphaBitMask2[4] = { 7 << 6, 0, 7 << 6, 0 };
        alignas(16) static const uint32 AVX2_alphaBitMask3[4] = { 7 << 9, 0, 7 << 9, 0 };
        alignas(16) static const uint32 AVX2_alphaBitMask4[4] = { 7 << 12, 0, 7 << 12, 0 };
        alignas(16) static const uint32 AVX2_alphaBitMask5[4] = { 7 << 15, 0, 7 << 15, 0 };
        alignas(16) static const uint32 AVX2_alphaBitMask6[4] = { 7 << 18, 0, 7 << 18, 0 };
        alignas(16) static const uint32 AVX2_alphaBitMask7[4] = { 7 << 21, 0, 7 << 21, 0 };

        /// <summary>
        /// 本编译单元内的 1 字节输出:与 emitByte 逐字节等价,
        /// 但可被内联进整图循环,省掉每个块 2 次跨编译单元调用的开销
        /// </summary>
        /// <param name="dest">输出游标,写入后前移</param>
        /// <param name="b">写入值</param>
        inline  void    storeByte(uint8*& dest,uint8 b)
        {
            dest[0] =   b;
            dest    +=  1;
        }

        /// <summary>
        /// 本编译单元内的 2 字节小端输出:与 emitWord 逐字节等价
        /// </summary>
        /// <param name="dest">输出游标,写入后前移</param>
        /// <param name="s">写入值</param>
        inline  void    storeWord(uint8*& dest,uint16 s)
        {
            dest[0] =   (s >> 0) & 255;
            dest[1] =   (s >> 8) & 255;
            dest    +=  2;
        }

        /// <summary>
        /// 本编译单元内的 RGB565 打包:与 colorTo565 逐字节等价
        /// </summary>
        /// <param name="color">4 字节颜色</param>
        /// <returns>RGB565 编码</returns>
        inline  uint16  packColor565(const uint8* color)
        {
            return  uint16(((color[0] >> 3) << 11) | ((color[1] >> 2) << 5) | (color[2] >> 3));
        }

        /// <summary>
        /// RGB565 位扩展:与标量/SSE2 完全一致,把高 5/6 位复制到低位
        /// </summary>
        /// <param name="color">4 字节端点颜色</param>
        /// <returns>打包为 0x00BBGGRR 的扩展颜色(alpha 字节为 0)</returns>
        inline  uint32  expandColor565(const uint8* color)
        {
            const   uint32  r   =   uint32((color[0] & 0xF8) | (color[0] >> 5));
            const   uint32  g   =   uint32((color[1] & 0xFC) | (color[1] >> 6));
            const   uint32  b   =   uint32((color[2] & 0xF8) | (color[2] >> 5));
            return  r | (g << 8) | (b << 16);
        }

        /// <summary>
        /// 8 像素与同一候选色的 RGB 曼哈顿距离(每像素一个 32 位通道)
        /// Alpha 通道在两侧都置 0,不参与距离,与标量只比较 RGB 的语义一致
        /// </summary>
        /// <param name="pixels">8 个像素的 RGBA8 数据(alpha 已掩掉)</param>
        /// <param name="color">候选色(8 个 32 位通道重复同一 0x00BBGGRR)</param>
        /// <param name="ones8">全 1 字节向量,用于字节配对求和</param>
        /// <param name="ones16">全 1 字向量,用于把字配对求和</param>
        /// <returns>8 个 32 位距离</returns>
        inline  __m256i colorDistance(__m256i pixels,__m256i color,__m256i ones8,__m256i ones16)
        {
            /// 无符号字节做差取绝对值,再两级配对求和:字节→字→双字
            const   __m256i diff    =   _mm256_sub_epi8(_mm256_max_epu8(pixels,color),
                                                        _mm256_min_epu8(pixels,color));
            return  _mm256_madd_epi16(_mm256_maddubs_epi16(diff,ones8),ones16);
        }

        /// <summary>
        /// 求 4x4 块逐通道最小/最大值(结果位于 128 位寄存器低 4 字节)
        /// 256 位归约后每字节对应“字节位置 mod 16”,还必须再用两步 128 位洗牌
        /// 把 16 字节压到 4 字节,才得到逐通道(R/G/B/A)的最小/最大值
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="min">输出逐通道最小值</param>
        /// <param name="max">输出逐通道最大值</param>
        inline  void    blockMinMax(const uint8* colorBlock,__m128i& min,__m128i& max)
        {
            /// 64 字节分两批 256 位归约,再合并两个 128 位通道
            const   __m256i a   =   _mm256_loadu_si256((const __m256i*)(colorBlock));
            const   __m256i b   =   _mm256_loadu_si256((const __m256i*)(colorBlock + 32));
            const   __m256i mn  =   _mm256_min_epu8(a,b);
            const   __m256i mx  =   _mm256_max_epu8(a,b);

            min =   _mm_min_epu8(_mm256_castsi256_si128(mn),_mm256_extracti128_si256(mn,1));
            max =   _mm_max_epu8(_mm256_castsi256_si128(mx),_mm256_extracti128_si256(mx,1));

            /// 16 字节 → 8 字节(双字两两合并)→ 4 字节(低 4 个字两两合并)
            const   __m128i minShuf1    =   _mm_shuffle_epi32(min,R_SHUFFLE_D(2,3,2,3));
            const   __m128i maxShuf1    =   _mm_shuffle_epi32(max,R_SHUFFLE_D(2,3,2,3));
            min =   _mm_min_epu8(min,minShuf1);
            max =   _mm_max_epu8(max,maxShuf1);

            const   __m128i minShuf2    =   _mm_shufflelo_epi16(min,R_SHUFFLE_D(2,3,2,3));
            const   __m128i maxShuf2    =   _mm_shufflelo_epi16(max,R_SHUFFLE_D(2,3,2,3));
            min =   _mm_min_epu8(min,minShuf2);
            max =   _mm_max_epu8(max,maxShuf2);
        }

        /// <summary>
        /// 端点按 INSET_SHIFT 向内收拢后写出 4 字节(与标量算式一致,含 alpha 通道)
        /// </summary>
        /// <param name="min">逐通道最小值</param>
        /// <param name="max">逐通道最大值</param>
        /// <param name="minColor">输出最小端点(4 字节,第 4 字节为最小 alpha)</param>
        /// <param name="maxColor">输出最大端点(4 字节,第 4 字节为最大 alpha)</param>
        inline  void    insetEndpoints(__m128i min,__m128i max,uint8* minColor,uint8* maxColor)
        {
            const   __m128i zero    =   _mm_setzero_si128();
            __m128i         inset   =   _mm_sub_epi16(_mm_unpacklo_epi8(max,zero),
                                                      _mm_unpacklo_epi8(min,zero));
            inset   =   _mm_srli_epi16(inset,INSET_SHIFT);
            min     =   _mm_add_epi16(_mm_unpacklo_epi8(min,zero),inset);
            max     =   _mm_sub_epi16(_mm_unpacklo_epi8(max,zero),inset);
            min     =   _mm_packus_epi16(min,min);
            max     =   _mm_packus_epi16(max,max);

            /// 收拢后必然落在 [0,255],packus 不产生截断,与标量的钳位分支等价
            const   int     lo  =   _mm_cvtsi128_si32(min);
            const   int     hi  =   _mm_cvtsi128_si32(max);
            memcpy(minColor,&lo,4);
            memcpy(maxColor,&hi,4);
        }

        /// <summary>
        /// 8 像素的颜色索引:每像素比较 4 个候选色,结果按 dword 存放 2bit 索引值
        /// </summary>
        /// <param name="pixels">8 个像素(alpha 已掩掉)</param>
        /// <param name="color0">候选色 0(最大端点)</param>
        /// <param name="color1">候选色 1(最小端点)</param>
        /// <param name="color2">候选色 2(2/3 插值)</param>
        /// <param name="color3">候选色 3(1/3 插值)</param>
        /// <param name="ones8">全 1 字节向量</param>
        /// <param name="ones16">全 1 字向量</param>
        /// <returns>8 个 dword,每个低 2bit 为该像素的索引</returns>
        inline  __m256i colorIndexDwords(__m256i pixels,__m256i color0,__m256i color1,__m256i color2,
                                         __m256i color3,__m256i ones8,__m256i ones16)
        {
            const   __m256i d0  =   colorDistance(pixels,color0,ones8,ones16);
            const   __m256i d1  =   colorDistance(pixels,color1,ones8,ones16);
            const   __m256i d2  =   colorDistance(pixels,color2,ones8,ones16);
            const   __m256i d3  =   colorDistance(pixels,color3,ones8,ones16);

            /// 与标量相同的 5 个比较,组合出每像素 2bit 索引的两个位面
            const   __m256i b0  =   _mm256_cmpgt_epi32(d0,d3);
            const   __m256i b1  =   _mm256_cmpgt_epi32(d1,d2);
            const   __m256i b2  =   _mm256_cmpgt_epi32(d0,d2);
            const   __m256i b3  =   _mm256_cmpgt_epi32(d1,d3);
            const   __m256i b4  =   _mm256_cmpgt_epi32(d2,d3);

            const   __m256i bit1    =   _mm256_or_si256(_mm256_and_si256(b1,b2),
                                                        _mm256_and_si256(b0,b3));
            const   __m256i bit0    =   _mm256_and_si256(b0,b4);

            return  _mm256_or_si256(_mm256_and_si256(bit0,_mm256_set1_epi32(1)),
                                    _mm256_and_si256(bit1,_mm256_set1_epi32(2)));
        }

        /// <summary>
        /// 把 8 个 2bit 索引(dword)压成 16bit(像素 i 占第 2i..2i+1 位)
        /// </summary>
        /// <param name="index">8 个 dword,每个低 2bit 为索引</param>
        /// <returns>打包好的 16 位索引值</returns>
        inline  uint32  packTwoBit8(__m256i index)
        {
            /// 每个 128 位通道内 dword→word,再取两个通道的低 4 个字组成 8 个字
            const   __m256i words   =   _mm256_packus_epi32(index,index);
            const   __m128i i8      =   _mm_unpacklo_epi64(_mm256_castsi256_si128(words),
                                                           _mm256_extracti128_si256(words,1));
            /// 相邻两像素的权重相差 x4:一次 madd 得到 4 个 4bit 组,再横向求和
            const   __m128i groups  =   _mm_madd_epi16(i8,_mm_setr_epi16(1,4,16,64,256,1024,4096,16384));
            const   __m128i sum2    =   _mm_hadd_epi32(groups,groups);
            const   __m128i sum1    =   _mm_hadd_epi32(sum2,sum2);
            return  uint32(_mm_cvtsi128_si32(sum1));
        }

        /// <summary>
        /// 取出 8 个像素的 alpha:每像素第 4 字节,打包到 128 位结果的低 8 字节
        /// </summary>
        /// <param name="pixels">8 个像素的 RGBA8 数据(32 字节)</param>
        /// <param name="pickMask">字节选择掩码(两个 128 位通道各选 3/7/11/15)</param>
        /// <returns>低 8 字节为 8 个 alpha,高 8 字节为 0</returns>
        inline  __m128i gatherAlpha8(__m256i pixels,__m256i pickMask)
        {
            const   __m256i picked  =   _mm256_shuffle_epi8(pixels,pickMask);
            const   __m128i lo      =   _mm256_castsi256_si128(picked);
            const   __m128i hi      =   _mm256_extracti128_si256(picked,1);
            return  _mm_unpacklo_epi32(lo,hi);
        }

        /// <summary>
        /// AVX2 版 4x4 像素块提取:4 行各取 16 字节,两两拼成 256 位存放
        /// </summary>
        /// <param name="inPtr">源图起始像素</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="colorBlock">输出块,64 字节 RGBA8</param>
        inline  void    extractBlockAVX2(const uint8* inPtr,int width,uint8* colorBlock)
        {
            const   int     stride  =   width * 4;
            const   __m128i row0    =   _mm_loadu_si128((const __m128i*)(inPtr));
            const   __m128i row1    =   _mm_loadu_si128((const __m128i*)(inPtr + stride));
            const   __m128i row2    =   _mm_loadu_si128((const __m128i*)(inPtr + stride * 2));
            const   __m128i row3    =   _mm_loadu_si128((const __m128i*)(inPtr + stride * 3));

            _mm256_storeu_si256((__m256i*)(colorBlock),_mm256_set_m128i(row1,row0));
            _mm256_storeu_si256((__m256i*)(colorBlock + 32),_mm256_set_m128i(row3,row2));
        }

        /// <summary>
        /// AVX2 版颜色包围盒端点计算,行为同 getMinMaxColorsWithAlpha
        /// (逐通道最小/最大含 alpha,端点收拢规则与标量一致)
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="minColor">输出最小颜色(4 字节,第 4 字节为最小 alpha)</param>
        /// <param name="maxColor">输出最大颜色(4 字节,第 4 字节为最大 alpha)</param>
        inline  void    getMinMaxColorsAVX2(const uint8* colorBlock,uint8* minColor,uint8* maxColor)
        {
            __m128i min;
            __m128i max;
            blockMinMax(colorBlock,min,max);
            insetEndpoints(min,max,minColor,maxColor);
        }

        /// <summary>
        /// AVX2 版颜色索引生成,行为同 emitColorIndices
        /// 一次处理 8 像素(256 位),两批覆盖 16 像素;2bit 索引全程留在向量域内打包
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="outBuf">输出游标,写入 4 字节索引后前移</param>
        /// <param name="minColor">最小颜色端点</param>
        /// <param name="maxColor">最大颜色端点</param>
        inline  void    emitColorIndicesAVX2(const uint8* colorBlock,uint8*& outBuf,const uint8* minColor,const uint8* maxColor)
        {
            /// 4 个候选色与标量完全相同的算式:两个端点逐位扩展,两个 1/3、2/3 插值色
            const   __m128i zero    =   _mm_setzero_si128();
            const   __m128i c0x     =   _mm_cvtsi32_si128(int(expandColor565(maxColor)));
            const   __m128i c1x     =   _mm_cvtsi32_si128(int(expandColor565(minColor)));
            const   __m128i w0      =   _mm_unpacklo_epi8(c0x,zero);
            const   __m128i w1      =   _mm_unpacklo_epi8(c1x,zero);
            /// mulhi 魔数 65536/3+1:与标量 (2*c0+c1)/3、(c0+2*c1)/3 的整数除法逐位一致
            const   __m128i div3    =   _mm_set1_epi16(21846);
            const   __m128i c2b     =   _mm_packus_epi16(_mm_mulhi_epu16(_mm_add_epi16(_mm_add_epi16(w0,w0),w1),div3),
                                                         zero);
            const   __m128i c3b     =   _mm_packus_epi16(_mm_mulhi_epu16(_mm_add_epi16(w0,_mm_add_epi16(w1,w1)),div3),
                                                         zero);

            const   __m256i rgbMask =   _mm256_set1_epi32(0x00FFFFFF);
            const   __m256i ones8   =   _mm256_set1_epi8(1);
            const   __m256i ones16  =   _mm256_set1_epi16(1);
            /// 4 个候选色都直接在向量域内广播,避免 向量→通用寄存器→向量 的往返
            const   __m256i color0  =   _mm256_broadcastd_epi32(c0x);
            const   __m256i color1  =   _mm256_broadcastd_epi32(c1x);
            const   __m256i color2  =   _mm256_broadcastd_epi32(c2b);
            const   __m256i color3  =   _mm256_broadcastd_epi32(c3b);

            /// 16 像素分两批 8 像素,各自得到 16bit 索引后拼成 32 位写入
            const   __m256i pixelsLo    =   _mm256_and_si256(_mm256_loadu_si256((const __m256i*)(colorBlock)),
                                                             rgbMask);
            const   __m256i pixelsHi    =   _mm256_and_si256(_mm256_loadu_si256((const __m256i*)(colorBlock + 32)),
                                                             rgbMask);
            const   uint32  idxLo   =   packTwoBit8(colorIndexDwords(pixelsLo,color0,color1,color2,color3,ones8,ones16));
            const   uint32  idxHi   =   packTwoBit8(colorIndexDwords(pixelsHi,color0,color1,color2,color3,ones8,ones16));

            const   uint32  result  =   idxLo | (idxHi << 16);
            memcpy(outBuf,&result,4);
            outBuf  +=  4;
        }

        /// <summary>
        /// AVX2 版 alpha 索引生成,行为同 emitAlphaIndices
        /// 用 AVX2 的提取指令一次取齐 16 个 alpha,再用 VEX 编码的 128 位比较逐阈值累加
        /// (3bit 打包每块只有 16 个样本,256 位宽无法填满,故比较段按 128 位处理)
        /// </summary>
        /// <param name="colorBlock">64 字节 RGBA8 块</param>
        /// <param name="outBuf">输出游标,写入 6 字节索引后前移</param>
        /// <param name="minAlpha">最小 alpha 端点</param>
        /// <param name="maxAlpha">最大 alpha 端点</param>
        inline  void    emitAlphaIndicesAVX2(const uint8* colorBlock,uint8*& outBuf,const uint8 minAlpha,const uint8 maxAlpha)
        {
            assert(maxAlpha >= minAlpha);

            /// 7 个比较阈值:与标量 (k*max+(7-k)*min)/7 + mid 完全等价,但用向量整数除法
            /// 魔数一次算出(65536/7+1、65536/14+1),避免 7 次标量除法
            const   __m128i range   =   _mm_set1_epi16(short(maxAlpha - minAlpha));
            const   __m128i mid     =   _mm_mulhi_epu16(range,_mm_set1_epi16(4682));
            const   __m128i base    =   _mm_add_epi16(_mm_set1_epi16(short(minAlpha)),mid);
            const   __m128i steps   =   _mm_setr_epi16(0,1,2,3,4,5,6,0);
            const   __m128i quot    =   _mm_mulhi_epu16(_mm_mullo_epi16(steps,range),_mm_set1_epi16(9363));
            const   __m128i abWords =   _mm_add_epi16(base,quot);

            uint8           ab[8];
            _mm_storel_epi64((__m128i*)ab,_mm_packus_epi16(abWords,abWords));

            /// 字节选择掩码:两个 128 位通道各取 8 像素中每像素第 4 字节
            const   __m256i pickMask    =   _mm256_setr_epi8(
                                                3, 7, 11, 15, -1, -1, -1, -1,
                                                -1, -1, -1, -1, -1, -1, -1, -1,
                                                3, 7, 11, 15, -1, -1, -1, -1,
                                                -1, -1, -1, -1, -1, -1, -1, -1);
            const   __m128i alphaLo =   gatherAlpha8(_mm256_loadu_si256((const __m256i*)(colorBlock)),pickMask);
            const   __m128i alphaHi =   gatherAlpha8(_mm256_loadu_si256((const __m256i*)(colorBlock + 32)),pickMask);
            const   __m128i alpha   =   _mm_unpacklo_epi64(alphaLo,alphaHi);

            const   __m128i zero    =   _mm_setzero_si128();
            const   __m128i byte1   =   _mm_set1_epi8(1);
            const   __m128i byte2   =   _mm_set1_epi8(2);
            const   __m128i byte7   =   _mm_set1_epi8(7);

            /// index = (a <= ab1..ab7 的计数 + 1) & 7,再与 (2 > index) 异或
            /// 命中字节为 0xFF,相减即“加 1”,省掉每步的掩码
            __m128i index   =   zero;
            for (int k = 0; k < 7; ++k)
            {
                const   __m128i abv =   _mm_set1_epi8(char(ab[k]));
                index   =   _mm_sub_epi8(index,_mm_cmpeq_epi8(_mm_min_epu8(abv,alpha),alpha));
            }
            index   =   _mm_adds_epu8(index,byte1);
            index   =   _mm_and_si128(index,byte7);
            index   =   _mm_xor_si128(index,_mm_and_si128(_mm_cmpgt_epi8(byte2,index),byte1));

            const   __m128i idx16   =   index;

            /// 6 字节输出:16 个 3bit 索引按位紧凑排布(与 SSE2 版相同的移位/掩码)
            const   __m128i mask0   =   _mm_load_si128((const __m128i*)AVX2_alphaBitMask0);
            const   __m128i mask1   =   _mm_load_si128((const __m128i*)AVX2_alphaBitMask1);
            const   __m128i mask2   =   _mm_load_si128((const __m128i*)AVX2_alphaBitMask2);
            const   __m128i mask3   =   _mm_load_si128((const __m128i*)AVX2_alphaBitMask3);
            const   __m128i mask4   =   _mm_load_si128((const __m128i*)AVX2_alphaBitMask4);
            const   __m128i mask5   =   _mm_load_si128((const __m128i*)AVX2_alphaBitMask5);
            const   __m128i mask6   =   _mm_load_si128((const __m128i*)AVX2_alphaBitMask6);
            const   __m128i mask7   =   _mm_load_si128((const __m128i*)AVX2_alphaBitMask7);

            __m128i packed  =   _mm_and_si128(idx16,mask0);
            packed  =   _mm_or_si128(packed,_mm_and_si128(_mm_srli_epi64(idx16,8 - 3),mask1));
            packed  =   _mm_or_si128(packed,_mm_and_si128(_mm_srli_epi64(idx16,16 - 6),mask2));
            packed  =   _mm_or_si128(packed,_mm_and_si128(_mm_srli_epi64(idx16,24 - 9),mask3));
            packed  =   _mm_or_si128(packed,_mm_and_si128(_mm_srli_epi64(idx16,32 - 12),mask4));
            packed  =   _mm_or_si128(packed,_mm_and_si128(_mm_srli_epi64(idx16,40 - 15),mask5));
            packed  =   _mm_or_si128(packed,_mm_and_si128(_mm_srli_epi64(idx16,48 - 18),mask6));
            packed  =   _mm_or_si128(packed,_mm_and_si128(_mm_srli_epi64(idx16,56 - 21),mask7));

            const   int     lo32    =   _mm_cvtsi128_si32(packed);
            const   int     hi32    =   _mm_cvtsi128_si32(_mm_shuffle_epi32(packed,R_SHUFFLE_D(2,3,0,1)));
            memcpy(outBuf,&lo32,4);
            memcpy(outBuf + 3,&hi32,4);
            outBuf  +=  6;
        }
    }

    /// <summary>
    /// 运行时探测 CPU/OS 是否支持 AVX2(结果缓存,后续调用直接返回)
    /// </summary>
    /// <returns>true:可进入 AVX2 入口;false:回退 SSE2 或标量实现</returns>
    bool    bc3Avx2Supported()
    {
        static  const   bool    supported   =   []
        {
#if defined(_MSC_VER)
            int     regs[4] =   { 0, 0, 0, 0 };
            __cpuid(regs,0);
            if  (regs[0] < 7)
                return  false;
            __cpuid(regs,1);
            /// 第 1 叶:OSXSAVE(bit 27) 与 AVX(bit 28) 必须同时具备
            if  ((regs[2] & (1 << 27)) == 0 || (regs[2] & (1 << 28)) == 0)
                return  false;
            /// XCR0 的 XMM(bit 1) 与 YMM(bit 2) 必须已由 OS 打开
            if  ((_xgetbv(0) & 0x6) != 0x6)
                return  false;
            __cpuidex(regs,7,0);
            /// 第 7 叶 EBX 的 bit 5 即 AVX2
            return  (regs[1] & (1 << 5)) != 0;
#else
            uint32  eax =   0;
            uint32  ebx =   0;
            uint32  ecx =   0;
            uint32  edx =   0;

            __asm__ __volatile__("cpuid"
                                 :   "=a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx)
                                 :   "a"(0u));
            if  (eax < 7)
                return  false;
            __asm__ __volatile__("cpuid"
                                 :   "=a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx)
                                 :   "a"(1u));
            if  ((ecx & (1u << 27)) == 0 || (ecx & (1u << 28)) == 0)
                return  false;

            uint32  xcrLo   =   0;
            uint32  xcrHi   =   0;
            __asm__ __volatile__("xgetbv"
                                 :   "=a"(xcrLo),"=d"(xcrHi)
                                 :   "c"(0u));
            FE::UNUSED(xcrHi);
            if  ((xcrLo & 0x6u) != 0x6u)
                return  false;

            __asm__ __volatile__("cpuid"
                                 :   "=a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx)
                                 :   "a"(7u),"c"(0u));
            return  (ebx & (1u << 5)) != 0;
#endif
        }();
        return  supported;
    }

    /// <summary>
    /// AVX2 版整图压缩:块对齐(宽高均为 4 的倍数)的 RGBA8 图 → BC3 块数据
    /// </summary>
    /// <param name="inBuf">源图 RGBA8 紧凑像素(行距 width*4)</param>
    /// <param name="outBuf">目标块数据缓冲(每块 16 字节)</param>
    /// <param name="width">源图宽度(像素,4 的倍数)</param>
    /// <param name="height">源图高度(像素,4 的倍数)</param>
    void    compressImageBC3AVX2(const uint8* inBuf,uint8* outBuf,int width,int height)
    {
        alignas(16) uint8 block[64];
        alignas(16) uint8 minColor[4];
        alignas(16) uint8 maxColor[4];

        for (int j = 0; j < height; j += 4, inBuf += width * 4 * 4)
        {
            for (int i = 0; i < width; i += 4)
            {
                extractBlockAVX2(inBuf + i * 4,width,block);
                getMinMaxColorsAVX2(block,minColor,maxColor);
                storeByte(outBuf,maxColor[3]);
                storeByte(outBuf,minColor[3]);
                emitAlphaIndicesAVX2(block,outBuf,minColor[3],maxColor[3]);
                storeWord(outBuf,packColor565(maxColor));
                storeWord(outBuf,packColor565(minColor));
                emitColorIndicesAVX2(block,outBuf,minColor,maxColor);
            }
        }
    }

    #if defined(__clang__)
        #pragma clang attribute pop
    #elif defined(__GNUC__)
        #pragma GCC pop_options
    #endif
#endif
}
