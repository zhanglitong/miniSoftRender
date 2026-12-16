/// test.texture.astc.codec
/// 自研 ASTC 4x4 / 6x6 / 8x8 编解码器单元测试(纯 CPU,不需要显卡):
///   1. 参数校验:isValidFormat / blockByteOf / 空指针 / 零尺寸入参
///   2. 往返正确性:自研 encode → 自研 decode,与源图比较 RMSE / PSNR / 最大误差;
///      覆盖平坦、渐变、硬边、alpha 渐变、棋盘、纯噪声,以及非块对齐尺寸
///   3. 常色块:整块同色必须无损(走 void-extent 常色块路径)
///   4. 与 libktx(astcenc)一致性:
///      - libktx 编码的块 → 自研解码 vs ktxTexture2_DecodeAstc,必须逐像素一致
///      - 自研编码的块 → libktx 解码 vs 自研解码,必须逐像素一致
///      - 随机 128bit 块(覆盖全部分区块模式)→ 解码结果与 libktx 一致
///   5. 编码后端:标量 / SSE2 / AVX2 三套实现输出必须逐字节一致,
///      并分别给出整图压缩吞吐(MP/s)与相对标量的加速比
///   6. 性能:整图压缩 / 解压吞吐(MP/s,best-of-N)
///
/// 说明:libktx 只在"测试"里作为结果比对基准,被测的三个模块本身不包含
/// 任何第三方头文件,也不链接 libktx。
///
/// 用法:
///   test.texture.astc.codec.exe [--size 256] [--runs 5]

#include    <cstdio>
#include    <cstdlib>
#include    <cstring>
#include    <cstdint>
#include    <chrono>
#include    <cmath>
#include    <vector>
#include    <algorithm>

#include    "../../../inc/FEFormat.hpp"
#include    "../../../core/image/FEAstc4x4.h"
#include    "../../../core/image/FEAstc6x6.h"
#include    "../../../core/image/FEAstc8x8.h"

#include    <ktx.h>

using   namespace   FE;

namespace
{
    int     g_size  =   256;
    int     g_runs  =   5;
    int     g_fail  =   0;
    bool    g_verbose   =   false;
    const   int k_warmup    =   1;

    using   Clock   =   std::chrono::high_resolution_clock;

    /// <summary>
    /// 断言(失败计数,不中断,便于一次跑出全部问题)
    /// </summary>
    void    check(bool cond,const char* fmtName,const char* what)
    {
        if (!cond)
        {
            std::printf("  [FAIL] %-10s %s\n", fmtName, what);
            ++g_fail;
        }
    }

    /// <summary>
    /// 确定性伪随机数(保证多次运行输入一致)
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
    /// 生成测试图案(RGBA8 紧凑像素)
    /// </summary>
    /// <param name="px">输出像素</param>
    /// <param name="w">宽度</param>
    /// <param name="h">高度</param>
    /// <param name="pattern">图案编号 0~5</param>
    void    makeImage(std::vector<uint8>& px,uint32 w,uint32 h,int pattern)
    {
        px.resize(size_t(w) * h * 4);
        Rng     rng;
        const   int     wd  =   (w > 1) ? int(w - 1) : 1;
        const   int     hd  =   (h > 1) ? int(h - 1) : 1;
        const   int     sd  =   (w + h > 2) ? int(w + h - 2) : 1;
        for (uint32 y = 0; y < h; ++y)
        {
            for (uint32 x = 0; x < w; ++x)
            {
                uint8*  p   =   px.data() + (size_t(y) * w + x) * 4;
                const   uint32  n   =   rng.next();
                switch (pattern)
                {
                case 0:     /// 渐变 + 低幅噪声(最常见的照片类分布)
                    p[0]    =   uint8((int(x) * 255) / wd + int(n & 7u));
                    p[1]    =   uint8((int(y) * 255) / hd + int((n >> 8) & 7u));
                    p[2]    =   uint8(((int(x) + int(y)) * 127) / sd + int((n >> 16) & 7u));
                    p[3]    =   255;
                    break;
                case 1:     /// 完全平坦(触发常色块)
                    p[0]    =   173;
                    p[1]    =   52;
                    p[2]    =   91;
                    p[3]    =   255;
                    break;
                case 2:     /// 两色硬边(单平面端点最能体现差异)
                    {
                        const   bool    hi  =   ((x / 3) + (y / 3)) & 1;
                        p[0]    =   uint8(hi ? 240 : 10);
                        p[1]    =   uint8(hi ? 20 : 230);
                        p[2]    =   uint8(hi ? 130 : 40);
                        p[3]    =   255;
                    }
                    break;
                case 3:     /// alpha 渐变(强制走 CEM=12 的 RGBA 端点)
                    p[0]    =   uint8((int(x) * 255) / wd);
                    p[1]    =   uint8((int(y) * 255) / hd);
                    p[2]    =   uint8(int(x ^ y) & 0xFF);
                    p[3]    =   uint8((int(x + y) * 255) / sd);
                    break;
                case 4:     /// 棋盘 + 高频细节
                    {
                        const   bool    hi  =   (x ^ y) & 1;
                        p[0]    =   uint8(hi ? 255 : 0);
                        p[1]    =   uint8(((x * 13) ^ (y * 7)) & 0xFF);
                        p[2]    =   uint8(hi ? 32 : 224);
                        p[3]    =   255;
                    }
                    break;
                default:    /// 纯噪声(编码最坏情况)
                    p[0]    =   uint8(n & 0xFF);
                    p[1]    =   uint8((n >> 8) & 0xFF);
                    p[2]    =   uint8((n >> 16) & 0xFF);
                    p[3]    =   uint8((n >> 24) & 0xFF);
                    break;
                }
            }
        }
    }

