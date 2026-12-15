#pragma     once

/// 引擎基础类型(uint8/uint32/int32)与平台宏
#include    "../../inc/FEDefine.h"
/// 目标格式枚举 FEFormat(ASTC 6x6 的 UNORM / sRGB 两个变体)
#include    "../../inc/FEFormat.hpp"

namespace   FE
{
    /// <summary>
    /// ASTC 6x6 块压缩编解码器(自研实现,不依赖 libktx / astcenc / 任何第三方库)
    ///
    /// 对应格式:FMT_ASTC_6x6_UNORM / FMT_ASTC_6x6_SRGB(两者块字节完全相同,
    /// sRGB 只影响 GPU 采样时的反 gamma 处理,CPU 侧共用同一套编解码逻辑)。
    /// 每块 16 字节(块大小与块尺寸无关,ASTC 恒为 128bit),承载 6x6 = 36 个 RGBA8 texel。
    ///
    /// 与 FEAstc4x4 / FEAstc8x8 完全独立:三个模块各自持有自己的量化表、
    /// 位流读写、分区解码与编码器实现,互不包含、互不调用。
    ///
    /// 解码端按 ASTC LDR 规范实现完整的 2D 块模式:
    ///   - void-extent 常色块(UNORM16 颜色)
    ///   - 1~4 分区、双平面权重(plane2)、全部 LDR CEM(0/1/4/5/6/8/9/10/12/13)
    ///   - 权重网格的截断精度双线性上采样
    /// 位排布与 astcenc/libktx 一致,因此对 libktx 编码的块逐像素一致;
    /// 非法块与 HDR 块按 error color(不透明洋红)输出或返回失败,不抛异常。
    ///
    /// 编码端为"单分区 + 端点优化"的快速实现:
    ///   - 端点:最远点对求初值 → 最小二乘细化(2 轮)
    ///   - 权重:4x4 网格(双线性上采样),QUANT_16(16 级,4bit 纯位打包)
    ///   - 端点量化级别按剩余位预算自动选择(与解码端选择规则严格一致)
    ///   - 整块同色时写 void-extent 常色块(无损)
    ///
    /// 所有接口显式校验入参(空指针 / 零尺寸),失败返回 false 而不是抛异常。
    /// </summary>
    class   FEAstc6x6
    {
    public:
        /// 块宽度(像素)
        static  constexpr   uint32  BLOCK_WIDTH     =   6;
        /// 块高度(像素)
        static  constexpr   uint32  BLOCK_HEIGHT    =   6;
        /// 单块字节数
        static  constexpr   uint32  BLOCK_BYTES     =   16;

        /// <summary>
        /// 该格式是否由本模块处理
        /// </summary>
        /// <param name="fmt">目标块压缩格式</param>
        /// <returns>true:ASTC 6x6 的 UNORM/SRGB;false:其它格式</returns>
        static  bool    isValidFormat(FEFormat fmt);
        /// <summary>
        /// 该格式单块字节数
        /// </summary>
        /// <param name="fmt">块压缩格式</param>
        /// <returns>16;非本模块格式返回 0</returns>
        static  uint32  blockByteOf(FEFormat fmt);

        /// <summary>
        /// 单块压缩:6x6 RGBA8 → 16 字节 ASTC 块
        /// </summary>
        /// <param name="rgba">源块 6x6 RGBA8(144 字节,raster 行序)</param>
        /// <param name="outBlock">目标块缓冲(16 字节)</param>
        /// <returns>true:成功;false:入参非法(rgba/outBlock 为空)</returns>
        static  bool    compressBlock(const uint8* rgba,uint8* outBlock);
        /// <summary>
        /// 整图压缩:宽高不必是 6 的倍数(内部按边缘复制补齐到块对齐)
        /// </summary>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素,&gt;0)</param>
        /// <param name="height">源图高度(像素,&gt;0)</param>
        /// <param name="outBlocks">目标块缓冲,大小为 ceil(w/6)*ceil(h/6)*16</param>
        /// <returns>true:成功;false:入参非法(空指针或零尺寸)</returns>
        static  bool    compressImage(const uint8* rgba,uint32 width,uint32 height,uint8* outBlocks);

        /// <summary>
        /// 单块解压:16 字节 ASTC 块 → 6x6 RGBA8
        /// </summary>
        /// <param name="block">源块(16 字节)</param>
        /// <param name="outRGBA">目标 6x6 RGBA8(144 字节,raster 行序)</param>
        /// <returns>true:成功(非法块按 error color 输出);false:入参非法(空指针)</returns>
        static  bool    decompressBlock(const uint8* block,uint8* outRGBA);
        /// <summary>
        /// 整图解压:只写出 width*height 有效区域(块内越界 texel 丢弃)
        /// </summary>
        /// <param name="blocks">源块数据,大小为 ceil(w/6)*ceil(h/6)*16</param>
        /// <param name="width">目标宽度(像素,&gt;0)</param>
        /// <param name="height">目标高度(像素,&gt;0)</param>
        /// <param name="outRGBA">目标 RGBA8 紧凑像素(行距 width*4)</param>
        /// <returns>true:成功;false:入参非法(空指针或零尺寸)</returns>
        static  bool    decompressImage(const uint8* blocks,uint32 width,uint32 height,uint8* outRGBA);
    };
}
