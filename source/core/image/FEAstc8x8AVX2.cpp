// ============================================================================
// FEAstc8x8AVX2 - ASTC 8x8 编码器的 AVX2 内核(独立编译单元)
//
// 本文件整体只在 FEASTC8X8_AVX2_AVAILABLE 成立时参与编译,并且构建时对该文件
// 单独开启 /arch:AVX2(其余源文件保持基础指令集),因此进入本文件之前必须由
// astc8x8Avx2Supported() 做运行期探测,否则在不支持 AVX2 的 CPU 上会触发
// 非法指令。
//
// 提供五个单块热点内核 + 两个 4 块合批内核 + 一个探测函数,单块内核的签名与
// FEAstc8x8.cpp 内的标量 / SSE2 版本完全一致,且对同一输入必须给出逐字节
// 相同的结果:
//   1. SameColor    :整块 texel 是否完全相同(一次比较 8 个 texel)
//   2. Opaque       :alpha 是否全 255(一次比较 8 个 texel)
//   3. FarthestPair :端点初值用的最远点对(一次算 4 个 texel 的通道差平方和)
//   4. QuantizeGrid :网格权重 → 最近量化索引(一次搜索 16 个量化级别)
//   5. RefineEndpoints:固定权重下的端点最小二乘(一次 4 个通道)
//   6. FitRefineBatch / FitBatch:一次处理 4 个块的权重拟合与端点细化
//      (一个块占一个双精度通道,详见文件尾部的说明)
//
// 与标量结果一致的依据:
//   - 整数部分(距离平方、量化索引)本身满足结合律,向量化只是换寄存器粒度;
//   - 双精度部分每个通道的累加顺序仍是 texel 升序、逐项相乘后相加,与标量
//     完全相同的运算序列,故不是"近似一致"而是逐位一致;
//   - 量化索引用"误差<<4 | 索引"打包后取最小值,与标量"严格小于才更新"的
//     语义等价(相等误差时取索引更小者)。
// ============================================================================

#include    "FEAstc8x8.h"

#include    <cstring>
#include    <cmath>
#include    <immintrin.h>

#if defined(FEASTC8X8_AVX2_AVAILABLE)

namespace   FE
{
    namespace
    {
        /// 每块 texel 数
        constexpr   int     k_texelCount    =   int(FEAstc8x8::BLOCK_WIDTH * FEAstc8x8::BLOCK_HEIGHT);
        /// 权重网格节点数(编码器固定 4x4 网格)
        constexpr   int     k_gridCount     =   16;
        /// 编码器权重量化级别:8 = QUANT_16(16 级)
        constexpr   int     k_weightLevel   =   8;
        /// 该级别的反量化表(与 FEAstc8x8.cpp 内的 k_weightUnquant[8] 相同)
        const   uint8   k_weightUnquant16[16]   =
        {
            0, 4, 8, 12, 17, 21, 25, 29, 35, 39, 43, 47, 52, 56, 60, 64
        };

        /// <summary>
        /// 运行时探测:当前 CPU 与操作系统是否支持 AVX2(逐叶检查 CPUID,
        /// 并用 XGETBV 确认 OS 已保存 YMM 上下文),结果缓存,后续调用无开销
        /// </summary>
        /// <returns>true:可调用本文件的 AVX2 内核</returns>
        bool    probeAvx2()
        {
#if defined(_MSC_VER)
            int     info[4] =   { 0, 0, 0, 0 };
            __cpuid(info, 0);
            if (info[0] < 7)    { return  false; }

            __cpuid(info, 1);
            const   bool    osxsave =   (info[2] & (1 << 27)) != 0;
            const   bool    avx     =   (info[2] & (1 << 28)) != 0;
            if (!osxsave || !avx)   { return  false; }

            const   unsigned long long  xcr0    =   _xgetbv(0);
            if ((xcr0 & 0x6) != 0x6)    { return  false; }

            __cpuidex(info, 7, 0);
            return  (info[1] & (1 << 5)) != 0;
#else
            __builtin_cpu_init();
            return  __builtin_cpu_supports("avx2") != 0;
#endif
        }
    }

    /// <summary>
    /// AVX2 可用性(带缓存)
    /// </summary>
    /// <returns>true:可调用本文件的 AVX2 内核</returns>
    bool    astc8x8Avx2Supported()
    {
        static  const   bool    k_supported =   probeAvx2();
        return  k_supported;
    }