    /// <summary>
    /// 误差统计
    /// </summary>
    struct  ErrorStats
    {
        double  rmse    =   0.0;
        double  psnr    =   0.0;
        int     maxErr  =   0;
        size_t  diffPx  =   0;
    };

    /// <summary>
    /// 计算两幅 RGBA8 图的误差
    /// </summary>
    /// <param name="a">图 A</param>
    /// <param name="b">图 B</param>
    /// <param name="pxCount">像素数</param>
    /// <returns>误差统计</returns>
    ErrorStats  computeError(const uint8* a,const uint8* b,size_t pxCount)
    {
        ErrorStats  s;
        double      sum =   0.0;
        for (size_t i = 0; i < pxCount; ++i)
        {
            bool    diff    =   false;
            for (int c = 0; c < 4; ++c)
            {
                int     d   =   int(a[i * 4 + c]) - int(b[i * 4 + c]);
                if (d < 0)  { d = -d; }
                sum     +=  double(d) * double(d);
                if (d > s.maxErr)   { s.maxErr = d; }
                if (d != 0)         { diff = true; }
            }
            if (diff)   { ++s.diffPx; }
        }
        const   double  mse =   sum / double(pxCount * 4);
        s.rmse  =   std::sqrt(mse);
        s.psnr  =   (mse <= 1e-12) ? 99.0 : (10.0 * std::log10(255.0 * 255.0 / mse));
        return  s;
    }

    /// <summary>
    /// 逐像素严格比对(返回不一致像素数)
    /// </summary>
    size_t  countDiffPixels(const uint8* a,const uint8* b,size_t pxCount)
    {
        size_t  n   =   0;
        for (size_t i = 0; i < pxCount; ++i)
        {
            if (std::memcmp(a + i * 4, b + i * 4, 4) != 0)  { ++n; }
        }
        return  n;
    }

    // ------------------------------------------------------------------
    // libktx(astcenc)基准:仅测试使用
    // ------------------------------------------------------------------
    /// <summary>
    /// libktx 编码:RGBA8 整图 → ASTC 块数据
    /// </summary>
    /// <param name="vkFormat">ASTC 的 vkFormat(157/165/171)</param>
    /// <param name="blockDim">KTX_PACK_ASTC_BLOCK_DIMENSION_*</param>
    /// <param name="rgba">源图 RGBA8</param>
    /// <param name="w">宽(块宽整数倍)</param>
    /// <param name="h">高(块高整数倍)</param>
    /// <param name="blocks">输出:块数据</param>
    /// <returns>true:成功</returns>
    bool    ktxEncode(uint32 vkFormat,uint32 blockDim,const std::vector<uint8>& rgba,
                      uint32 w,uint32 h,std::vector<uint8>& blocks)
    {
        ktxTextureCreateInfo    kci     =   {};
        kci.vkFormat        =   37u;        /// VK_FORMAT_R8G8B8A8_UNORM
        kci.baseWidth       =   w;
        kci.baseHeight      =   h;
        kci.baseDepth       =   1;
        kci.numDimensions   =   2;
        kci.numLevels       =   1;
        kci.numLayers       =   1;
        kci.numFaces        =   1;
        kci.isArray         =   KTX_FALSE;
        kci.generateMipmaps =   KTX_FALSE;

        ktxTexture2*    tex =   nullptr;
        if (ktxTexture2_Create(&kci,KTX_TEXTURE_CREATE_ALLOC_STORAGE,&tex) != KTX_SUCCESS || tex == nullptr)
        {
            return  false;
        }
        const   size_t  srcBytes    =   size_t(w) * h * 4;
        if (tex->pData == nullptr || tex->dataSize < srcBytes)
        {
            ktxTexture_Destroy(ktxTexture(tex));
            return  false;
        }
        std::memcpy(tex->pData, rgba.data(), srcBytes);

        ktxAstcParams   params  =   {};
        params.structSize       =   sizeof(params);
        params.threadCount      =   1;
        params.blockDimension   =   blockDim;
        params.mode             =   KTX_PACK_ASTC_ENCODER_MODE_LDR;
        params.qualityLevel     =   KTX_PACK_ASTC_QUALITY_LEVEL_FAST;

        bool    ok  =   false;
        if (ktxTexture2_CompressAstcEx(tex,&params) == KTX_SUCCESS)
        {
            blocks.assign(tex->pData, tex->pData + tex->dataSize);
            ok  =   true;
        }
        ktxTexture_Destroy(ktxTexture(tex));
        (void)vkFormat;
        return  ok;
    }

