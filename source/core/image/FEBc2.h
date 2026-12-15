#pragma     once

/// 引擎基础类型(uint8/uint32/int32)与平台宏
#include    "../../inc/FEDefine.h"
/// 目标格式枚举 FEFormat
#include    "../../inc/FEFormat.hpp"

/// <summary>
/// SSE2 后端可用性:x86-64 默认开启;32 位 x86 需 -msse2;其它架构自动回退标量实现
/// </summary>
#if defined(__SSE2__) || (defined(_MSC_VER) && (defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)))
    #define     FEBC2_SSE2_AVAILABLE    1
#endif

/// <summary>
/// AVX2 后端可用性:仅 x86 提供实现,且实现集中在独立编译单元 FEBc2AVX2.cpp
/// (该文件单独以 /arch:AVX2 编译,其余源文件保持基础指令集);
/// 与 SSE2 不同,AVX2 不是所有 x86 CPU 都支持,调用前必须先经
/// isBackendAvailable(BACKEND_AVX2) 做运行期探测,否则可能触发非法指令
/// </summary>
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
    #define     FEBC2_AVX2_AVAILABLE    1
#endif

namespace   FE
{
    /// <summary>
    /// BC2(DXT3)块压缩编码器(自研实现,不依赖 libktx / stb_dxt / 任何第三方库)
    ///
    /// 对应格式:FMT_BC2_UNORM / FMT_BC2_SRGB(块字节完全相同,sRGB 只影响 GPU
    /// 采样时的反 gamma,CPU 侧共用同一套编码逻辑)。每块 16 字节:
    /// [8B 显式 4bit alpha,16 像素 nibble 打包][8B 颜色块(同 BC1 布局)]。
    ///
    /// 本模块与 FEBc1 / FEBc3 / FEBc4 / FEBc5 完全独立:各自的量化表、端点搜索、
    /// 索引匹配与三套后端实现都在各自文件内,互不包含、互不调用。
    /// BC2 的颜色块采用"主元分析取端点 → 一维投影选索引 → 最小二乘细化"算法,
    /// 与 BC1 的包围盒端点算法不同,因此不能复用 FEBc1 的代码。
    ///
    /// 三套后端(输出逐字节一致,接口签名完全一致):
    ///   - Scalar(通用 C++,任何平台可用):算法基准实现,单块串行
    ///   - SSE2  (x86):按 4 块一组做 lane 并行,每块的水平归约仍按 lane 标量完成
    ///   - AVX2  (x86,需运行期探测):按 8 块一组做同样的 lane 并行,向量宽度翻倍
    ///
    /// quality 参数仅本格式生效:&gt;=160 时端点细化两轮(NORMAL 一轮)。
    /// 所有接口显式校验入参:空指针或零尺寸时直接返回,不写目标缓冲,也不抛异常。
    /// </summary>
    class   FEBc2
    {
    public:
        /// <summary>
        /// 编码后端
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

        /// 单块字节数
        static  constexpr   uint32  BLOCK_BYTES     =   16;

        /// <summary>
        /// 该格式是否由本模块处理
        /// </summary>
        /// <param name="fmt">目标块压缩格式</param>
        /// <returns>true:BC2 的 UNORM/sRGB 两个变体;false:其它格式</returns>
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
        /// 当前平台/CPU 上性能最优的可用后端(不会返回 BACKEND_AUTO)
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
        /// 整图编码(统一入口,指定后端)
        /// 宽高不必是 4 的倍数:内部按边缘复制补齐到块对齐后编码
        /// </summary>
        /// <param name="backend">后端;不可用或传 BACKEND_AUTO 时自动回退到最优可用实现</param>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素,&gt;0)</param>
        /// <param name="height">源图高度(像素,&gt;0)</param>
        /// <param name="out">目标块缓冲,大小为 ceil(w/4)*ceil(h/4)*16</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        static  void    encodeImage(EBackend backend,const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality = 128);
        /// <summary>
        /// 单块编码(统一入口,指定后端)
        /// </summary>
        /// <param name="backend">后端;不可用或传 BACKEND_AUTO 时自动回退到最优可用实现</param>
        /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
        /// <param name="out">目标块缓冲(16 字节)</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        static  void    encodeBlock(EBackend backend,const uint8* block,uint8* out,int quality = 128);
        /// <summary>
        /// 整图编码(自动调度到最优可用后端)
        /// </summary>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素,&gt;0)</param>
        /// <param name="height">源图高度(像素,&gt;0)</param>
        /// <param name="out">目标块缓冲</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        static  void    encodeImage(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality = 128);
        /// <summary>
        /// 单块编码(自动调度到最优可用后端)
        /// </summary>
        /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
        /// <param name="out">目标块缓冲</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        static  void    encodeBlock(const uint8* block,uint8* out,int quality = 128);

        /// <summary>
        /// 通用 C++ 版整图编码(绕过自动调度)
        /// </summary>
        /// <param name="rgba">源图 RGBA8 紧凑像素</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="height">源图高度(像素)</param>
        /// <param name="out">目标块缓冲</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        static  void    encodeImageScalar(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality = 128);
        /// <summary>
        /// 通用 C++ 版单块编码
        /// </summary>
        /// <param name="block">4x4 RGBA8 块(64 字节)</param>
        /// <param name="out">目标块缓冲</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        static  void    encodeBlockScalar(const uint8* block,uint8* out,int quality = 128);

#if defined(FEBC2_SSE2_AVAILABLE)
        /// <summary>
        /// SSE2 版整图编码(签名与 encodeImageScalar 完全一致)
        /// </summary>
        /// <param name="rgba">源图 RGBA8 紧凑像素</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="height">源图高度(像素)</param>
        /// <param name="out">目标块缓冲</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        static  void    encodeImageSSE2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality = 128);
        /// <summary>
        /// SSE2 版单块编码(签名与 encodeBlockScalar 完全一致)
        /// </summary>
        /// <param name="block">4x4 RGBA8 块(64 字节)</param>
        /// <param name="out">目标块缓冲</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        static  void    encodeBlockSSE2(const uint8* block,uint8* out,int quality = 128);
#endif

#if defined(FEBC2_AVX2_AVAILABLE)
        /// <summary>
        /// AVX2 版整图编码(签名与 encodeImageScalar 完全一致)
        /// 调用前应确保 isBackendAvailable(BACKEND_AVX2) 为 true
        /// </summary>
        /// <param name="rgba">源图 RGBA8 紧凑像素</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="height">源图高度(像素)</param>
        /// <param name="out">目标块缓冲</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        static  void    encodeImageAVX2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality = 128);
        /// <summary>
        /// AVX2 版单块编码(签名与 encodeBlockScalar 完全一致)
        /// 调用前应确保 isBackendAvailable(BACKEND_AVX2) 为 true
        /// </summary>
        /// <param name="block">4x4 RGBA8 块(64 字节)</param>
        /// <param name="out">目标块缓冲</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        static  void    encodeBlockAVX2(const uint8* block,uint8* out,int quality = 128);
#endif
    };
}
