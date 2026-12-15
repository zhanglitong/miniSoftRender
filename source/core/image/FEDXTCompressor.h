#pragma     once

/// 原库依赖 Windows 基础宏与平台宏,这里映射到引擎定义
#include    "../../inc/FEDefine.h"

/// <summary>
/// SSE2 路径仅在 x86 且编译器启用 SSE2 时可用:
/// x86-64 默认开启;32 位 x86 需 -msse2;ARM 等架构自动回退标量实现
/// </summary>
#if defined(__SSE2__) || (defined(_MSC_VER) && (defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)))
    #define     DXTC_SSE2_AVAILABLE    1
    #include    <emmintrin.h>
#endif

/// <summary>
/// AVX2 路径仅在 x86 架构下提供实现,且实现集中放在独立编译单元
/// FEDXTCompressorAVX2.cpp(该文件单独用 -mavx2 / /arch:AVX2 编译,
/// 其余源文件保持基础指令集,避免整个 core 依赖 AVX2 CPU);
/// 与 SSE2 不同,不能默认为所有 x86 CPU 都支持 AVX2,调用前必须先用
/// avx2Supported() 做运行时探测,否则可能触发非法指令
/// </summary>
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
    #define     DXTC_AVX2_AVAILABLE    1
    #include    <immintrin.h>
#endif

/// <summary>
/// 16 字节对齐声明宏(原库依赖,MSVC / GCC 双实现)
/// </summary>
#ifndef ALIGN16
    #if defined(_MSC_VER)
        #define     ALIGN16(x)  __declspec(align(16)) x
    #else
        #define     ALIGN16(x)  x __attribute__((aligned(16)))
    #endif
#endif

namespace   DXTC
{
    /// <summary>
    /// 8 位无符号类型(原库命名,映射到引擎基础类型)
    /// </summary>
    using   BYTE    =   FE::uint8;
    /// <summary>
    /// 16 位无符号类型(原库命名,映射到引擎基础类型)
    /// </summary>
    using   WORD    =   FE::uint16;
    /// <summary>
    /// 32 位无符号类型(原库命名,映射到引擎基础类型)
    /// </summary>
    using   DWORD   =   FE::uint32;