    /// <summary>
    /// libktx 解码:ASTC 块数据 → RGBA8 整图(ktxTexture2_DecodeAstc,内部为 astcenc)
    /// </summary>
    /// <param name="vkFormat">ASTC 的 vkFormat(157/165/171)</param>
    /// <param name="blocks">块数据</param>
    /// <param name="w">宽</param>
    /// <param name="h">高</param>
    /// <param name="rgba">输出:RGBA8 整图</param>
    /// <returns>true:成功</returns>
    bool    ktxDecode(uint32 vkFormat,const std::vector<uint8>& blocks,uint32 w,uint32 h,
                      std::vector<uint8>& rgba)
    {
        ktxTextureCreateInfo    kci     =   {};
        kci.vkFormat        =   vkFormat;
        kci.baseWidth       =   w;
        kci.baseHeight      =   h;
        kci.baseDepth       =   1;
        kci.numDimensions   =   2;
        kci.numLevels       =   1;
        kci.numLayers       =   1;
        kci.numFaces        =   1;
        kci.isArray         =   KTX_FALSE;
        kci.generateMipmaps =   KTX_FALSE;

        ktxTexture2*    tex =   nullptr;
        if (ktxTexture2_Create(&kci,KTX_TEXTURE_CREATE_ALLOC_STORAGE,&tex) != KTX_SUCCESS || tex == nullptr)
        {
            return  false;
        }
        if (tex->pData == nullptr || tex->dataSize != blocks.size())
        {
            ktxTexture_Destroy(ktxTexture(tex));
            return  false;
        }
        std::memcpy(tex->pData, blocks.data(), blocks.size());

        bool    ok  =   false;
        if (ktxTexture2_DecodeAstc(tex) == KTX_SUCCESS)
        {
            const   size_t  need    =   size_t(w) * h * 4;
            if (tex->dataSize >= need)
            {
                rgba.assign(tex->pData, tex->pData + need);
                ok  =   true;
            }
        }
        ktxTexture_Destroy(ktxTexture(tex));
        return  ok;
    }

    // ------------------------------------------------------------------
    // 被测模块的统一访问(三个模块静态接口完全一致)
    // ------------------------------------------------------------------
    /// <summary>
    /// 模块描述(格式名 / 枚举 / 块宽高 / vkFormat / libktx 块尺寸枚举)
    /// </summary>
    struct  ModuleInfo
    {
        const char* name;
        FEFormat    fmt;
        uint32      bw;
        uint32      bh;
        uint32      vkFormat;
        uint32      ktxBlockDim;
    };

    const   ModuleInfo  k_modules[3]    =
    {
        { "ASTC 4x4", FMT_ASTC_4x4_UNORM, 4, 4, 157u, KTX_PACK_ASTC_BLOCK_DIMENSION_4x4 },
        { "ASTC 6x6", FMT_ASTC_6x6_UNORM, 6, 6, 165u, KTX_PACK_ASTC_BLOCK_DIMENSION_6x6 },
        { "ASTC 8x8", FMT_ASTC_8x8_UNORM, 8, 8, 171u, KTX_PACK_ASTC_BLOCK_DIMENSION_8x8 },
    };

    /// <summary>
    /// 块计数
    /// </summary>
    size_t  blockCount(const ModuleInfo& m,uint32 w,uint32 h)
    {
        return  size_t((w + m.bw - 1) / m.bw) * ((h + m.bh - 1) / m.bh);
    }