    /// <summary>
    /// AVX2 内核:整块 texel 是否完全相同
    /// </summary>
    /// <param name="rgba">源块 RGBA8</param>
    /// <returns>true:所有 texel 的 RGBA 完全相同</returns>
    bool    astc8x8Avx2SameColor(const uint8* rgba)
    {
        const   int     total   =   k_texelCount * 4;
        /// 把第 0 个 texel 广播到 256 位的 8 个 texel 槽位
        const   __m256i first   =   _mm256_shuffle_epi32(
                                        _mm256_broadcastsi128_si256(
                                            _mm_loadu_si128(reinterpret_cast<const __m128i*>(rgba))), 0);
        int     off =   0;
        for (; off + 32 <= total; off += 32)
        {
            const   __m256i cur =   _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rgba + off));
            if (_mm256_movemask_epi8(_mm256_cmpeq_epi8(cur, first)) != -1)   { return  false; }
        }
        if (off < total)
        {
            const   __m128i cur =   _mm_loadu_si128(reinterpret_cast<const __m128i*>(rgba + off));
            const   __m128i head    =   _mm256_castsi256_si128(first);
            if (_mm_movemask_epi8(_mm_cmpeq_epi8(cur, head)) != 0xFFFF)  { return  false; }
        }
        return  true;
    }

    /// <summary>
    /// AVX2 内核:alpha 是否全 255
    /// </summary>
    /// <param name="rgba">源块 RGBA8</param>
    /// <returns>true:全部不透明</returns>
    bool    astc8x8Avx2Opaque(const uint8* rgba)
    {
        const   int     total       =   k_texelCount * 4;
        const   __m256i alphaMask   =   _mm256_set1_epi32(-16777216);       // 0xFF000000
        const   __m128i alphaMask128=   _mm_set1_epi32(-16777216);
        int     off =   0;
        for (; off + 32 <= total; off += 32)
        {
            const   __m256i cur =   _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rgba + off));
            const   __m256i a   =   _mm256_and_si256(cur, alphaMask);
            if (_mm256_movemask_epi8(_mm256_cmpeq_epi32(a, alphaMask)) != -1)    { return  false; }
        }
        if (off < total)
        {
            const   __m128i cur =   _mm_loadu_si128(reinterpret_cast<const __m128i*>(rgba + off));
            const   __m128i a   =   _mm_and_si128(cur, alphaMask128);
            if (_mm_movemask_epi8(_mm_cmpeq_epi32(a, alphaMask128)) != 0xFFFF)   { return  false; }
        }
        return  true;
    }

    /// <summary>
    /// AVX2 内核:块内最远点对(一次算 4 个 texel 的通道差平方和)
    /// </summary>
    /// <param name="rgba">源块 RGBA8</param>
    /// <param name="chans">参与计算的通道数(3 或 4)</param>
    /// <param name="bestA">输出:端点 0 的 texel 下标</param>
    /// <param name="bestB">输出:端点 1 的 texel 下标</param>
    /// <param name="bestD">输出:距离平方</param>
    void    astc8x8Avx2FarthestPair(const uint8* rgba,int chans,int& bestA,int& bestB,int& bestD)
    {
        const   __m128i zero128 =   _mm_setzero_si128();
        /// chans=3 时把 alpha 通道差值屏蔽为 0,等价于标量只累加 RGB
        const   __m256i mask    =   (chans >= 4) ? _mm256_set1_epi16(-1)
                                                 : _mm256_setr_epi16(-1, -1, -1, 0, -1, -1, -1, 0,
                                                                     -1, -1, -1, 0, -1, -1, -1, 0);

        int     dist[k_texelCount];
        bestA   =   0;
        bestB   =   1;
        bestD   =   -1;
        for (int i = 0; i < k_texelCount; ++i)
        {
            /// texel i 的 [r,g,b,a] 广播成 4 个 texel 的 16 位形式
            const   __m128i pi128   =   _mm_unpacklo_epi8(
                                            _mm_set1_epi32(int(*reinterpret_cast<const uint32*>(rgba + size_t(i) * 4))),
                                            zero128);
            const   __m256i pi      =   _mm256_broadcastsi128_si256(pi128);

            for (int j = 0; j < k_texelCount; j += 4)
            {
                /// 16 字节 = 4 个 texel → 16 个 int16
                const   __m256i vj  =   _mm256_cvtepu8_epi16(
                                            _mm_loadu_si128(reinterpret_cast<const __m128i*>(rgba + size_t(j) * 4)));
                __m256i     d       =   _mm256_and_si256(_mm256_sub_epi16(vj, pi), mask);
                d   =   _mm256_madd_epi16(d, d);                                // 每像素 2 个 int32
                d   =   _mm256_add_epi32(d, _mm256_shuffle_epi32(d, _MM_SHUFFLE(2, 3, 0, 1)));

                /// 相加后每像素的通道差平方和落在 int32 的 0/2/4/6 号 lane
                const   __m128i lo  =   _mm256_castsi256_si128(d);
                const   __m128i hi  =   _mm256_extracti128_si256(d, 1);
                dist[j + 0] =   _mm_cvtsi128_si32(lo);
                dist[j + 1] =   _mm_extract_epi32(lo, 2);
                dist[j + 2] =   _mm_cvtsi128_si32(hi);
                dist[j + 3] =   _mm_extract_epi32(hi, 2);
            }

            /// 逐 j 升序取严格更大值,保持"最小下标优先"的标量语义
            for (int j = i + 1; j < k_texelCount; ++j)
            {
                if (dist[j] > bestD)    { bestD = dist[j]; bestA = i; bestB = j; }
            }
        }
    }

    /// <summary>
    /// AVX2 内核:网格权重 → 最近量化索引(一次搜索 16 个量化级别)
    /// </summary>
    /// <param name="vals">网格权重(0..64)</param>
    /// <param name="idx">输出:量化索引</param>
    void    astc8x8Avx2QuantizeGrid(const int* vals,int* idx)
    {
        const   __m256i lvl =   _mm256_setr_epi16(
                                    k_weightUnquant16[0],  k_weightUnquant16[1],
                                    k_weightUnquant16[2],  k_weightUnquant16[3],
                                    k_weightUnquant16[4],  k_weightUnquant16[5],
                                    k_weightUnquant16[6],  k_weightUnquant16[7],
                                    k_weightUnquant16[8],  k_weightUnquant16[9],
                                    k_weightUnquant16[10], k_weightUnquant16[11],
                                    k_weightUnquant16[12], k_weightUnquant16[13],
                                    k_weightUnquant16[14], k_weightUnquant16[15]);
        const   __m256i pos =   _mm256_setr_epi16(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
        const   __m256i zero=   _mm256_setzero_si256();

        for (int k = 0; k < k_gridCount; ++k)
        {
            const   __m256i v   =   _mm256_set1_epi16(short(vals[k]));
            __m256i     e       =   _mm256_sub_epi16(lvl, v);
            e   =   _mm256_max_epi16(e, _mm256_sub_epi16(zero, e));             // |误差|
            e   =   _mm256_or_si256(_mm256_slli_epi16(e, 4), pos);              // (误差<<4)|索引

            /// 16 路归约取最小打包值,其低 4 位即最近量化索引
            __m128i m   =   _mm_min_epi16(_mm256_castsi256_si128(e), _mm256_extracti128_si256(e, 1));
            m   =   _mm_min_epi16(m, _mm_srli_si128(m, 8));
            m   =   _mm_min_epi16(m, _mm_srli_si128(m, 4));
            m   =   _mm_min_epi16(m, _mm_srli_si128(m, 2));
            idx[k]  =   _mm_extract_epi16(m, 0) & 0x0F;
        }
    }

    /// <summary>
    /// AVX2 内核:固定权重下的端点最小二乘细化(一次 4 个通道)
    /// 每个通道的累加顺序仍为 texel 升序,与标量逐项一致
    /// </summary>
    /// <param name="rgba">源块 RGBA8</param>
    /// <param name="chans">参与拟合的通道数(3 或 4)</param>
    /// <param name="tw">每个 texel 的权重(0..64)</param>
    /// <param name="a">权重矩:Σ(64-w)²</param>
    /// <param name="b">权重矩:Σ(64-w)·w</param>
    /// <param name="c">权重矩:Σw²</param>
    /// <param name="ep0">输入/输出:端点 0</param>
    /// <param name="ep1">输入/输出:端点 1</param>
    void    astc8x8Avx2RefineEndpoints(const uint8* rgba,int chans,const int* tw,
                                       double a,double b,double c,double* ep0,double* ep1)
    {
        const   double  det     =   a * c - b * b;
        const   bool    solve   =   (std::fabs(det) > 1e-9);
        const   __m256d va      =   _mm256_set1_pd(a);
        const   __m256d vb      =   _mm256_set1_pd(b);
        const   __m256d vc      =   _mm256_set1_pd(c);
        const   __m256d vdet    =   _mm256_set1_pd(det);
        const   __m256d v255    =   _mm256_set1_pd(255.0);
        const   __m256d vzero   =   _mm256_setzero_pd();

        __m256d d0  =   _mm256_setzero_pd();
        __m256d d1  =   _mm256_setzero_pd();
        const   __m256d v64 =   _mm256_set1_pd(64.0);
        for (int t = 0; t < k_texelCount; ++t)
        {
            const   double  w   =   double(tw[t]);
            const   double  iw  =   64.0 - w;
            /// 4 个通道各自成一条 lane:RGBA8 字节 → int32 → 双精度,整数转换精确
            const   __m128i raw =   _mm_cvtsi32_si128(int(*reinterpret_cast<const uint32*>(rgba + t * 4)));
            const   __m256d v   =   _mm256_mul_pd(_mm256_cvtepi32_pd(_mm_cvtepu8_epi32(raw)), v64);
            d0  =   _mm256_add_pd(d0, _mm256_mul_pd(_mm256_set1_pd(iw), v));
            d1  =   _mm256_add_pd(d1, _mm256_mul_pd(_mm256_set1_pd(w), v));
        }

        __m256d r0  =   _mm256_set_pd(ep0[3], ep0[2], ep0[1], ep0[0]);
        __m256d r1  =   _mm256_set_pd(ep1[3], ep1[2], ep1[1], ep1[0]);
        if (solve)
        {
            r0  =   _mm256_div_pd(_mm256_sub_pd(_mm256_mul_pd(d0, vc), _mm256_mul_pd(d1, vb)), vdet);
            r1  =   _mm256_div_pd(_mm256_sub_pd(_mm256_mul_pd(va, d1), _mm256_mul_pd(vb, d0)), vdet);
        }
        r0  =   _mm256_max_pd(vzero, _mm256_min_pd(v255, r0));
        r1  =   _mm256_max_pd(vzero, _mm256_min_pd(v255, r1));

        double  out0[4];
        double  out1[4];
        _mm256_storeu_pd(out0, r0);
        _mm256_storeu_pd(out1, r1);
        for (int ch = 0; ch < chans; ++ch)
        {
            ep0[ch] =   out0[ch];
            ep1[ch] =   out1[ch];
        }
    }

    // ----------------------------------------------------------------------
    // 4 块合批内核:一个块占一个双精度通道,供 FEAstc8x8.cpp 的整图压缩调用
    //
    // 为什么必须合批:单块内部的权重拟合是严格串行的——每个网格节点按其覆盖
    // 的 texel 升序逐项累加,双精度加法不满足结合律,顺序一变结果就变。逐块
    // 向量化时 4 个双精度通道只能装 4 个 texel,且"节点累加顺序"几乎不能并行,
    // 因此加速比被压得很低。改成一个块占一个通道后,节点下标与核权重在所有
    // 通道上完全相同(同块尺寸、同网格),每个通道的运算序列与标量逐项一致,
    // 所以仍然逐字节相同,同时 4 路并行是满的。
    //
    // 通道数为 3 的块(不透明)在 alpha 上取 ep0=ep1=255,端点差恒为 0,
    // 于是 alpha 对理想权重与拟合的贡献恒为 0(与标量"跳过 alpha"完全等价),
    // 细化后的 alpha 结果按通道掩码丢弃。
    // ----------------------------------------------------------------------
    namespace
    {
        /// 权重网格尺寸(编码器固定 4x4)
        constexpr   int     k_gridWidth     =   4;
        constexpr   int     k_gridHeight    =   4;
        /// 块宽 / 块高(texel)
        constexpr   int     k_blockWidth    =   int(FEAstc8x8::BLOCK_WIDTH);
        constexpr   int     k_blockHeight   =   int(FEAstc8x8::BLOCK_HEIGHT);

        /// 每 texel 的网格节点 / 核权重 / 归一化分母(与主 TU 的预处理表同源)
        struct  BatchTable
        {
            int     node[k_texelCount][4];
            int     kern[k_texelCount][4];
            double  den[k_gridCount];
            double  rDen[k_gridCount];
        };

        /// <summary>
        /// 编译期展开合批预处理表
        /// </summary>
        /// <returns>预处理表</returns>
        constexpr   BatchTable  makeBatchTable()
        {
            BatchTable  tbl   =   {};
            for (int i = 0; i < k_gridCount; ++i)
            {
                tbl.den[i]  =   0.0;
                tbl.rDen[i] =   0.0;
            }
            for (int y = 0; y < k_blockHeight; ++y)
            {
                for (int x = 0; x < k_blockWidth; ++x)
                {
                    const   int     t   =   y * k_blockWidth + x;
                    const   int     xwv =   ((((1024 + k_blockWidth / 2) / (k_blockWidth - 1)) * x
                                              * (k_gridWidth - 1) + 32) >> 6);
                    const   int     ywv =   ((((1024 + k_blockHeight / 2) / (k_blockHeight - 1)) * y
                                              * (k_gridHeight - 1) + 32) >> 6);
                    const   int     xFrac   =   xwv & 0xF;
                    const   int     yFrac   =   ywv & 0xF;
                    const   int     xInt    =   xwv >> 4;
                    const   int     yInt    =   ywv >> 4;
                    tbl.node[t][0]  =   xInt + yInt * k_gridWidth;
                    tbl.node[t][1]  =   tbl.node[t][0] + 1;
                    tbl.node[t][2]  =   tbl.node[t][0] + k_gridWidth;
                    tbl.node[t][3]  =   tbl.node[t][2] + 1;
                    const   int     prod    =   xFrac * yFrac;
                    tbl.kern[t][3]  =   (prod + 8) >> 4;
                    tbl.kern[t][1]  =   xFrac - tbl.kern[t][3];
                    tbl.kern[t][2]  =   yFrac - tbl.kern[t][3];
                    tbl.kern[t][0]  =   16 - xFrac - yFrac + tbl.kern[t][3];
                    for (int k = 0; k < 4; ++k)
                    {
                        if (tbl.kern[t][k] == 0)    { continue; }
                        const   double  kw  =   double(tbl.kern[t][k]);
                        tbl.den[tbl.node[t][k]]     +=  kw;
                        tbl.rDen[tbl.node[t][k]]    +=  kw * kw;
                    }
                }
            }
            return  tbl;
        }

        /// 合批预处理表(编译期常量)
        constexpr   BatchTable  k_batchTable    =   makeBatchTable();

        /// <summary>
        /// 一个批次的中间状态(下标按"向量通道友好"排布:通道 = 块)
        /// </summary>
        struct  Batch4
        {
            /// [texel][通道][块通道]:原始 0..255 通道值
            double      texel[k_texelCount][4][4];
            /// [通道][块通道]:两个端点
            double      ep0[4][4];
            double      ep1[4][4];
            /// [节点][块通道]:网格反量化权重 / 量化索引
            int         wVal[k_gridCount][4];
            int         wIdx[k_gridCount][4];
            /// chans=3 的块在 alpha 通道上的掩码(细化结果需丢弃)
            long long   noAlpha[4];
        };

        /// <summary>
        /// 构建批次:把 4 个块的 RGBA8 展开成跨块通道的双精度输入
        /// </summary>
        /// <param name="b">输出:批次状态</param>
        /// <param name="rgba">4 个块的 texel(紧凑 RGBA8)</param>
        /// <param name="chans">4 个块各自的通道数(3 或 4)</param>
        /// <param name="ep0">4 个块的端点 0(按 [块通道][颜色通道] 排布)</param>
        /// <param name="ep1">4 个块的端点 1</param>
        void    buildBatch(Batch4& b,const uint8* const* rgba,const int* chans,
                           const double* ep0,const double* ep1)
        {
            for (int t = 0; t < k_texelCount; ++t)
            {
                for (int c = 0; c < 4; ++c)
                {
                    const   size_t  off =   size_t(t) * 4 + size_t(c);
                    _mm256_storeu_pd(b.texel[t][c], _mm256_set_pd(double(rgba[3][off]),
                                                                  double(rgba[2][off]),
                                                                  double(rgba[1][off]),
                                                                  double(rgba[0][off])));
                }
            }
            for (int c = 0; c < 4; ++c)
            {
                for (int l = 0; l < 4; ++l)
                {
                    b.ep0[c][l] =   ep0[size_t(l) * 4 + size_t(c)];
                    b.ep1[c][l] =   ep1[size_t(l) * 4 + size_t(c)];
                }
            }
            for (int l = 0; l < 4; ++l)
            {
                b.noAlpha[l]    =   (chans[l] >= 4) ? 0LL : -1LL;
            }
        }

        /// <summary>
        /// 写回端点(批次布局 → 调用方布局)
        /// </summary>
        void    storeBatchEndpoints(const Batch4& b,double* ep0,double* ep1)
        {
            for (int c = 0; c < 4; ++c)
            {
                for (int l = 0; l < 4; ++l)
                {
                    ep0[size_t(l) * 4 + size_t(c)]  =   b.ep0[c][l];
                    ep1[size_t(l) * 4 + size_t(c)]  =   b.ep1[c][l];
                }
            }
        }

        /// <summary>
        /// 写回网格权重(批次布局 → 调用方布局)
        /// </summary>
        void    storeBatchWeights(const Batch4& b,int* wIdx,int* wVal)
        {
            for (int i = 0; i < k_gridCount; ++i)
            {
                for (int l = 0; l < 4; ++l)
                {
                    wIdx[size_t(l) * k_gridCount + size_t(i)]   =   b.wIdx[i][l];
                    wVal[size_t(l) * k_gridCount + size_t(i)]   =   b.wVal[i][l];
                }
            }
        }

        /// <summary>
        /// 一次权重拟合:理想权重 → 网格初值 → 4 轮雅可比迭代 → 量化
        /// (每个通道的运算序列与标量逐项一致)
        /// </summary>
        /// <param name="b">输入/输出:批次状态(读 texel / ep0 / ep1,写 wIdx / wVal)</param>
        void    fitBatchOnce(Batch4& b)
        {
            const   BatchTable& kt      =   k_batchTable;
            const   __m256d     zero    =   _mm256_setzero_pd();

            /// 端点差与长度平方(通道升序)
            __m256d d[4];
            __m256d len2    =   zero;
            for (int c = 0; c < 4; ++c)
            {
                const   __m256d e0  =   _mm256_loadu_pd(b.ep0[c]);
                const   __m256d e1  =   _mm256_loadu_pd(b.ep1[c]);
                d[c]    =   _mm256_sub_pd(e1, e0);
                len2    =   _mm256_add_pd(len2, _mm256_mul_pd(d[c], d[c]));
            }
            /// len2 足够大才求理想权重,否则取 0(与标量的分支等价)
            const   __m256d ok  =   _mm256_cmp_pd(len2, _mm256_set1_pd(1e-9), _CMP_GT_OQ);

            double  ideal[k_texelCount][4];
            double  acc[k_gridCount][4];
            for (int i = 0; i < k_gridCount; ++i)   { _mm256_storeu_pd(acc[i], zero); }

            for (int t = 0; t < k_texelCount; ++t)
            {
                __m256d dot =   zero;
                for (int c = 0; c < 4; ++c)
                {
                    const   __m256d p   =   _mm256_loadu_pd(b.texel[t][c]);
                    const   __m256d e0  =   _mm256_loadu_pd(b.ep0[c]);
                    dot =   _mm256_add_pd(dot, _mm256_mul_pd(_mm256_sub_pd(p, e0), d[c]));
                }
                /// tv = clamp(int(dot * 64 / len2 + 0.5), 0, 64)
                __m256d q   =   _mm256_div_pd(_mm256_mul_pd(dot, _mm256_set1_pd(64.0)), len2);
                q   =   _mm256_add_pd(q, _mm256_set1_pd(0.5));
                __m128i qi  =   _mm256_cvttpd_epi32(q);
                qi  =   _mm_min_epi32(_mm_max_epi32(qi, _mm_setzero_si128()), _mm_set1_epi32(64));
                const   __m256d tv  =   _mm256_and_pd(_mm256_cvtepi32_pd(qi), ok);
                _mm256_storeu_pd(ideal[t], tv);

                for (int k = 0; k < 4; ++k)
                {
                    if (kt.kern[t][k] == 0) { continue; }
                    const   int     n   =   kt.node[t][k];
                    const   __m256d kw  =   _mm256_set1_pd(double(kt.kern[t][k]));
                    _mm256_storeu_pd(acc[n], _mm256_add_pd(_mm256_loadu_pd(acc[n]),
                                                           _mm256_mul_pd(kw, tv)));
                }
            }

            double  grid[k_gridCount][4];
            for (int i = 0; i < k_gridCount; ++i)
            {
                if (kt.den[i] > 0.0)
                {
                    _mm256_storeu_pd(grid[i], _mm256_div_pd(_mm256_loadu_pd(acc[i]),
                                                            _mm256_set1_pd(kt.den[i])));
                }
                else
                {
                    _mm256_storeu_pd(grid[i], zero);
                }
            }

            /// 雅可比迭代:残差按核分摊,核平方和归一化
            for (int iter = 0; iter < 4; ++iter)
            {
                double  rAcc[k_gridCount][4];
                for (int i = 0; i < k_gridCount; ++i)   { _mm256_storeu_pd(rAcc[i], zero); }
                for (int t = 0; t < k_texelCount; ++t)
                {
                    __m256d sum =   _mm256_set1_pd(8.0);
                    for (int k = 0; k < 4; ++k)
                    {
                        if (kt.kern[t][k] == 0) { continue; }
                        const   __m256d g   =   _mm256_loadu_pd(grid[kt.node[t][k]]);
                        sum =   _mm256_add_pd(sum, _mm256_mul_pd(_mm256_set1_pd(double(kt.kern[t][k])), g));
                    }
                    /// sum / 16 与 sum * 0.0625 在二进制浮点上完全等价(16 是 2 的幂)
                    const   __m256d resid   =   _mm256_sub_pd(_mm256_loadu_pd(ideal[t]),
                                                              _mm256_mul_pd(sum, _mm256_set1_pd(0.0625)));
                    for (int k = 0; k < 4; ++k)
                    {
                        if (kt.kern[t][k] == 0) { continue; }
                        const   int     n   =   kt.node[t][k];
                        const   __m256d kw  =   _mm256_set1_pd(double(kt.kern[t][k]));
                        _mm256_storeu_pd(rAcc[n], _mm256_add_pd(_mm256_loadu_pd(rAcc[n]),
                                                                _mm256_mul_pd(kw, resid)));
                    }
                }
                for (int i = 0; i < k_gridCount; ++i)
                {
                    if (kt.rDen[i] > 0.0)
                    {
                        const   __m256d inc =   _mm256_div_pd(_mm256_loadu_pd(rAcc[i]),
                                                              _mm256_set1_pd(kt.rDen[i]));
                        const   __m256d nv  =   _mm256_add_pd(_mm256_loadu_pd(grid[i]), inc);
                        _mm256_storeu_pd(grid[i], _mm256_max_pd(zero, _mm256_min_pd(_mm256_set1_pd(64.0), nv)));
                    }
                }
            }

            /// 量化:逐块调用 16 路量化搜索内核(与标量用的是同一个)
            int     qv[4][k_gridCount];
            for (int i = 0; i < k_gridCount; ++i)
            {
                __m128i qi  =   _mm256_cvttpd_epi32(_mm256_add_pd(_mm256_loadu_pd(grid[i]),
                                                                  _mm256_set1_pd(0.5)));
                qi  =   _mm_min_epi32(_mm_max_epi32(qi, _mm_setzero_si128()), _mm_set1_epi32(64));
                int     tv[4];
                _mm_storeu_si128(reinterpret_cast<__m128i*>(tv), qi);
                for (int l = 0; l < 4; ++l) { qv[l][i] = tv[l]; }
            }
            for (int l = 0; l < 4; ++l)
            {
                int     idx[k_gridCount];
                astc8x8Avx2QuantizeGrid(qv[l], idx);
                for (int i = 0; i < k_gridCount; ++i)
                {
                    b.wIdx[i][l]    =   idx[i];
                    b.wVal[i][l]    =   int(k_weightUnquant16[idx[i]]);
                }
            }
        }

        /// <summary>
        /// 一次端点细化:固定(已量化的)权重做逐通道最小二乘
        /// </summary>
        /// <param name="b">输入/输出:批次状态(读 texel / wVal,写 ep0 / ep1)</param>
        void    refineBatchOnce(Batch4& b)
        {
            const   BatchTable& kt      =   k_batchTable;
            const   __m256d     zero    =   _mm256_setzero_pd();
            const   __m256d     v64     =   _mm256_set1_pd(64.0);
            const   __m256d     v255    =   _mm256_set1_pd(255.0);

            /// 上采样:每个 texel 的实际权重(与解码端同一算术,含 +8 舍入)
            double  tw[k_texelCount][4];
            for (int t = 0; t < k_texelCount; ++t)
            {
                __m256i s   =   _mm256_set1_epi32(8);
                for (int k = 0; k < 4; ++k)
                {
                    if (kt.kern[t][k] == 0) { continue; }
                    const   __m256i g   =   _mm256_loadu_si256(
                                              reinterpret_cast<const __m256i*>(b.wVal[kt.node[t][k]]));
                    s   =   _mm256_add_epi32(s, _mm256_mullo_epi32(_mm256_set1_epi32(kt.kern[t][k]), g));
                }
                _mm256_storeu_pd(tw[t], _mm256_cvtepi32_pd(_mm256_castsi256_si128(_mm256_srai_epi32(s, 4))));
            }

            /// 权重矩 a/b/c(每通道独立,texel 升序)
            __m256d ma  =   zero;
            __m256d mb  =   zero;
            __m256d mc  =   zero;
            for (int t = 0; t < k_texelCount; ++t)
            {
                const   __m256d w   =   _mm256_loadu_pd(tw[t]);
                const   __m256d iw  =   _mm256_sub_pd(v64, w);
                ma  =   _mm256_add_pd(ma, _mm256_mul_pd(iw, iw));
                mb  =   _mm256_add_pd(mb, _mm256_mul_pd(iw, w));
                mc  =   _mm256_add_pd(mc, _mm256_mul_pd(w, w));
            }
            const   __m256d det     =   _mm256_sub_pd(_mm256_mul_pd(ma, mc), _mm256_mul_pd(mb, mb));
            const   __m256d solvem  =   _mm256_cmp_pd(_mm256_andnot_pd(_mm256_set1_pd(-0.0), det),
                                                      _mm256_set1_pd(1e-9), _CMP_GT_OQ);
            const   __m256d noAlpha =   _mm256_castsi256_pd(_mm256_loadu_si256(
                                                            reinterpret_cast<const __m256i*>(b.noAlpha)));

            for (int c = 0; c < 4; ++c)
            {
                __m256d d0  =   zero;
                __m256d d1  =   zero;
                for (int t = 0; t < k_texelCount; ++t)
                {
                    const   __m256d w   =   _mm256_loadu_pd(tw[t]);
                    const   __m256d iw  =   _mm256_sub_pd(v64, w);
                    /// 与标量同口径:double(rgba) * 64.0(2 的幂,精确)
                    const   __m256d v   =   _mm256_mul_pd(_mm256_loadu_pd(b.texel[t][c]), v64);
                    d0  =   _mm256_add_pd(d0, _mm256_mul_pd(iw, v));
                    d1  =   _mm256_add_pd(d1, _mm256_mul_pd(w, v));
                }

                const   __m256d e0  =   _mm256_loadu_pd(b.ep0[c]);
                const   __m256d e1  =   _mm256_loadu_pd(b.ep1[c]);
                __m256d n0  =   _mm256_div_pd(_mm256_sub_pd(_mm256_mul_pd(d0, mc), _mm256_mul_pd(d1, mb)), det);
                __m256d n1  =   _mm256_div_pd(_mm256_sub_pd(_mm256_mul_pd(ma, d1), _mm256_mul_pd(mb, d0)), det);
                n0  =   _mm256_blendv_pd(e0, n0, solvem);
                n1  =   _mm256_blendv_pd(e1, n1, solvem);
                n0  =   _mm256_max_pd(zero, _mm256_min_pd(v255, n0));
                n1  =   _mm256_max_pd(zero, _mm256_min_pd(v255, n1));
                if (c == 3)
                {
                    /// 不透明块(chans=3)不参与 alpha 拟合,保持原值
                    n0  =   _mm256_blendv_pd(n0, e0, noAlpha);
                    n1  =   _mm256_blendv_pd(n1, e1, noAlpha);
                }
                _mm256_storeu_pd(b.ep0[c], n0);
                _mm256_storeu_pd(b.ep1[c], n1);
            }
        }
    }

    /// <summary>
    /// AVX2 合批内核:两轮"权重拟合 → 端点细化"(4 个块并行)
    /// </summary>
    /// <param name="rgba">4 个块的 texel(紧凑 RGBA8)</param>
    /// <param name="chans">4 个块各自的通道数(3 或 4)</param>
    /// <param name="ep0">输入/输出:4 个块的端点 0([块通道][颜色通道])</param>
    /// <param name="ep1">输入/输出:4 个块的端点 1</param>
    /// <param name="wIdx">输出:4 个块的网格量化索引([块通道][节点])</param>
    /// <param name="wVal">输出:4 个块的网格反量化权重</param>
    void    astc8x8Avx2FitRefineBatch(const uint8* const* rgba,const int* chans,
                                      double* ep0,double* ep1,int* wIdx,int* wVal)
    {
        Batch4  b;
        buildBatch(b, rgba, chans, ep0, ep1);
        for (int iter = 0; iter < 2; ++iter)
        {
            fitBatchOnce(b);
            refineBatchOnce(b);
        }
        storeBatchEndpoints(b, ep0, ep1);
        storeBatchWeights(b, wIdx, wVal);
    }

    /// <summary>
    /// AVX2 合批内核:一次权重拟合(4 个块并行)
    /// </summary>
    /// <param name="rgba">4 个块的 texel(紧凑 RGBA8)</param>
    /// <param name="chans">4 个块各自的通道数(3 或 4)</param>
    /// <param name="ep0">4 个块的端点 0([块通道][颜色通道])</param>
    /// <param name="ep1">4 个块的端点 1</param>
    /// <param name="wIdx">输出:4 个块的网格量化索引([块通道][节点])</param>
    /// <param name="wVal">输出:4 个块的网格反量化权重</param>
    void    astc8x8Avx2FitBatch(const uint8* const* rgba,const int* chans,
                                const double* ep0,const double* ep1,int* wIdx,int* wVal)
    {
        Batch4  b;
        buildBatch(b, rgba, chans, ep0, ep1);
        fitBatchOnce(b);
        storeBatchWeights(b, wIdx, wVal);
    }
}

#endif