    /// <summary>
    /// 把 RGBA8 整图压缩为 DXT1(BC1)块数据
    /// </summary>
    /// <param name="inBuf">源图 RGBA8 像素</param>
    /// <param name="outBuf">目标块数据缓冲,大小为 ceil(w/4)*ceil(h/4)*8 字节</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    void    compressImageDXT1(const BYTE* inBuf,BYTE* outBuf,int width,int height);
    /// <summary>
    /// 把 RGBA8 整图压缩为 DXT5(BC3)块数据
    /// </summary>
    /// <param name="inBuf">源图 RGBA8 像素</param>
    /// <param name="outBuf">目标块数据缓冲,大小为 ceil(w/4)*ceil(h/4)*16 字节</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="rowPitch">源图行字节数,0 表示 width*4</param>
    void    compressImageDXT5(const BYTE* inBuf,BYTE* outBuf,int width,int height,unsigned int rowPitch = 0);
    /// <summary>
    /// 把 RGBA 颜色打包为 RGB565
    /// </summary>
    /// <param name="color">4 字节颜色</param>
    /// <returns>RGB565 编码</returns>
    WORD    colorTo565(const BYTE* color);
    /// <summary>
    /// 向输出流写入 1 字节
    /// </summary>
    /// <param name="dest">输出游标,写入后前移</param>
    /// <param name="b">写入值</param>
    void    emitByte(BYTE*& dest,BYTE b);
    /// <summary>
    /// 向输出流写入 2 字节
    /// </summary>
    /// <param name="dest">输出游标,写入后前移</param>
    /// <param name="s">写入值</param>
    void    emitWord(BYTE*& dest,WORD s);
    /// <summary>
    /// 向输出流写入 4 字节
    /// </summary>
    /// <param name="dest">输出游标,写入后前移</param>
    /// <param name="i">写入值</param>
    void    emitDoubleWord(BYTE*& dest,DWORD i);
    /// <summary>
    /// 从源图取出 4x4 像素块(越界按边缘复制)
    /// </summary>
    /// <param name="inPtr">源图起始像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="colorBlock">输出块,64 字节 RGBA8</param>
    void    extractBlock(const BYTE* inPtr,int width,BYTE* colorBlock);
    /// <summary>
    /// 计算颜色块的包围盒端点(不含 alpha)
    /// </summary>
    /// <param name="colorBlock">64 字节 RGBA8 块</param>
    /// <param name="minColor">输出最小颜色(4 字节)</param>
    /// <param name="maxColor">输出最大颜色(4 字节)</param>
    void    getMinMaxColors(const BYTE* colorBlock,BYTE* minColor,BYTE* maxColor);
    /// <summary>
    /// 计算颜色块的包围盒端点(含 alpha,用于 DXT5)
    /// </summary>
    /// <param name="colorBlock">64 字节 RGBA8 块</param>
    /// <param name="minColor">输出最小颜色(4 字节)</param>
    /// <param name="maxColor">输出最大颜色(4 字节)</param>
    void    getMinMaxColorsWithAlpha(const BYTE* colorBlock,BYTE* minColor,BYTE* maxColor);
    /// <summary>
    /// 按端点选择表生成 16 像素的颜色索引
    /// </summary>
    /// <param name="colorBlock">64 字节 RGBA8 块</param>
    /// <param name="outBuf">输出游标,写入 4 字节索引后前移</param>
    /// <param name="minColor">最小颜色端点</param>
    /// <param name="maxColor">最大颜色端点</param>
    void    emitColorIndices(const BYTE* colorBlock,BYTE*& outBuf,const BYTE* minColor,const BYTE* maxColor);
    /// <summary>
    /// 按 alpha 端点生成 16 像素的 3bit alpha 索引
    /// </summary>
    /// <param name="colorBlock">64 字节 RGBA8 块</param>
    /// <param name="outBuf">输出游标,写入 6 字节索引后前移</param>
    /// <param name="minAlpha">最小 alpha 端点</param>
    /// <param name="maxAlpha">最大 alpha 端点</param>
    void    emitAlphaIndices(const BYTE* colorBlock,BYTE*& outBuf,const BYTE minAlpha,const BYTE maxAlpha);

#if defined(DXTC_SSE2_AVAILABLE)
    /// <summary>
    /// SSE2 版 DXT1 整图压缩,结果与标量版一致
    /// </summary>
    /// <param name="inBuf">源图 RGBA8 像素</param>
    /// <param name="outBuf">目标块数据缓冲</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    void    compressImageDXT1SSE2(const BYTE* inBuf,BYTE* outBuf,int width,int height);
    /// <summary>
    /// SSE2 版 DXT5 整图压缩,结果与标量版一致
    /// </summary>
    /// <param name="inBuf">源图 RGBA8 像素</param>
    /// <param name="outBuf">目标块数据缓冲</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="rowPitch">源图行字节数,0 表示 width*4</param>
    void    compressImageDXT5SSE2(const BYTE* inBuf,BYTE* outBuf,int width,int height,unsigned int rowPitch = 0);
    /// <summary>
    /// SSE2 版 4x4 像素块提取
    /// </summary>
    /// <param name="inPtr">源图起始像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="colorBlock">输出块,64 字节 RGBA8</param>
    void    extractBlockSSE2(const BYTE* inPtr,int width,BYTE* colorBlock);
    /// <summary>
    /// SSE2 版颜色包围盒端点计算(不含 alpha)
    /// </summary>
    /// <param name="colorBlock">64 字节 RGBA8 块</param>
    /// <param name="minColor">输出最小颜色(4 字节)</param>
    /// <param name="maxColor">输出最大颜色(4 字节)</param>
    void    getMinMaxColorsSSE2(const BYTE* colorBlock,BYTE* minColor,BYTE* maxColor);
    /// <summary>
    /// SSE2 版颜色索引生成
    /// </summary>
    /// <param name="colorBlock">64 字节 RGBA8 块</param>
    /// <param name="outBuf">输出游标,写入 4 字节索引后前移</param>
    /// <param name="minColor">最小颜色端点</param>
    /// <param name="maxColor">最大颜色端点</param>
    void    emitColorIndicesSSE2(const BYTE* colorBlock,BYTE*& outBuf,const BYTE* minColor,const BYTE* maxColor);
    /// <summary>
    /// SSE2 版 alpha 索引生成
    /// </summary>
    /// <param name="colorBlock">64 字节 RGBA8 块</param>
    /// <param name="outBuf">输出游标,写入 6 字节索引后前移</param>
    /// <param name="minAlpha">最小 alpha 端点</param>
    /// <param name="maxAlpha">最大 alpha 端点</param>
    void    emitAlphaIndicesSSE2(const BYTE* colorBlock,BYTE*& outBuf,const BYTE minAlpha,const BYTE maxAlpha);
#endif

#if defined(DXTC_AVX2_AVAILABLE)
    /// <summary>
    /// 运行时探测当前 CPU/OS 是否支持 AVX2(含 OS 对 YMM 上下文的保存)
    /// 首次调用后结果被缓存,后续调用无 CPUID 开销
    /// </summary>
    /// <returns>true:可调用下列 AVX2 入口;false:必须回退 SSE2 或标量实现</returns>
    bool    avx2Supported();
    /// <summary>
    /// AVX2 版 DXT1 整图压缩,输出与标量版逐字节一致
    /// </summary>
    /// <param name="inBuf">源图 RGBA8 像素</param>
    /// <param name="outBuf">目标块数据缓冲</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    void    compressImageDXT1AVX2(const BYTE* inBuf,BYTE* outBuf,int width,int height);
    /// <summary>
    /// AVX2 版 DXT5 整图压缩,输出与标量版逐字节一致
    /// </summary>
    /// <param name="inBuf">源图 RGBA8 像素</param>
    /// <param name="outBuf">目标块数据缓冲</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="rowPitch">源图行字节数,0 表示 width*4</param>
    void    compressImageDXT5AVX2(const BYTE* inBuf,BYTE* outBuf,int width,int height,unsigned int rowPitch = 0);
    /// <summary>
    /// AVX2 版 4x4 像素块提取(越界按边缘复制)
    /// </summary>
    /// <param name="inPtr">源图起始像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="colorBlock">输出块,64 字节 RGBA8</param>
    void    extractBlockAVX2(const BYTE* inPtr,int width,BYTE* colorBlock);
    /// <summary>
    /// AVX2 版颜色包围盒端点计算(alpha 端点一并写入第 4 字节,
    /// DXT1 不使用该字节,DXT5 直接复用)
    /// </summary>
    /// <param name="colorBlock">64 字节 RGBA8 块</param>
    /// <param name="minColor">输出最小颜色(4 字节)</param>
    /// <param name="maxColor">输出最大颜色(4 字节)</param>
    void    getMinMaxColorsAVX2(const BYTE* colorBlock,BYTE* minColor,BYTE* maxColor);
    /// <summary>
    /// AVX2 版颜色索引生成(一次算 8 像素,两批覆盖 16 像素)
    /// </summary>
    /// <param name="colorBlock">64 字节 RGBA8 块</param>
    /// <param name="outBuf">输出游标,写入 4 字节索引后前移</param>
    /// <param name="minColor">最小颜色端点</param>
    /// <param name="maxColor">最大颜色端点</param>
    void    emitColorIndicesAVX2(const BYTE* colorBlock,BYTE*& outBuf,const BYTE* minColor,const BYTE* maxColor);
    /// <summary>
    /// AVX2 版 alpha 索引生成(两批 8 像素并行比较)
    /// </summary>
    /// <param name="colorBlock">64 字节 RGBA8 块</param>
    /// <param name="outBuf">输出游标,写入 6 字节索引后前移</param>
    /// <param name="minAlpha">最小 alpha 端点</param>
    /// <param name="maxAlpha">最大 alpha 端点</param>
    void    emitAlphaIndicesAVX2(const BYTE* colorBlock,BYTE*& outBuf,const BYTE minAlpha,const BYTE maxAlpha);
#endif
}