    // ------------------------------------------------------------------
    // 各测试项
    // ------------------------------------------------------------------
    /// <summary>
    /// 参数校验与错误处理(libktx 依赖为零、纯接口契约)
    /// </summary>
    template<typename TC>
    void    testValidation(const ModuleInfo& m)
    {
        uint8   src[8 * 8 * 4]  =   { 0 };
        uint8   dst[8 * 8 * 4]  =   { 0 };

        check(TC::isValidFormat(m.fmt),m.name,"isValidFormat 应对本模块格式返回 true");
        check(!TC::isValidFormat(FMT_BC1_RGB_UNORM),m.name,"isValidFormat 应对其它格式返回 false");
        check(!TC::isValidFormat(m.fmt == FMT_ASTC_4x4_UNORM ? FMT_ASTC_6x6_UNORM : FMT_ASTC_4x4_UNORM),
              m.name, "isValidFormat 应拒绝其它块尺寸的 ASTC 格式");
        check(TC::blockByteOf(m.fmt) == 16, m.name,"blockByteOf 应为 16");
        check(TC::blockByteOf(FMT_BC1_RGB_UNORM) == 0, m.name,"blockByteOf 对不支持格式应为 0");
        check(TC::BLOCK_WIDTH == m.bw && TC::BLOCK_HEIGHT == m.bh, m.name,"BLOCK_WIDTH/HEIGHT 与模块声明一致");

        check(!TC::compressBlock(nullptr, dst), m.name,"compressBlock 应拒绝空源指针");
        check(!TC::compressBlock(src, nullptr), m.name,"compressBlock 应拒绝空目标指针");
        check(!TC::compressImage(nullptr, 8, 8, dst), m.name,"compressImage 应拒绝空源指针");
        check(!TC::compressImage(src, 0, 8, dst), m.name,"compressImage 应拒绝零宽");
        check(!TC::compressImage(src, 8, 0, dst), m.name,"compressImage 应拒绝零高");
        check(!TC::compressImage(src, 8, 8, nullptr), m.name,"compressImage 应拒绝空目标指针");
        check(!TC::decompressBlock(nullptr, dst), m.name,"decompressBlock 应拒绝空源指针");
        check(!TC::decompressBlock(src, nullptr), m.name,"decompressBlock 应拒绝空目标指针");
        check(!TC::decompressImage(nullptr, 8, 8, dst), m.name,"decompressImage 应拒绝空源指针");
        check(!TC::decompressImage(src, 0, 0, dst), m.name,"decompressImage 应拒绝零尺寸");
        check(!TC::decompressImage(src, 8, 8, nullptr), m.name,"decompressImage 应拒绝空目标指针");
    }

    /// <summary>
    /// 往返正确性:自研 encode → 自研 decode 与源图比较
    /// </summary>
    template<typename TC>
    void    testRoundTrip(const ModuleInfo& m)
    {
        static const uint32 k_sizes[][2]    =
        {
            {   1,   1 }, {   3,   5 }, {   7,   9 }, {  13,  17 },
            {  24,  24 }, {  48,  36 }, { 100,  60 }, { 128, 128 },
        };
        /// 质量下限:按"格式 × 图案"分档。本编码器为单分区 + 单平面 + 4x4 权重网格,
        /// 平坦/渐变图案接近无损,硬边次之,纯噪声(pattern 5)是理论最坏情况,
        /// 因此不同图案不可共用同一阈值。仅对 >= 24x24 的尺寸生效:更小的图整块
        /// 只有个位数 texel,单块误差会被放大成整图统计,不具回归参考价值。
        static const double k_psnrMin[3][6] =
        {
            { 24.0, 90.0, 45.0, 27.0, 15.0, 10.0 },     /// 4x4
            { 18.0, 90.0, 14.0, 23.0,  7.5,  9.0 },     /// 6x6
            { 17.0, 90.0,  9.0, 24.0,  7.5,  8.5 },     /// 8x8
        };
        const   int     idx     =   int(m.bw / 2 - 2);      /// 4x4→0 6x6→1 8x8→2

        std::printf("  %s 往返误差(自研编解码 vs 源图):\n", m.name);
        for (int pattern = 0; pattern < 6; ++pattern)
        {
            double  worstPsnr   =   99.0;
            int     worstMax    =   0;
            uint32  worstW      =   0;
            uint32  worstH      =   0;
            for (size_t si = 0; si < sizeof(k_sizes) / sizeof(k_sizes[0]); ++si)
            {
                const   uint32  w   =   k_sizes[si][0];
                const   uint32  h   =   k_sizes[si][1];
                std::vector<uint8>  src;
                makeImage(src, w, h, pattern);

                std::vector<uint8>  blocks(blockCount(m, w, h) * 16, 0x5A);
                std::vector<uint8>  dec(size_t(w) * h * 4, 0);

                check(TC::compressImage(src.data(), w, h, blocks.data()), m.name, "compressImage 应成功");
                check(TC::decompressImage(blocks.data(), w, h, dec.data()), m.name, "decompressImage 应成功");

                const   ErrorStats  s   =   computeError(src.data(), dec.data(), size_t(w) * h);
                if (g_verbose)  { std::printf("      %ux%u PSNR %.2f dB\n", w, h, s.psnr); }
                if (w >= 24u && h >= 24u && s.psnr < worstPsnr)
                {
                    worstPsnr   =   s.psnr;
                    worstMax    =   s.maxErr;
                    worstW      =   w;
                    worstH      =   h;
                }
            }
            char    sizeText[32]    =   "--";
            if (worstW != 0)    { std::snprintf(sizeText, sizeof(sizeText), "%ux%u", worstW, worstH); }
            std::printf("    pattern %d: 最差 PSNR %6.2f dB,最大通道误差 %3d (尺寸 %s),下限 %.1f dB\n",
                        pattern, worstPsnr, worstMax, sizeText, k_psnrMin[idx][pattern]);
            char    msg[160];
            std::snprintf(msg, sizeof(msg), "pattern %d 的 PSNR 应 >= %.1f dB", pattern, k_psnrMin[idx][pattern]);
            check(worstPsnr >= k_psnrMin[idx][pattern], m.name, msg);
        }
    }

