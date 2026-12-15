/// test.texture.blockcodec.bench
/// 块压缩 CPU 编解码性能基准(纯 CPU, 不需要显卡):
///   1. 解码对比:openS3TC_DXT1/3/5(外部 LUT 解码器) vs FEBlockDecoder(bcdec)
///      - openS3TC 只有解码实现,没有编码能力
///   2. 编码对比:FEBc1~FEBc5(各含标量/SSE2/AVX2 三后端)逐块 vs 整图路径
///      - openS3TC 只有解码实现,没有编码能力
///      - 同时逐字节校验不同实现之间的块数据一致性
///   3. 正确性:两种解码器输出逐像素对比(平均/最大误差、不一致像素占比)
///   4. openS3TC 首次调用包含 LUT 构建,单独计时
/// 用法:
///   test.texture.blockcodec.bench.exe [--size 1024] [--runs 9]

#include    <cstdio>
#include    <cstdlib>
#include    <cstring>
#include    <cstdint>
#include    <chrono>
#include    <algorithm>
#include    <vector>

#include    "../../../inc/FEFormatHelper.hpp"
#include    "../../../core/image/FEBlockDecoder.hpp"
/// 自研 BC 块编码器:每种格式一个独立模块(各含标量 / SSE2 / AVX2 三后端)
#include    "../../../core/image/FEBc1.h"
#include    "../../../core/image/FEBc2.h"
#include    "../../../core/image/FEBc3.h"
#include    "../../../core/image/FEBc4.h"
#include    "../../../core/image/FEBc5.h"

/// openS3TC 解码器为可选的对比实现:源文件存在时参与基准,否则自动跳过
#if  defined(__has_include)
#   if  __has_include("../../../core/image/openS3TC_DXT1.h")
#       define  BENCH_HAS_OPENS3TC 1
#   endif
#endif
#if  defined(BENCH_HAS_OPENS3TC)
#include    "../../../core/image/openS3TC_DXT1.h"
#include    "../../../core/image/openS3TC_DXT3.h"
#include    "../../../core/image/openS3TC_DXT5.h"
#endif

using   namespace   FE;

namespace
{
    int     g_width     =   1024;
    int     g_height    =   1024;
    int     g_runs      =   9;
    const   int k_warmup =   3;

    using   Clock   =   std::chrono::high_resolution_clock;

    inline  double  msSince(Clock::time_point begin)
    {
        return  std::chrono::duration<double,std::milli>(Clock::now() - begin).count();
    }

    /// <summary>
    /// 确定性伪随机(仅用于生成有噪声的 RGBA8 源图,保证多次运行输入一致)
    /// </summary>
    struct  Rng
    {
        uint32  _state  =   0x12345678u;
        inline  uint32  next()
        {
            _state  ^=  _state << 13;
            _state  ^=  _state >> 17;
            _state  ^=  _state << 5;
            return  _state;
        }
    };

    /// <summary>
    /// 生成 RGBA8 源图:暖色渐变 + 高频噪声(既含平坦区也含细节,避免极端数据)
    /// </summary>
    void    makeSourceImage(uint8s& pixels)
    {
        pixels.resize(size_t(g_width) * g_height * 4);
        Rng     rng;
        for (int y = 0; y < g_height; ++y)
        {
            for (int x = 0; x < g_width; ++x)
            {
                uint8*  p   =   pixels.data() + (size_t(y) * g_width + x) * 4;
                const   uint32  noise   =   rng.next();
                p[0]    =   uint8((x * 255) / (g_width - 1) + (noise & 15));
                p[1]    =   uint8((y * 255) / (g_height - 1) + ((noise >> 8) & 15));
                p[2]    =   uint8(((x + y) * 127) / (g_width + g_height - 2) + ((noise >> 16) & 15));
                p[3]    =   0xFFu;
            }
        }
    }

    /// <summary>
    /// 按 4x4 块收集 RGBA8 像素(64B/块,raster 行序),供编码器输入
    /// </summary>
    void    gatherBlocks(const uint8s& image,uint8s& blocks)
    {
        const   int     bw  =   (g_width + 3) / 4;
        const   int     bh  =   (g_height + 3) / 4;
        blocks.resize(size_t(bw) * bh * 64);
        for (int by = 0; by < bh; ++by)
        {
            for (int bx = 0; bx < bw; ++bx)
            {
                uint8*  dst =   blocks.data() + (size_t(by) * bw + bx) * 64;
                for (int y = 0; y < 4; ++y)
                {
                    const   int     sy  =   (std::min)(by * 4 + y,g_height - 1);
                    for (int x = 0; x < 4; ++x)
                    {
                        const   int     sx  =   (std::min)(bx * 4 + x,g_width - 1);
                        memcpy(dst + (y * 4 + x) * 4,
                               image.data() + (size_t(sy) * g_width + sx) * 4,4);
                    }
                }
            }
        }
    }

