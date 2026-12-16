#pragma     once

/// 引擎基础类型(uint8/uint32/int32)与平台宏
#include    "../../inc/FEDefine.h"
/// 目标格式枚举 FEFormat(ASTC 8x8 的 UNORM / sRGB 两个变体)
#include    "../../inc/FEFormat.hpp"

/// <summary>
/// SSE2 后端可用性:x86-64 默认开启;32 位 x86 需 -msse2;其它架构自动回退标量实现
/// </summary>
#if defined(__SSE2__) || (defined(_MSC_VER) && (defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)))
    #define     FEASTC8X8_SSE2_AVAILABLE    1
#endif

/// <summary>
/// AVX2 后端可用性:仅 x86 提供实现,且实现集中在独立编译单元 FEAstc8x8AVX2.cpp
/// (该文件单独以 /arch:AVX2 编译,其余源文件保持基础指令集);
/// 与 SSE2 不同,AVX2 不是所有 x86 CPU 都支持,调用前必须先经
/// isBackendAvailable(BACKEND_AVX2) 做运行期探测,否则可能触发非法指令
/// </summary>
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
    #define     FEASTC8X8_AVX2_AVAILABLE    1
#endif

namespace   FE
{
    /// <summary>
    /// ASTC 8x8 块压缩编解码器(自研实现,不依赖 libktx / astcenc / 任何第三方库)
    ///
    /// 对应格式:FMT_ASTC_8x8_UNORM / FMT_ASTC_8x8_SRGB(两者块字节完全相同,
    /// sRGB 只影响 GPU 采样时的反 gamma 处理,CPU 侧共用同一套编解码逻辑)。
    /// 每块 16 字节,承载 4x4 = 16 个 RGBA8 texel。
    ///
    /// 与 FEAstc6x6 / FEAstc8x8 完全独立:三个模块各自持有自己的量化表、
    /// 位流读写、分区解码与编码器实现,互不包含、互不调用。
    ///
    /// 解码端按 ASTC LDR 规范实现完整的 2D 块模式:
    ///   - void-extent 常色块(UNORM16 颜色)
    ///   - 1~4 分区、双平面权重(plane2)、全部 LDR CEM(0/1/4/5/6/8/9/10/12/13)
    ///   - 权重网格的截断精度双线性上采样
    /// 位排布与 astcenc/libktx 一致,因此对 libktx 编码的块逐像素一致;
    /// 非法块与 HDR 块按 error color(不透明洋红)输出或返回失败,不抛异常。
    /// 解码保持单套标量实现(解码本身已比编码快一个数量级)。
    ///
    /// 编码端为"单分区 + 端点优化"的快速实现,并提供三套后端:
    ///   - Scalar(通用 C++,任何平台可用):算法基准实现
    ///   - SSE2  (x86):最远点对 / 理想权重 / 权重量化 / 端点细化向量化
    ///   - AVX2  (x86,需运行期探测):同算法,向量宽度翻倍
    /// 三套后端输出逐字节一致(向量化只重排同一整数运算的寄存粒度,
    /// 浮点累加仍按 texel 升序逐项进行),只是吞吐不同。
    /// 编码算法:端点初值最远点对 → 最小二乘细化(2 轮) → 权重 4x4 网格
    /// QUANT_16(4bit 打包) → 端点量化级别按剩余位预算自动选择 → 整块同色
    /// 时写 void-extent 常色块(无损)。
    ///
    /// 所有接口显式校验入参(空指针 / 零尺寸),失败返回 false 而不是抛异常。
    /// </summary>
    class   FEAstc8x8
    {
    public:
        /// <summary>
        /// 编码后端(解码始终使用标量实现)
        /// </summary>
        enum    EBackend : int32
        {
            /// 按 CPU 能力自动选择最优实现(AVX2 → SSE2 → 标量)
            BACKEND_AUTO    =   0,
            /// 通用 C++ 实现,任何平台可用
            BACKEND_SCALAR  ,
            /// SSE2 实现,仅 x86
            BACKEND_SSE2    ,
            /// AVX2 实现,仅 x86 且需 CPU/OS 支持
            BACKEND_AVX2    ,
        };