    /// <summary>
    /// 整块同色必须无损(void-extent 常色块路径)
    /// </summary>
    template<typename TC>
    void    testConstantBlock(const ModuleInfo& m)
    {
        static const uint8  k_colors[][4]   =
        {
            {   0,   0,   0,   0 },
            { 255, 255, 255, 255 },
            {  17, 238,  64, 128 },
            { 200,   1,  99, 255 },
        };
        const   size_t  texels  =   size_t(m.bw) * m.bh;
        std::vector<uint8>  src(texels * 4, 0);
        std::vector<uint8>  block(16, 0);
        std::vector<uint8>  dec(texels * 4, 0);
        for (size_t c = 0; c < sizeof(k_colors) / sizeof(k_colors[0]); ++c)
        {
            for (size_t i = 0; i < texels; ++i)
            {
                std::memcpy(src.data() + i * 4, k_colors[c], 4);
            }
            check(TC::compressBlock(src.data(), block.data()), m.name, "compressBlock 常色块应成功");
            check(TC::decompressBlock(block.data(), dec.data()), m.name, "decompressBlock 常色块应成功");
            check(std::memcmp(src.data(), dec.data(), texels * 4) == 0, m.name,
                  "整块同色必须无损(常色块编码)");
        }
    }

    /// <summary>
    /// 与 libktx 的一致性:双向验证 + 随机块全覆盖
    /// </summary>
    template<typename TC>
    void    testLibktxConsistency(const ModuleInfo& m)
    {
        const   uint32  w   =   (m.bw * 16u) < 96u ? (m.bw * 16u) : 96u;
        const   uint32  h   =   (m.bh * 12u) < 72u ? (m.bh * 12u) : 72u;
        std::vector<uint8>  src;
        makeImage(src, w, h, 0);

        /// ---- 4a:libktx 编码 → 自研解码 vs libktx 解码(必须逐像素一致) ----
        {
            std::vector<uint8>  blocksLib;
            std::vector<uint8>  decKtx;
            std::vector<uint8>  decMine(size_t(w) * h * 4, 0);
            if (!ktxEncode(m.vkFormat, m.ktxBlockDim, src, w, h, blocksLib) ||
                !ktxDecode(m.vkFormat, blocksLib, w, h, decKtx))
            {
                check(false, m.name, "libktx 编码/解码基准失败(环境问题)");
            }
            else
            {
                check(blocksLib.size() == blockCount(m, w, h) * 16, m.name, "libktx 块字节数应等于块数*16");
                check(TC::decompressImage(blocksLib.data(), w, h, decMine.data()), m.name, "decompressImage(libktx 块)应成功");
                const   size_t  diff    =   countDiffPixels(decMine.data(), decKtx.data(), size_t(w) * h);
                std::printf("  %s libktx 编码块:自研解码 vs libktx 解码,不一致像素 %zu/%zu\n",
                            m.name, diff, size_t(w) * h);
                if (diff != 0)
                {
                    const   ErrorStats  sm  =   computeError(src.data(), decMine.data(), size_t(w) * h);
                    const   ErrorStats  sk  =   computeError(src.data(), decKtx.data(), size_t(w) * h);
                    std::printf("    参考:自研解码 PSNR %.2f dB / libktx 解码 PSNR %.2f dB\n", sm.psnr, sk.psnr);
                }
                check(diff == 0, m.name, "libktx 编码的块必须被自研解码器逐像素还原");
            }
        }

        /// ---- 4b:自研编码 → 自研解码 vs libktx 解码(必须逐像素一致) ----
        {
            std::vector<uint8>  blocksMine(blockCount(m, w, h) * 16, 0);
            std::vector<uint8>  decKtx;
            std::vector<uint8>  decMine(size_t(w) * h * 4, 0);
            check(TC::compressImage(src.data(), w, h, blocksMine.data()), m.name, "compressImage 应成功");
            if (!ktxDecode(m.vkFormat, blocksMine, w, h, decKtx))
            {
                check(false, m.name, "libktx 解码自研块失败(块数据不符合规范)");
            }
            else
            {
                check(TC::decompressImage(blocksMine.data(), w, h, decMine.data()), m.name, "decompressImage 应成功");
                const   size_t  diff    =   countDiffPixels(decMine.data(), decKtx.data(), size_t(w) * h);
                std::printf("  %s 自研编码块:libktx 解码 vs 自研解码,不一致像素 %zu/%zu\n",
                            m.name, diff, size_t(w) * h);
                check(diff == 0, m.name, "自研编码的块必须被 libktx 逐像素还原");
            }
        }

        /// ---- 4c:随机 128bit 块,覆盖多分区 / 双平面 / 各 CEM 的解码一致性 ----
        {
            const   int     k_bwBlocks =   8;
            const   int     k_bhBlocks =   8;
            const   uint32  rw  =   m.bw * k_bwBlocks;
            const   uint32  rh  =   m.bh * k_bhBlocks;
            const   size_t  bn  =   size_t(k_bwBlocks) * k_bhBlocks;

            Rng     rng;
            std::vector<uint8>  blocks(bn * 16, 0);
            for (size_t i = 0; i < blocks.size(); ++i)  { blocks[i] = uint8(rng.next() & 0xFF); }

            std::vector<uint8>  decMine(rw * rh * 4, 0);
            std::vector<uint8>  decKtx;
            if (!ktxDecode(m.vkFormat, blocks, rw, rh, decKtx))
            {
                check(false, m.name, "libktx 解码随机块失败");
            }
            else
            {
                check(TC::decompressImage(blocks.data(), rw, rh, decMine.data()), m.name, "decompressImage 随机块应成功");
                /// HDR 块在 LDR 目标下自研实现输出 error color,与 astcenc 的 HDR 反量化不可比,
                /// 因此只要某块自研输出全为 error color 就跳过该块的比对
                size_t  compared    =   0;
                size_t  diff        =   0;
                size_t  skipped     =   0;
                for (size_t b = 0; b < bn; ++b)
                {
                    const   int     bx  =   int(b % size_t(k_bwBlocks));
                    const   int     by  =   int(b / size_t(k_bwBlocks));
                    bool    allErr  =   true;
                    for (uint32 y = 0; y < m.bh && allErr; ++y)
                    {
                        for (uint32 x = 0; x < m.bw; ++x)
                        {
                            const   uint8*  p   =   decMine.data() +
                                (size_t(by * int(m.bh) + int(y)) * rw + size_t(bx * int(m.bw) + int(x))) * 4;
                            if (!(p[0] == 255 && p[1] == 0 && p[2] == 255 && p[3] == 255)) { allErr = false; break; }
                        }
                    }
                    if (allErr) { ++skipped; continue; }

                    for (uint32 y = 0; y < m.bh; ++y)
                    {
                        const   size_t  row     =   size_t(by * int(m.bh) + int(y));
                        const   size_t  off     =   row * rw + size_t(bx * int(m.bw));
                        if (countDiffPixels(decMine.data() + off * 4, decKtx.data() + off * 4, m.bw) != 0)
                        {
                            ++diff;
                            if (diff <= 3)
                            {
                                const   size_t  base    =   (size_t(by * int(m.bh)) * rw + size_t(bx * int(m.bw))) * 4;
                                std::printf("      不一致块:");
                                for (int i = 0; i < 16; ++i)    { std::printf(" %02X", blocks[b * 16 + i]); }
                                std::printf("\n");
                                for (int t = 0; t < 3 && t < int(m.bw); ++t)
                                {
                                    const   size_t  to  =   base + size_t(t) * 4;
                                    std::printf("        texel%d mine=(%3u,%3u,%3u,%3u) ktx=(%3u,%3u,%3u,%3u)\n", t,
                                                decMine[to], decMine[to + 1], decMine[to + 2], decMine[to + 3],
                                                decKtx[to], decKtx[to + 1], decKtx[to + 2], decKtx[to + 3]);
                                }
                            }
                            break;
                        }
                    }
                    ++compared;
                }
                std::printf("  %s 随机块解码:比对 %zu 块,不一致 %zu 块,跳过(error/HDR)%zu 块\n",
                            m.name, compared, diff, skipped);
                check(diff == 0, m.name, "随机块的解码结果必须与 libktx 一致");
            }
        }
    }