    /// <summary>
    /// 单块编码:按目标格式分派到对应的单格式模块(模块内部自动调度后端)
    /// </summary>
    /// <param name="fmt">目标块压缩格式</param>
    /// <param name="block">4x4 RGBA8 块(64 字节)</param>
    /// <param name="out">目标块数据缓冲</param>
    /// <param name="quality">质量参数(仅 BC2 生效)</param>
    void    encodeOneBlock(FEFormat fmt,const uint8* block,uint8* out,int quality)
    {
        switch (fmt)
        {
        case    FMT_BC1_RGB_UNORM:
        case    FMT_BC1_RGB_SRGB:
        case    FMT_BC1_RGBA_UNORM:
        case    FMT_BC1_RGBA_SRGB:
            FEBc1::encodeBlock(block,out,quality);
            break;
        case    FMT_BC2_UNORM:
        case    FMT_BC2_SRGB:
            FEBc2::encodeBlock(block,out,quality);
            break;
        case    FMT_BC3_UNORM:
        case    FMT_BC3_SRGB:
            FEBc3::encodeBlock(block,out,quality);
            break;
        case    FMT_BC4_UNORM:
            FEBc4::encodeBlock(block,out,quality);
            break;
        case    FMT_BC5_UNORM:
            FEBc5::encodeBlock(block,out,quality);
            break;
        default:
            break;
        }
    }

    /// <summary>
    /// 逐块编码(各格式模块内部按 CPU 能力自动调度后端)
    /// </summary>
    void    encodeBlocks(FEFormat fmt,const uint8s& blocks,uint8s& encoded,int quality)
    {
        const   size_t  blockByte   =   FEFormatHelper::sizeOf(fmt);
        const   size_t  blockCount  =   blocks.size() / 64;
        encoded.resize(blockCount * blockByte);
        for (size_t i = 0; i < blockCount; ++i)
        {
            encodeOneBlock(fmt,
                           blocks.data() + i * 64,
                           encoded.data() + i * blockByte,
                           quality);
        }
    }

    /// <summary>
    /// 用 FEBlockDecoder(bcdec) 解码全部块到 RGBA8
    /// </summary>
    void    decodeBlocksBcdec(FEFormat fmt,const uint8s& encoded,uint8s& rgba)
    {
        const   size_t  blockByte   =   FEFormatHelper::sizeOf(fmt);
        const   int     bw          =   (g_width + 3) / 4;
        const   int     bh          =   (g_height + 3) / 4;
        const   int     pitch       =   g_width * 4;
        rgba.resize(size_t(g_width) * g_height * 4);
        for (int by = 0; by < bh; ++by)
        {
            for (int bx = 0; bx < bw; ++bx)
            {
                const   size_t  index   =   size_t(by) * bw + bx;
                BlockDecoderImpl::decodeBC(fmt,
                                           encoded.data() + index * blockByte,
                                           rgba.data() + size_t(by * 4) * pitch + size_t(bx * 4) * 4,
                                           pitch);
            }
        }
    }

#if  defined(BENCH_HAS_OPENS3TC)
    /// <summary>
    /// 用 openS3TC 解码整图(BC1/BC2/BC3 各自独立入口)
    /// </summary>
    void    decodeBlocksS3TC(int bc,const uint8s& encoded,uint8s& rgba)
    {
        rgba.resize(size_t(g_width) * g_height * 4);
        byte*   src =   const_cast<byte*>(encoded.data());
        byte*   dst =   rgba.data();
        if (bc == 1)
            DXT1Decompress(uint(g_width),uint(g_height),src,dst);
        else if (bc == 2)
            DXT3Decompress(uint(g_width),uint(g_height),src,dst);
        else
            DXT5Decompress(uint(g_width),uint(g_height),src,dst);
    }
#endif

    /// <summary>
    /// 做 k_warmup 次预热后取 k_runs 次中最快的耗时(ms),降低调度抖动影响
    /// </summary>
    template<class TFunc>
    double  benchMs(TFunc&& fn)
    {
        for (int i = 0; i < k_warmup; ++i)
            fn();
        double  best    =   1e30;
        for (int i = 0; i < g_runs; ++i)
        {
            const   auto    begin   =   Clock::now();
            fn();
            best    =   (std::min)(best,msSince(begin));
        }
        return  best;
    }