        /// 块宽度(像素)
        static  constexpr   uint32  BLOCK_WIDTH     =   8;
        /// 块高度(像素)
        static  constexpr   uint32  BLOCK_HEIGHT    =   8;
        /// 单块字节数
        static  constexpr   uint32  BLOCK_BYTES     =   16;

        /// <summary>
        /// 该格式是否由本模块处理
        /// </summary>
        /// <param name="fmt">目标块压缩格式</param>
        /// <returns>true:ASTC 8x8 的 UNORM/SRGB;false:其它格式</returns>
        static  bool    isValidFormat(FEFormat fmt);
        /// <summary>
        /// 该格式单块字节数
        /// </summary>
        /// <param name="fmt">块压缩格式</param>
        /// <returns>16;非本模块格式返回 0</returns>
        static  uint32  blockByteOf(FEFormat fmt);
        /// <summary>
        /// 该后端在当前平台/CPU 上是否可用
        /// </summary>
        /// <param name="backend">后端(传 BACKEND_AUTO 恒为 true)</param>
        /// <returns>true:可调用对应实现;false:需回退到其它后端</returns>
        static  bool    isBackendAvailable(EBackend backend);
        /// <summary>
        /// 当前平台/CPU 上性能最优的可用编码后端(不会返回 BACKEND_AUTO)
        /// </summary>
        /// <returns>AVX2(CPU 支持时)→ SSE2 → 标量</returns>
        static  EBackend    bestBackend();
        /// <summary>
        /// 后端名称(用于日志/测试输出)
        /// </summary>
        /// <param name="backend">后端</param>
        /// <returns>静态字符串</returns>
        static  const char* backendName(EBackend backend);

        /// <summary>
        /// 单块压缩:4x4 RGBA8 → 16 字节 ASTC 块(自动调度最优后端)
        /// </summary>
        /// <param name="rgba">源块 4x4 RGBA8(64 字节,raster 行序)</param>
        /// <param name="outBlock">目标块缓冲(16 字节)</param>
        /// <returns>true:成功;false:入参非法(rgba/outBlock 为空)</returns>
        static  bool    compressBlock(const uint8* rgba,uint8* outBlock);
        /// <summary>
        /// 整图压缩:宽高不必是 4 的倍数(内部按边缘复制补齐到块对齐,自动调度最优后端)
        /// </summary>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素,&gt;0)</param>
        /// <param name="height">源图高度(像素,&gt;0)</param>
        /// <param name="outBlocks">目标块缓冲,大小为 ceil(w/4)*ceil(h/4)*16</param>
        /// <returns>true:成功;false:入参非法(空指针或零尺寸)</returns>
        static  bool    compressImage(const uint8* rgba,uint32 width,uint32 height,uint8* outBlocks);

        /// <summary>
        /// 单块压缩(指定后端;不可用或传 AUTO 时自动回退到最优可用实现)
        /// </summary>
        /// <param name="backend">编码后端</param>
        /// <param name="rgba">源块 4x4 RGBA8(64 字节,raster 行序)</param>
        /// <param name="outBlock">目标块缓冲(16 字节)</param>
        /// <returns>true:成功;false:入参非法</returns>
        static  bool    compressBlock(EBackend backend,const uint8* rgba,uint8* outBlock);
        /// <summary>
        /// 整图压缩(指定后端;不可用或传 AUTO 时自动回退到最优可用实现)
        /// </summary>
        /// <param name="backend">编码后端</param>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素,&gt;0)</param>
        /// <param name="height">源图高度(像素,&gt;0)</param>
        /// <param name="outBlocks">目标块缓冲,大小为 ceil(w/4)*ceil(h/4)*16</param>
        /// <returns>true:成功;false:入参非法(空指针或零尺寸)</returns>
        static  bool    compressImage(EBackend backend,const uint8* rgba,uint32 width,uint32 height,uint8* outBlocks);