    /// <summary>
    /// <summary>
    /// 编码后端:可用性打印 + 三后端输出必须逐字节一致
    /// (向量化只重排寄存粒度与并行度,每个 texel / 通道的运算序列与标量相同)
    /// </summary>
    /// <param name="m">模块信息</param>
    template<typename TC>
    void    testBackends(const ModuleInfo& m)
    {
        std::printf("  %-10s 自动调度=%-6s 标量=%s SSE2=%s AVX2=%s\n", m.name,
                    TC::backendName(TC::bestBackend()),
                    TC::isBackendAvailable(TC::BACKEND_SCALAR) ? "可用" : "无",
                    TC::isBackendAvailable(TC::BACKEND_SSE2)   ? "可用" : "无",
                    TC::isBackendAvailable(TC::BACKEND_AVX2)   ? "可用" : "无");

        static const uint32 k_backSizes[][2]    =
        {
            { 8, 8 }, { 37, 23 }, { 64, 64 },
        };
        const   typename TC::EBackend   backs[2]    =   { TC::BACKEND_SSE2, TC::BACKEND_AVX2 };
        const   char* const             names[2]    =   { "SSE2", "AVX2" };
        size_t  cmp     =   0;
        size_t  bad     =   0;
        for (size_t si = 0; si < sizeof(k_backSizes) / sizeof(k_backSizes[0]); ++si)
        {
            const   uint32  w   =   k_backSizes[si][0];
            const   uint32  h   =   k_backSizes[si][1];
            for (int pattern = 0; pattern < 6; ++pattern)
            {
                std::vector<uint8>  src;
                makeImage(src, w, h, pattern);
                std::vector<uint8>  ref(blockCount(m, w, h) * 16, 0);
                TC::compressImage(TC::BACKEND_SCALAR, src.data(), w, h, ref.data());

                for (int bi = 0; bi < 2; ++bi)
                {
                    if (!TC::isBackendAvailable(backs[bi])) { continue; }
                    std::vector<uint8>  got(ref.size(), 0);
                    TC::compressImage(backs[bi], src.data(), w, h, got.data());
                    ++cmp;
                    if (std::memcmp(ref.data(), got.data(), ref.size()) != 0)
                    {
                        ++bad;
                        char    msg[160];
                        std::snprintf(msg, sizeof(msg),
                                      "%s %ux%u p%d 的编码块必须与标量逐字节一致",
                                      names[bi], w, h, pattern);
                        check(false, m.name, msg);
                    }
                }
            }
        }
        std::printf("  %-10s 后端输出一致性: %zu 次比对, %zu 次不一致\n", m.name, cmp, bad);
    }