    /// <summary>
    /// 逐像素对比两种解码结果(同时给出 R/G/B/A 各通道平均误差)
    /// </summary>
    void    compareOutput(const uint8s& lhs,const uint8s& rhs,double& meanAbs,uint32& maxAbs,double& diffRatio,double channelMean[4])
    {
        uint64  sum     =   0;
        uint64  diffPx  =   0;
        uint32  maxDiff =   0;
        uint64  channelSum[4]   =   {0,0,0,0};
        const   size_t  pixels  =   lhs.size() / 4;
        for (size_t i = 0; i < pixels; ++i)
        {
            bool    diff    =   false;
            for (int c = 0; c < 4; ++c)
            {
                const   int d   =   std::abs(int(lhs[i * 4 + c]) - int(rhs[i * 4 + c]));
                sum             +=  uint64(d);
                channelSum[c]   +=  uint64(d);
                maxDiff =   (std::max)(maxDiff,uint32(d));
                diff    =   diff || (d != 0);
            }
            if (diff)
                ++diffPx;
        }
        const   double  channels    =   double(pixels) * 4.0;
        meanAbs     =   channels > 0.0 ? double(sum) / channels : 0.0;
        maxAbs      =   maxDiff;
        diffRatio   =   pixels > 0 ? double(diffPx) / double(pixels) : 0.0;
        for (int c = 0; c < 4; ++c)
            channelMean[c]  =   pixels > 0 ? double(channelSum[c]) / double(pixels) : 0.0;
    }

    /// <summary>
    /// 打印一行解码对比结果(耗时 / 吞吐 / 相对加速比)
    /// </summary>
    void    printDecodeRow(const char* label,double ms,double baseMs)
    {
        const   double  mp      =   double(g_width) * g_height / 1.0e6;
        const   double  speed   =   ms > 0.0 ? mp / (ms * 1.0e-3) : 0.0;
        printf("  %-6s %8.2f ms %9.1f MP/s",label,ms,speed);
        if (baseMs > 0.0)
            printf("   (%.2fx)",baseMs / ms);
        printf("\n");
    }

    /// <summary>
    /// 统计两块数据的差异字节数(用于验证不同实现输出的块字节是否一致)
    /// </summary>
    size_t  countDiffBytes(const uint8s& lhs,const uint8s& rhs)
    {
        size_t  diff    =   0;
        const   size_t  count   =   (std::min)(lhs.size(),rhs.size());
        for (size_t i = 0; i < count; ++i)
        {
            if  (lhs[i] != rhs[i])
                ++diff;
        }
        return  diff;
    }

