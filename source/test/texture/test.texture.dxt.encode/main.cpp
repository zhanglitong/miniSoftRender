/// test.texture.dxt.encode
/// 自研 BC1~BC5 块编码器单元测试,纯 CPU,不需要显卡:
///   1. 后端可用性:每个格式模块(标量 / SSE2 / AVX2)的可用状态与自动调度结果
///   2. 三后端互比:同一输入下 Scalar / SSE2 / AVX2 输出必须逐字节一致
///      (标量是算法基准实现,SSE2/AVX2 必须与它完全同值)
///   3. 外部参考实现:BC2 / BC4 / BC5 与 stb_dxt 逐字节一致
///      (BC1 / BC3 的端点算法与 stb_dxt 不同,故以标量后端为基准)
///   4. 边界尺寸:1x1、3x3、5x7、13x9 等非 4 倍数尺寸(编码器内部需边缘补齐)
///   5. 性能:整图编码吞吐(MP/s)与相对标量的加速比
///   6. 无第三方依赖:本目标不链接 core、不链接 libktx,也不包含 ktx.h;
///      stb_dxt 仅在本测试内作为独立参考实现编译
/// 用法:
///   test.texture.dxt.encode.exe [--size 512] [--runs 5]

#include    <cstdio>
#include    <cstdlib>
#include    <cstring>
#include    <cstdint>
#include    <chrono>
#include    <vector>
#include    <algorithm>
#include    <utility>

#include    "../../../inc/FEFormat.hpp"
#include    "../../../core/image/FEBc1.h"
#include    "../../../core/image/FEBc2.h"
#include    "../../../core/image/FEBc3.h"
#include    "../../../core/image/FEBc4.h"
#include    "../../../core/image/FEBc5.h"

/// 参考实现(仅测试使用)
#define     STB_DXT_IMPLEMENTATION
#include    "../../../external/stb/stb_dxt.h"

using   namespace   FE;

namespace
{
    int     g_size  =   512;
    int     g_runs  =   5;
    int     g_fail  =   0;
    const   int k_warmup    =   2;

    using   Clock   =   std::chrono::high_resolution_clock;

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
    /// 生成测试图像(4 种分布,覆盖平坦/渐变/硬边/alpha 渐变)
    /// </summary>
    /// <param name="px">输出 RGBA8 像素</param>
    /// <param name="w">宽度</param>
    /// <param name="h">高度</param>
    /// <param name="pattern">图案编号 0~3</param>
    void    makeImage(std::vector<uint8>& px,uint32 w,uint32 h,int pattern)
    {
        px.resize(size_t(w) * h * 4);
        Rng     rng;
        for (uint32 y = 0; y < h; ++y)
        {
            for (uint32 x = 0; x < w; ++x)
            {
                uint8*  p   =   px.data() + (size_t(y) * w + x) * 4;
                switch (pattern)
                {
                case 0:
                    {
                        /// 渐变 + 高频噪声
                        const   uint32  n   =   rng.next();
                        p[0]    =   uint8(0);
                        p[1]    =   uint8(0);
                        p[2]    =   uint8(0);
                        p[3]    =   255;
                        if (w > 1 && h > 1)
                        {
                            p[0]    =   uint8((x * 255) / (w - 1) + (n & 15));
                            p[1]    =   uint8((y * 255) / (h - 1) + ((n >> 8) & 15));
                            p[2]    =   uint8(((x + y) * 127) / (w + h - 2) + ((n >> 16) & 15));
                        }
                    }
                    break;
                case 1:
                    /// 完全平坦(触发单色块分支)
                    p[0]    =   137;
                    p[1]    =   29;
                    p[2]    =   211;
                    p[3]    =   200;
                    break;
                case 2:
                    /// 两色硬边 + 少量噪声(触发端点细化与索引重排)
                    {
                        const   uint32  n   =   rng.next();
                        const   bool    hi  =   ((x / 2) + (y / 2)) & 1;
                        p[0]    =   uint8((hi ? 250 : 5) + (n & 3));
                        p[1]    =   uint8((hi ? 10 : 240) + ((n >> 8) & 3));
                        p[2]    =   uint8((hi ? 120 : 30) + ((n >> 16) & 3));
                        p[3]    =   uint8(hi ? 255 : 64);
                    }
                    break;
                default:
                    /// alpha 渐变(覆盖 BC2 显式 nibble 与 BC3 alpha 端点)
                    p[0]    =   uint8(x * 7 + 3);
                    p[1]    =   uint8(y * 11 + 5);
                    p[2]    =   uint8((x ^ y) & 0xFF);
                    p[3]    =   uint8(((x + y) * 255) / ((w + h > 2) ? (w + h - 2) : 1));
                    break;
                }
            }
        }
    }