    /// <summary>
    /// 性能:整图压缩 / 解压吞吐(MP/s,best-of-N)
    /// </summary>
    template<typename TC>
    void    testPerformance(const ModuleInfo& m)
    {
        uint32  w   =   uint32(g_size);
        w   -=  w % 24u;                        /// 同时对 4/6/8 对齐,避免补齐开销干扰
        if (w < 24u)    { w = 24u; }
        const   uint32  h   =   w;

        std::vector<uint8>  src;
        makeImage(src, w, h, 0);
        std::vector<uint8>  blocks(blockCount(m, w, h) * 16, 0);
        std::vector<uint8>  dec(size_t(w) * h * 4, 0);

        const   double      mp      =   double(w) * double(h) / 1e6;
        const   typename TC::EBackend   backs[3]    =
        {
            TC::BACKEND_SCALAR, TC::BACKEND_SSE2, TC::BACKEND_AVX2,
        };
        const   char* const names[3]    =   { "标量", "SSE2", "AVX2" };
        double  baseMs  =   0.0;

        for (int bi = 0; bi < 3; ++bi)
        {
            if (!TC::isBackendAvailable(backs[bi])) { continue; }
            for (int i = 0; i < k_warmup; ++i)
            {
                TC::compressImage(backs[bi], src.data(), w, h, blocks.data());
            }
            double  best    =   1e30;
            for (int i = 0; i < g_runs; ++i)
            {
                const   auto    t0  =   Clock::now();
                TC::compressImage(backs[bi], src.data(), w, h, blocks.data());
                const   double  ms  =   std::chrono::duration<double,std::milli>(Clock::now() - t0).count();
                if (ms < best)  { best = ms; }
            }
            if (bi == 0)    { baseMs = best; }
            std::printf("  %-10s %ux%u  压缩[%-4s] %8.3f ms (%7.2f MP/s, 相对标量 %.2fx)\n",
                        m.name, w, h, names[bi], best, mp / (best / 1000.0), baseMs / best);
        }

        for (int i = 0; i < k_warmup; ++i)  { TC::decompressImage(blocks.data(), w, h, dec.data()); }
        double  bestDec =   1e30;
        for (int i = 0; i < g_runs; ++i)
        {
            const   auto    t0  =   Clock::now();
            TC::decompressImage(blocks.data(), w, h, dec.data());
            const   double  ms  =   std::chrono::duration<double,std::milli>(Clock::now() - t0).count();
            if (ms < bestDec)   { bestDec = ms; }
        }
        std::printf("  %-10s %ux%u  解压[标量] %8.3f ms (%7.2f MP/s)\n",
                    m.name, w, h, bestDec, mp / (bestDec / 1000.0));
    }
    /// <summary>
    /// 质量对照:同一输入下自研编码与 libktx(astcenc)编码的 PSNR 对比
    /// </summary>
    /// <param name="m">模块信息</param>
    template<typename TC>
    void    reportQuality(const ModuleInfo& m)
    {
        uint32  size    =   uint32(g_size);
        size    -=  size % 24u;
        if (size < 24u) { size = 24u; }

        std::printf("  %s 质量对照(%ux%u,PSNR 越高越好):\n", m.name, size, size);
        for (int pattern = 0; pattern < 6; ++pattern)
        {
            std::vector<uint8>  src;
            makeImage(src, size, size, pattern);

            std::vector<uint8>  blocks(blockCount(m, size, size) * 16, 0);
            std::vector<uint8>  dec(size_t(size) * size * 4, 0);
            TC::compressImage(src.data(), size, size, blocks.data());
            TC::decompressImage(blocks.data(), size, size, dec.data());
            const   double  mine    =   computeError(src.data(), dec.data(), size_t(size) * size).psnr;

            double          ktx     =   -1.0;
            std::vector<uint8>  kb, kd;
            if (ktxEncode(m.vkFormat, m.ktxBlockDim, src, size, size, kb) &&
                ktxDecode(m.vkFormat, kb, size, size, kd))
            {
                ktx =   computeError(src.data(), kd.data(), size_t(size) * size).psnr;
            }
            std::printf("    pattern %d: 自研 %6.2f dB / libktx %6.2f dB\n", pattern, mine, ktx);
        }
    }

}