        /// <summary>
        /// 通用 C++ 版单块压缩(绕过自动调度)
        /// </summary>
        /// <param name="rgba">源块 4x4 RGBA8(64 字节)</param>
        /// <param name="outBlock">目标块缓冲(16 字节)</param>
        /// <returns>true:成功;false:入参非法</returns>
        static  bool    compressBlockScalar(const uint8* rgba,uint8* outBlock);
        /// <summary>
        /// 通用 C++ 版整图压缩(绕过自动调度)
        /// </summary>
        /// <param name="rgba">源图 RGBA8 紧凑像素</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="height">源图高度(像素)</param>
        /// <param name="outBlocks">目标块缓冲</param>
        /// <returns>true:成功;false:入参非法</returns>
        static  bool    compressImageScalar(const uint8* rgba,uint32 width,uint32 height,uint8* outBlocks);

#if defined(FEASTC8X8_SSE2_AVAILABLE)
        /// <summary>
        /// SSE2 版单块压缩(签名与 compressBlockScalar 完全一致)
        /// </summary>
        /// <param name="rgba">源块 4x4 RGBA8(64 字节)</param>
        /// <param name="outBlock">目标块缓冲(16 字节)</param>
        /// <returns>true:成功;false:入参非法</returns>
        static  bool    compressBlockSSE2(const uint8* rgba,uint8* outBlock);
        /// <summary>
        /// SSE2 版整图压缩(签名与 compressImageScalar 完全一致)
        /// </summary>
        /// <param name="rgba">源图 RGBA8 紧凑像素</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="height">源图高度(像素)</param>
        /// <param name="outBlocks">目标块缓冲</param>
        /// <returns>true:成功;false:入参非法</returns>
        static  bool    compressImageSSE2(const uint8* rgba,uint32 width,uint32 height,uint8* outBlocks);
#endif

#if defined(FEASTC8X8_AVX2_AVAILABLE)
        /// <summary>
        /// AVX2 版单块压缩(签名与 compressBlockScalar 完全一致)
        /// 调用前应确保 isBackendAvailable(BACKEND_AVX2) 为 true
        /// </summary>
        /// <param name="rgba">源块 4x4 RGBA8(64 字节)</param>
        /// <param name="outBlock">目标块缓冲(16 字节)</param>
        /// <returns>true:成功;false:入参非法</returns>
        static  bool    compressBlockAVX2(const uint8* rgba,uint8* outBlock);
        /// <summary>
        /// AVX2 版整图压缩(签名与 compressImageScalar 完全一致)
        /// 调用前应确保 isBackendAvailable(BACKEND_AVX2) 为 true
        /// </summary>
        /// <param name="rgba">源图 RGBA8 紧凑像素</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="height">源图高度(像素)</param>
        /// <param name="outBlocks">目标块缓冲</param>
        /// <returns>true:成功;false:入参非法</returns>
        static  bool    compressImageAVX2(const uint8* rgba,uint32 width,uint32 height,uint8* outBlocks);
#endif

        /// <summary>
        /// 单块解压:16 字节 ASTC 块 → 4x4 RGBA8
        /// </summary>
        /// <param name="block">源块(16 字节)</param>
        /// <param name="outRGBA">目标 4x4 RGBA8(64 字节,raster 行序)</param>
        /// <returns>true:成功(非法块按 error color 输出);false:入参非法(空指针)</returns>
        static  bool    decompressBlock(const uint8* block,uint8* outRGBA);
        /// <summary>
        /// 整图解压:只写出 width*height 有效区域(块内越界 texel 丢弃)
        /// </summary>
        /// <param name="blocks">源块数据,大小为 ceil(w/4)*ceil(h/4)*16</param>
        /// <param name="width">目标宽度(像素,&gt;0)</param>
        /// <param name="height">目标高度(像素,&gt;0)</param>
        /// <param name="outRGBA">目标 RGBA8 紧凑像素(行距 width*4)</param>
        /// <returns>true:成功;false:入参非法(空指针或零尺寸)</returns>
        static  bool    decompressImage(const uint8* blocks,uint32 width,uint32 height,uint8* outRGBA);
    };
}
