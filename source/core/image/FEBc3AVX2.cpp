// ============================================================================
// FEBc3AVX2 - BC3(DXT5)块压缩的 AVX2 后端(独立编译单元)
//
// 模块职责
//   本文件实现 FEBc3 的 AVX2 后端。构建时本文件单独加 /arch:AVX2(或 -mavx2)
//   编译,其余源文件保持基础指令集,因此整个库不要求 CPU 支持 AVX2;调用方必须
//   先经 FEBc3::isBackendAvailable(BACKEND_AVX2)(内部调用本文件的
//   FE::bc3Avx2Supported())探测,再进入 AVX2 入口,否则可能触发非法指令。
//
// 本文件对外只暴露两个符号:
//   - bool bc3Avx2Supported()                    运行期 CPUID/XGETBV 探测
//   - void compressImageBC3AVX2(...)             块对齐整图的 AVX2 编码
//   其余辅助函数全部位于匿名命名空间,仅供本编译单元使用。
//
// 输出布局(每块 16 字节,小端,与标量/SSE2 后端逐字节一致)
//   [0] 最大 alpha | [1] 最小 alpha | [2..7] 16 个 3bit alpha 索引
//   [8..9] 最大端点 RGB565 | [10..11] 最小端点 RGB565 | [12..15] 16 个 2bit 索引
//
// 算法与 FEBc3.cpp 的 128 位实现同源:端点收拢移位 INSET_SHIFT、洗牌立即数
// R_SHUFFLE_D、RGB565 位扩展规则、1/3 插值的 mulhi 魔数与 alpha 阈值插值的
// 权重表完全沿用,只把向量宽度换成 256 位以便一次处理 8 像素。本文件不 include
// 任何其它 FEBc* 头文件。
// ============================================================================

#include    "FEBc3.h"

#if defined(FEBC3_AVX2_AVAILABLE)

#include    <immintrin.h>
#include    <cstring>

/// 端点向包围盒内部收拢的移位量(与标量/SSE2 后端一致)
#ifndef INSET_SHIFT
    #define     INSET_SHIFT     4
#endif
/// 由 4 个 2bit 下标构造 _mm_shuffle_epi32 / _mm_shufflelo_epi16 的立即数
#ifndef R_SHUFFLE_D
    #define     R_SHUFFLE_D(x,y,z,w)    ((((w) & 3) << 6) | (((z) & 3) << 4) | (((y) & 3) << 2) | ((x) & 3))
#endif

namespace   FE
{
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
}
#endif