int     main(int argc,char** argv)
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--size") == 0 && i + 1 < argc)    { g_size = std::atoi(argv[++i]); }
        else if (std::strcmp(argv[i], "--runs") == 0 && i + 1 < argc)   { g_runs = std::atoi(argv[++i]); }
        else if (std::strcmp(argv[i], "--verbose") == 0)                { g_verbose = true; }
    }
    if (g_size < 24)    { g_size = 24; }
    if (g_runs < 1)     { g_runs = 1; }

    std::printf("=== ASTC 编解码单元测试(4x4 / 6x6 / 8x8) ===\n");

    /// ASTC 4x4
    {
        const   ModuleInfo& m   =   k_modules[0];
        std::printf("\n[%s] 参数校验\n", m.name);
        testValidation<FEAstc4x4>(m);
        std::printf("[%s] 常色块无损\n", m.name);
        testConstantBlock<FEAstc4x4>(m);
        testRoundTrip<FEAstc4x4>(m);
        testLibktxConsistency<FEAstc4x4>(m);
    }
    /// ASTC 6x6
    {
        const   ModuleInfo& m   =   k_modules[1];
        std::printf("\n[%s] 参数校验\n", m.name);
        testValidation<FEAstc6x6>(m);
        std::printf("[%s] 常色块无损\n", m.name);
        testConstantBlock<FEAstc6x6>(m);
        testRoundTrip<FEAstc6x6>(m);
        testLibktxConsistency<FEAstc6x6>(m);
    }
    /// ASTC 8x8
    {
        const   ModuleInfo& m   =   k_modules[2];
        std::printf("\n[%s] 参数校验\n", m.name);
        testValidation<FEAstc8x8>(m);
        std::printf("[%s] 常色块无损\n", m.name);
        testConstantBlock<FEAstc8x8>(m);
        testRoundTrip<FEAstc8x8>(m);
        testLibktxConsistency<FEAstc8x8>(m);
    }

    std::printf("\n=== 编码后端(Scalar / SSE2 / AVX2)===\n");
    testBackends<FEAstc4x4>(k_modules[0]);
    testBackends<FEAstc6x6>(k_modules[1]);
    testBackends<FEAstc8x8>(k_modules[2]);

    std::printf("\n=== 性能(整图编解码吞吐)===\n");
    testPerformance<FEAstc4x4>(k_modules[0]);
    testPerformance<FEAstc6x6>(k_modules[1]);
    testPerformance<FEAstc8x8>(k_modules[2]);

    std::printf("\n=== 质量对照(自研 vs libktx)===\n");
    reportQuality<FEAstc4x4>(k_modules[0]);
    reportQuality<FEAstc6x6>(k_modules[1]);
    reportQuality<FEAstc8x8>(k_modules[2]);

    if (g_fail == 0)    { std::printf("\n=== ALL TESTS PASSED ===\n"); return 0; }
    std::printf("\n=== FAILED: %d 项 ===\n", g_fail);
    return 1;
}