    /// <summary>
    /// 按边缘复制把图像补齐到块对齐(与编码器内部规则一致)
    /// </summary>
    /// <param name="src">源 RGBA8 图像</param>
    /// <param name="w">源宽</param>
    /// <param name="h">源高</param>
    /// <param name="pw">补齐后宽度(4 的倍数)</param>
    /// <param name="ph">补齐后高度(4 的倍数)</param>
    /// <param name="dst">输出补齐图像</param>
    void    padImage(const std::vector<uint8>& src,uint32 w,uint32 h,uint32 pw,uint32 ph,std::vector<uint8>& dst)
    {
        dst.assign(size_t(pw) * ph * 4,0);
        for (uint32 y = 0; y < ph; ++y)
        {
            const   uint32  sy      =   (y < h) ? y : (h - 1);
            const   uint8*  srow    =   src.data() + size_t(sy) * w * 4;
            uint8*          drow    =   dst.data() + size_t(y) * pw * 4;
            std::memcpy(drow,srow,size_t(w) * 4);
            for (uint32 x = w; x < pw; ++x)
                std::memcpy(drow + size_t(x) * 4,drow + size_t(w - 1) * 4,4);
        }
    }

    /// <summary>
    /// 从块对齐图像取出 4x4 块(64 字节)
    /// </summary>
    /// <param name="img">块对齐 RGBA8 图像</param>
    /// <param name="pw">图像宽度(4 的倍数)</param>
    /// <param name="bx">块列索引</param>
    /// <param name="by">块行索引</param>
    /// <param name="block">输出块</param>
    void    gatherBlock(const std::vector<uint8>& img,uint32 pw,uint32 bx,uint32 by,uint8* block)
    {
        for (int y = 0; y < 4; ++y)
            std::memcpy(block + y * 16,
                        img.data() + size_t(by * 4 + y) * pw * 4 + size_t(bx) * 16,16);
    }

    /// <summary>
    /// 参考实现:BC2 显式 4bit alpha 打包
    /// </summary>
    /// <param name="block">4x4 RGBA8 块</param>
    /// <param name="out">输出块首地址</param>
    void    packBC2AlphaRef(const uint8* block,uint8* out)
    {
        for (int i = 0; i < 16; ++i)
        {
            const   uint8   v   =   uint8((block[i * 4 + 3] + 8) / 17) & 0xF;
            const   int     bi  =   i >> 1;
            if ((i & 1) == 0)   out[bi] =   v;
            else                out[bi] =   uint8(out[bi] | (v << 4));
        }
    }

    /// <summary>
    /// 外部参考实现(仅测试使用):BC2 / BC4 / BC5 走 stb_dxt
    /// </summary>
    /// <param name="fmt">目标格式(仅 BC2 / BC4 / BC5)</param>
    /// <param name="px">源 RGBA8 图像</param>
    /// <param name="w">宽度</param>
    /// <param name="h">高度</param>
    /// <param name="quality">质量参数</param>
    /// <param name="out">输出块数据</param>
    void    encodeStbReference(FEFormat fmt,const std::vector<uint8>& px,uint32 w,uint32 h,
                               int quality,std::vector<uint8>& out)
    {
        const   uint32  bw      =   (w + 3) / 4;
        const   uint32  bh      =   (h + 3) / 4;
        const   uint32  pw      =   bw * 4;
        const   uint32  ph      =   bh * 4;
        const   uint32  blkByte =   (fmt == FMT_BC2_UNORM) ? 16u : ((fmt == FMT_BC4_UNORM) ? 8u : 16u);
        const   int     mode    =   (quality >= 160) ? STB_DXT_HIGHQUAL : STB_DXT_NORMAL;

        std::vector<uint8>  padded;
        padImage(px,w,h,pw,ph,padded);
        out.assign(size_t(bw) * bh * blkByte,0);

        uint8   block[64];
        for (uint32 by = 0; by < bh; ++by)
        {
            for (uint32 bx = 0; bx < bw; ++bx)
            {
                gatherBlock(padded,pw,bx,by,block);
                uint8*  dst =   out.data() + (size_t(by) * bw + bx) * blkByte;
                switch (fmt)
                {
                case    FMT_BC2_UNORM:
                    stb_compress_dxt_block(dst + 8,block,0,mode);
                    packBC2AlphaRef(block,dst);
                    break;
                case    FMT_BC4_UNORM:
                    {
                        uint8   r[16];
                        for (int i = 0; i < 16; ++i)
                            r[i]    =   block[i * 4 + 0];
                        stb_compress_bc4_block(dst,r);
                    }
                    break;
                case    FMT_BC5_UNORM:
                    {
                        uint8   rg[32];
                        for (int i = 0; i < 16; ++i)
                        {
                            rg[i * 2 + 0]   =   block[i * 4 + 0];
                            rg[i * 2 + 1]   =   block[i * 4 + 1];
                        }
                        stb_compress_bc5_block(dst,rg);
                    }
                    break;
                default:
                    break;
                }
            }
        }
    }