    /// <summary>
    /// 编码对比:BC1/BC3 模块内三套后端(标量 / SSE2 / AVX2)整图编码,
    /// 并逐字节校验三种实现的块数据是否一致
    /// </summary>
    /// <param name="bc3">true:BC3;false:BC1</param>
    /// <param name="image">RGBA8 源图</param>
    /// <param name="msRef">逐块编码路径的参考耗时(ms),仅用于横向比较</param>
    void    benchPlaneBackends(bool bc3,const uint8s& image,double msRef)
    {
        const   size_t  blockCount  =   size_t((g_width + 3) / 4) * ((g_height + 3) / 4);
        const   size_t  blockBytes  =   bc3 ? 16 : 8;
        const   double  mp          =   double(g_width) * g_height / 1.0e6;

        uint8s  encScalar(blockCount * blockBytes);
        uint8s  encSSE2(blockCount * blockBytes);
        uint8s  encAVX2(blockCount * blockBytes);

        auto    encodeScalar    =   [&]
        {
            if  (bc3)
                FEBc3::encodeImageScalar(image.data(),g_width,g_height,encScalar.data());
            else
                FEBc1::encodeImageScalar(image.data(),g_width,g_height,encScalar.data());
        };
        encodeScalar();
        const   double  msScalar    =   benchMs(encodeScalar);

        double  msSSE2  =   0.0;
        if  (bc3 ? FEBc3::isBackendAvailable(FEBc3::BACKEND_SSE2) :
                   FEBc1::isBackendAvailable(FEBc1::BACKEND_SSE2))
        {
            auto    encodeSSE2  =   [&]
            {
                if  (bc3)
                    FEBc3::encodeImageSSE2(image.data(),g_width,g_height,encSSE2.data());
                else
                    FEBc1::encodeImageSSE2(image.data(),g_width,g_height,encSSE2.data());
            };
            encodeSSE2();
            msSSE2  =   benchMs(encodeSSE2);
        }

        double  msAVX2  =   0.0;
        if  (bc3 ? FEBc3::isBackendAvailable(FEBc3::BACKEND_AVX2) :
                   FEBc1::isBackendAvailable(FEBc1::BACKEND_AVX2))
        {
            auto    encodeAVX2  =   [&]
            {
                if  (bc3)
                    FEBc3::encodeImageAVX2(image.data(),g_width,g_height,encAVX2.data());
                else
                    FEBc1::encodeImageAVX2(image.data(),g_width,g_height,encAVX2.data());
            };
            encodeAVX2();
            msAVX2  =   benchMs(encodeAVX2);
        }

        printf("  编码(%s 整图后端):\n",bc3 ? "FEBc3" : "FEBc1");
        printf("  标量   %8.2f ms %9.1f MP/s   (相对逐块编码器 %.2fx)\n",
               msScalar,mp / (msScalar * 1.0e-3),msRef / msScalar);
        if  (msSSE2 > 0.0)
            printf("  SSE2   %8.2f ms %9.1f MP/s   (相对标量 %.2fx, 相对逐块编码器 %.2fx)\n",
                   msSSE2,mp / (msSSE2 * 1.0e-3),msScalar / msSSE2,msRef / msSSE2);
        if  (msAVX2 > 0.0)
        {
            printf("  AVX2   %8.2f ms %9.1f MP/s   (相对标量 %.2fx",msAVX2,
                   mp / (msAVX2 * 1.0e-3),msScalar / msAVX2);
            if  (msSSE2 > 0.0)
                printf(", 相对 SSE2 %.2fx",msSSE2 / msAVX2);
            printf(", 相对逐块编码器 %.2fx)\n",msRef / msAVX2);
        }
        else
            printf("  AVX2   当前 CPU/平台不支持或未提供实现,跳过\n");

        /// ---- 逐字节一致性:标量 vs SSE2、标量 vs AVX2、SSE2 vs AVX2 ----
        if  (msSSE2 > 0.0)
            printf("  块字节差异:标量-SSE2 %zu 字节",countDiffBytes(encScalar,encSSE2));
        if  (msAVX2 > 0.0)
        {
            if  (msSSE2 > 0.0)
                printf(", 标量-AVX2 %zu 字节, SSE2-AVX2 %zu 字节",
                       countDiffBytes(encScalar,encAVX2),countDiffBytes(encSSE2,encAVX2));
            else
                printf("  块字节差异:标量-AVX2 %zu 字节",countDiffBytes(encScalar,encAVX2));
        }
        if  (msSSE2 > 0.0 || msAVX2 > 0.0)
            printf("\n");
        printf("  (块数据共 %zu 字节)\n",blockCount * blockBytes);
    }