    /// <summary>
    /// 用指定后端编码整图
    /// </summary>
    /// <param name="backend">后端</param>
    /// <param name="px">源 RGBA8 图像</param>
    /// <param name="w">宽度</param>
    /// <param name="h">高度</param>
    /// <param name="quality">质量参数</param>
    /// <param name="out">输出块数据</param>
    template<typename TC>
    void    encodeWith(typename TC::EBackend backend,const std::vector<uint8>& px,
                       uint32 w,uint32 h,int quality,std::vector<uint8>& out)
    {
        const   uint32  bw      =   (w + 3) / 4;
        const   uint32  bh      =   (h + 3) / 4;
        out.assign(size_t(bw) * bh * TC::BLOCK_BYTES,0xCD);
        TC::encodeImage(backend,px.data(),w,h,out.data(),quality);
    }

    /// <summary>
    /// 统计两块数据的差异字节数
    /// </summary>
    /// <param name="lhs">块数据 A</param>
    /// <param name="rhs">块数据 B</param>
    /// <returns>不同字节数(长度不一致时按较长者计)</returns>
    size_t  countDiffBytes(const std::vector<uint8>& lhs,const std::vector<uint8>& rhs)
    {
        if (lhs.size() != rhs.size())
            return  (std::max)(lhs.size(),rhs.size());
        size_t  diff    =   0;
        for (size_t i = 0; i < lhs.size(); ++i)
        {
            if (lhs[i] != rhs[i])
                ++diff;
        }
        return  diff;
    }

    /// <summary>
    /// 断言两块数据逐字节一致
    /// </summary>
    /// <param name="lhs">块数据 A</param>
    /// <param name="rhs">块数据 B</param>
    /// <param name="label">用例描述</param>
    void    expectEqual(const std::vector<uint8>& lhs,const std::vector<uint8>& rhs,const char* label)
    {
        const   size_t  diff    =   countDiffBytes(lhs,rhs);
        if (diff != 0)
        {
            printf("  [FAIL] %s: %zu / %zu 字节不一致\n",label,diff,lhs.size());
            ++g_fail;
        }
    }

    /// <summary>
    /// 单个格式模块的后端可用性打印
    /// </summary>
    /// <param name="name">格式名</param>
    template<typename TC>
    void    printBackendInfo(const char* name)
    {
        const std::vector<std::pair<typename TC::EBackend,const char*>> backs    =
        {
            { TC::BACKEND_SCALAR, "Scalar" },
            { TC::BACKEND_SSE2,   "SSE2"   },
            { TC::BACKEND_AVX2,   "AVX2"   },
        };
        printf("  [%s] 后端可用性:",name);
        for (const auto& b : backs)
            printf(" %s=%s",b.second,TC::isBackendAvailable(b.first) ? "可用" : "不可用");
        printf("  自动调度=%s\n",TC::backendName(TC::bestBackend()));
    }

    /// <summary>
    /// 功能正确性 + 三后端一致性(标量为基准)
    /// </summary>
    /// <param name="name">格式名</param>
    /// <param name="fmt">代表性格式枚举(UNORM)</param>
    template<typename TC>
    void    runCorrectness(const char* name,FEFormat fmt)
    {
        struct  SizeCase { uint32 w; uint32 h; };
        const   SizeCase    sizes[] =
        {
            {  1,  1 }, {  3,  3 }, {  4,  4 }, {  5,  7 },
            { 13,  9 }, {  8,  8 }, { 64, 64 }, { 63, 65 },
        };
        const   int qualities[] =   { 128, 160 };
        /// 只有 BC2 / BC4 / BC5 与 stb_dxt 逐字节等价
        const   bool    hasStbRef   =   (fmt == FMT_BC2_UNORM || fmt == FMT_BC4_UNORM || fmt == FMT_BC5_UNORM);

        size_t  cases   =   0;
        for (const auto& sc : sizes)
        {
            for (int pattern = 0; pattern < 4; ++pattern)
            {
                std::vector<uint8>  px;
                makeImage(px,sc.w,sc.h,pattern);

                char    label[192];
                for (int q : qualities)
                {
                    std::vector<uint8>  ref;
                    encodeWith<TC>(TC::BACKEND_SCALAR,px,sc.w,sc.h,q,ref);

                    /// 外部参考:stb_dxt(仅 BC2/BC4/BC5)
                    if (hasStbRef)
                    {
                        std::vector<uint8>  stbRef;
                        encodeStbReference(fmt,px,sc.w,sc.h,q,stbRef);
                        snprintf(label,sizeof(label),"%s %ux%u p%d q%d 标量 vs stb_dxt",
                                 name,sc.w,sc.h,pattern,q);
                        expectEqual(ref,stbRef,label);
                    }

                    /// SSE2 / AVX2(可用时)必须与标量逐字节一致
                    const std::vector<std::pair<typename TC::EBackend,const char*>> backs  =
                    {
                        { TC::BACKEND_SSE2, "SSE2" },
                        { TC::BACKEND_AVX2, "AVX2" },
                    };
                    for (const auto& bc : backs)
                    {
                        if (!TC::isBackendAvailable(bc.first))
                            continue;
                        std::vector<uint8>  got;
                        encodeWith<TC>(bc.first,px,sc.w,sc.h,q,got);
                        snprintf(label,sizeof(label),"%s %ux%u p%d q%d %s vs 标量",
                                 name,sc.w,sc.h,pattern,q,bc.second);
                        expectEqual(got,ref,label);
                        ++cases;
                    }
                }
            }
        }
        printf("  %-9s %zu 次三后端比对(8 尺寸 x 4 图案 x 2 quality)\n",name,cases);
    }

    /// <summary>
    /// 做 k_warmup 次预热后取 g_runs 次中最快耗时(ms)
    /// </summary>
    /// <param name="fn">被测函数</param>
    /// <returns>最快耗时(ms)</returns>
    template<class TFunc>
    double  benchMs(TFunc&& fn)
    {
        for (int i = 0; i < k_warmup; ++i)
            fn();
        double  best    =   1.0e30;
        for (int i = 0; i < g_runs; ++i)
        {
            const   auto    begin   =   Clock::now();
            fn();
            const   double  ms      =   std::chrono::duration<double,std::milli>(Clock::now() - begin).count();
            best    =   (std::min)(best,ms);
        }
        return  best;
    }

    /// <summary>
    /// 单个格式的性能:各可用后端整图编码吞吐与相对标量加速比
    /// </summary>
    /// <param name="name">格式名</param>
    /// <param name="px">源 RGBA8 图像(块对齐)</param>
    template<typename TC>
    void    runPerformanceOne(const char* name,const std::vector<uint8>& px)
    {
        const std::vector<std::pair<typename TC::EBackend,const char*>> backs    =
        {
            { TC::BACKEND_SCALAR, "Scalar" },
            { TC::BACKEND_SSE2,   "SSE2"   },
            { TC::BACKEND_AVX2,   "AVX2"   },
        };
        std::vector<uint8>  out;
        double              msScalar    =   0.0;
        const   double      mp          =   double(g_size) * double(g_size) / 1.0e6;
        for (const auto& bc : backs)
        {
            if (!TC::isBackendAvailable(bc.first))
                continue;
            const   double  ms  =   benchMs([&]
            {
                encodeWith<TC>(bc.first,px,uint32(g_size),uint32(g_size),128,out);
            });
            if (bc.first == TC::BACKEND_SCALAR)
                msScalar    =   ms;
            printf("  %-9s %-7s %10.3f %12.1f %9.2fx\n",
                   name,bc.second,ms,mp / (ms * 1.0e-3),
                   (msScalar > 0.0) ? (msScalar / ms) : 1.0);
        }
    }
}