    /// <summary>
    /// 基准单个 BC 格式:解码 openS3TC vs bcdec + 编码参考
    /// </summary>
    void    benchOneFormat(int bc,const char* label,const uint8s& source,FEFormat fmt)
    {
        uint8s  blocks;
        gatherBlocks(source,blocks);

        /// ---- 编码参考(FEBc1~FEBc5 逐块):openS3TC 无编码能力 ----
        uint8s  encoded128;
        encodeBlocks(fmt,blocks,encoded128,128);
        const   double  enc128  =   benchMs([&]{ encodeBlocks(fmt,blocks,encoded128,128); });

        uint8s  encodedHQ;
        encodeBlocks(fmt,blocks,encodedHQ,160);
        const   double  encHQ   =   benchMs([&]{ encodeBlocks(fmt,blocks,encodedHQ,160); });

        /// ---- 解码:FEBlockDecoder(bcdec) ----
        uint8s  outBcdec;
        decodeBlocksBcdec(fmt,encoded128,outBcdec);
        const   double  decBcdec    =   benchMs([&]{ decodeBlocksBcdec(fmt,encoded128,outBcdec); });

#if  defined(BENCH_HAS_OPENS3TC)
        /// ---- 解码:openS3TC ----
        uint8s  outS3TC;
        decodeBlocksS3TC(bc,encoded128,outS3TC);
        const   double  decS3TC =   benchMs([&]{ decodeBlocksS3TC(bc,encoded128,outS3TC); });

        /// ---- 正确性对比 ----
        double  meanAbs =   0.0;
        double  diffRatio   =   0.0;
        uint32  maxAbs  =   0;
        double  channelMean[4]  =   {0,0,0,0};
        compareOutput(outS3TC,outBcdec,meanAbs,maxAbs,diffRatio,channelMean);
#endif

        /// ---- 编码:FEBc1 / FEBc3 模块内三套后端,BC1/BC3 才有实现 ----
        /// ---- 输出 ----
        printf("\n=== %s (BC%d) ===\n",label,bc);
        printf("  解码(1024x1024 -> RGBA8):\n");
#if  defined(BENCH_HAS_OPENS3TC)
        printDecodeRow("openS3TC",decS3TC,decBcdec);
#else
        printf("  (openS3TC 源文件不在仓库,跳过该解码对比)\n");
#endif
        printDecodeRow("bcdec",decBcdec,0.0);
        printf("  编码(FEBc1~FEBc5 逐块自动调度):\n");
        printf("  q=128  %8.2f ms %9.1f MP/s\n",enc128,
               (double(g_width) * g_height / 1.0e6) / (enc128 * 1.0e-3));
        printf("  q=160  %8.2f ms %9.1f MP/s\n",encHQ,
               (double(g_width) * g_height / 1.0e6) / (encHQ * 1.0e-3));
        if  (bc == 1 || bc == 3)
            benchPlaneBackends(bc == 3,source,enc128);
#if  defined(BENCH_HAS_OPENS3TC)
        printf("  解码一致性:平均误差 %.3f / 最大误差 %u / 不一致像素 %.2f%%\n",
               meanAbs,maxAbs,diffRatio * 100.0);
        printf("  分通道平均误差: R %.3f  G %.3f  B %.3f  A %.3f\n",
               channelMean[0],channelMean[1],channelMean[2],channelMean[3]);
#endif
    }

#if  defined(BENCH_HAS_OPENS3TC)
    /// <summary>
    /// 测量 openS3TC 首次调用(LUT 构建)的固定开销
    /// </summary>
    void    benchS3TCLutBuild(const uint8s& blocks)
    {
        uint8s  rgba;
        rgba.resize(size_t(g_width) * g_height * 4);
        printf("\n=== openS3TC 首次调用(LUT 构建 + 首帧解码) ===\n");
        for (int bc = 1; bc <= 3; ++bc)
        {
            if (bc == 1)    DXT1ReleaseLUTs();
            else if (bc == 2)   DXT3ReleaseLUTs();
            else                DXT5ReleaseLUTs();
            const   auto    begin   =   Clock::now();
            decodeBlocksS3TC(bc,blocks,rgba);
            printf("  BC%d    %8.2f ms\n",bc,msSince(begin));
        }
    }
#endif
}

int     main(int argc,char** argv)
{
    for (int i = 1; i < argc; ++i)
    {
        if  (strcmp(argv[i],"--size") == 0 && i + 1 < argc)
            g_width =   g_height    =   atoi(argv[++i]);
        else if (strcmp(argv[i],"--runs") == 0 && i + 1 < argc)
            g_runs  =   atoi(argv[++i]);
    }
    if  (g_width < 16 || g_height < 16 || g_runs < 1)
    {
        printf("invalid arguments\n");
        return  1;
    }

#if  defined(BENCH_HAS_OPENS3TC)
    /// 统一 openS3TC 输出为 RGBA,便于与 bcdec 逐像素对比
    DXT1SetOutputPixelFormat(DXT1PixelFormat_RGBA);
    DXT3SetOutputPixelFormat(DXT3PixelFormat_RGBA);
    DXT5SetOutputPixelFormat(DXT5PixelFormat_RGBA);
#endif

    uint8s  source;
    makeSourceImage(source);

    printf("块压缩 CPU 基准: %dx%d, 单线程, best of %d (预热 %d 次)\n",
           g_width,g_height,g_runs,k_warmup);
#if  defined(BENCH_HAS_OPENS3TC)
    printf("说明: openS3TC 仅提供解码;FEBc1~FEBc5 提供编码\n");
#else
    printf("说明: openS3TC 源文件不在仓库;FEBc1~FEBc5 提供编码\n");
#endif

    benchOneFormat(1,"DXT1",source,FMT_BC1_RGBA_UNORM);
    benchOneFormat(2,"DXT3",source,FMT_BC2_UNORM);
    benchOneFormat(3,"DXT5",source,FMT_BC3_UNORM);

#if  defined(BENCH_HAS_OPENS3TC)
    uint8s  blocks;
    gatherBlocks(source,blocks);
    benchS3TCLutBuild(blocks);

    DXT1ReleaseLUTs();
    DXT3ReleaseLUTs();
    DXT5ReleaseLUTs();
#endif
    return  0;
}