int     main(int argc,char** argv)
{
    for (int i = 1; i < argc; ++i)
    {
        if  (strcmp(argv[i],"--size") == 0 && i + 1 < argc)
            g_size  =   atoi(argv[++i]);
        else if (strcmp(argv[i],"--runs") == 0 && i + 1 < argc)
            g_runs  =   atoi(argv[++i]);
    }
    if (g_size < 16 || g_runs < 1)
    {
        printf("invalid arguments\n");
        return  1;
    }

    printf("=== 自研 BC 块编码器单元测试(BC1 / BC2 / BC3 / BC4 / BC5) ===\n");
    printf("被测接口: FEBc1~FEBc5::encodeImage(backend,rgba,w,h,out,quality)\n\n");

    /// 格式支持性自查
    printf("--- 格式支持性 ---\n");
    printf("  BC1       blockByte=%u %s\n",FEBc1::blockByteOf(FMT_BC1_RGB_UNORM),
           FEBc1::isValidFormat(FMT_BC1_RGBA_SRGB) ? "支持" : "不支持");
    printf("  BC2       blockByte=%u %s\n",FEBc2::blockByteOf(FMT_BC2_UNORM),
           FEBc2::isValidFormat(FMT_BC2_SRGB) ? "支持" : "不支持");
    printf("  BC3       blockByte=%u %s\n",FEBc3::blockByteOf(FMT_BC3_UNORM),
           FEBc3::isValidFormat(FMT_BC3_SRGB) ? "支持" : "不支持");
    printf("  BC4       blockByte=%u %s\n",FEBc4::blockByteOf(FMT_BC4_UNORM),
           FEBc4::isValidFormat(FMT_BC4_UNORM) ? "支持" : "不支持");
    printf("  BC5       blockByte=%u %s\n",FEBc5::blockByteOf(FMT_BC5_UNORM),
           FEBc5::isValidFormat(FMT_BC5_UNORM) ? "支持" : "不支持");
    printf("  拒绝其它格式: BC4_SNORM=%s BC5_SNORM=%s BC7=%s\n\n",
           FEBc4::isValidFormat(FMT_BC4_SNORM) ? "接受(异常)" : "拒绝",
           FEBc5::isValidFormat(FMT_BC5_SNORM) ? "接受(异常)" : "拒绝",
           FEBc1::isValidFormat(FMT_BC7_UNORM) ? "接受(异常)" : "拒绝");

    printf("--- 后端可用性 ---\n");
    printBackendInfo<FEBc1>("BC1");
    printBackendInfo<FEBc2>("BC2");
    printBackendInfo<FEBc3>("BC3");
    printBackendInfo<FEBc4>("BC4");
    printBackendInfo<FEBc5>("BC5");
    printf("\n");

    printf("--- 正确性与三后端一致性 ---\n");
    runCorrectness<FEBc1>("BC1",FMT_BC1_RGBA_UNORM);
    runCorrectness<FEBc2>("BC2",FMT_BC2_UNORM);
    runCorrectness<FEBc3>("BC3",FMT_BC3_UNORM);
    runCorrectness<FEBc4>("BC4",FMT_BC4_UNORM);
    runCorrectness<FEBc5>("BC5",FMT_BC5_UNORM);
    printf("\n");

    printf("--- 性能(整图编码,%dx%d,best of %d)---\n",g_size,g_size,g_runs);
    printf("  %-9s %-7s %10s %12s %10s\n","格式","后端","耗时(ms)","吞吐(MP/s)","相对标量");
    std::vector<uint8>  px;
    makeImage(px,uint32(g_size),uint32(g_size),0);
    runPerformanceOne<FEBc1>("BC1",px);
    runPerformanceOne<FEBc2>("BC2",px);
    runPerformanceOne<FEBc3>("BC3",px);
    runPerformanceOne<FEBc4>("BC4",px);
    runPerformanceOne<FEBc5>("BC5",px);
    printf("\n");

    printf("--- 依赖检查 ---\n");
    printf("  本目标未链接 core / libktx,也未包含 ktx.h;编译与运行成功即证明\n");
    printf("  BC 编码路径不依赖 ktx(块编码逻辑全部在 FEBc1~FEBc5 内实现)。\n\n");

    if (g_fail != 0)
    {
        printf("=== 测试失败: %d 处不一致 ===\n",g_fail);
        return  1;
    }
    printf("=== ALL TESTS PASSED ===\n");
    return  0;
}
