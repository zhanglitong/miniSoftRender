// ============================================================================
// FEBc2 - BC2(DXT3)块压缩:标量后端 + SSE2 后端 + 运行时调度
//
// 模块职责
//   把紧凑 RGBA8 像素编码为 BC2 块数据(每 4x4 texel 一块),不依赖任何第三
//   方库。本文件包含标量后端、SSE2 后端以及 FEBc2 的全部非 AVX2 成员函数;
//   AVX2 后端放在本文件的 AVX2 段(该段用 pragma GCC target 局部开启指令集),
//   本文件只做前置声明与运行期探测后的分派,因此整个库不要求 CPU 支持 AVX2。
//
// 三套后端(输出逐字节一致,接口签名完全一致)
//   - Scalar:通用 C++,算法基准实现,任何平台可用,单块串行
//   - SSE2  :4 块一组做 lane 并行(lane = 块),仅 FEBC2_SSE2_AVAILABLE
//   - AVX2  :同一算法的 256 位实现,8 块一组,仅 FEBC2_AVX2_AVAILABLE 且需
//            运行期探测
//
// 输出布局(每块 16 字节,小端)
//   [0..7]   16 个像素的显式 4bit alpha(像素 i 位于第 i/2 字节的低/高半字节)
//   [8..9]   最大端点 RGB565
//   [10..11] 最小端点 RGB565
//   [12..15] 16 个 2bit 颜色索引(像素 i 占第 2i..2i+1 位,像素 0 在最低位)
//
// 颜色块算法:主元分析取端点 → 一维投影选索引 → 最小二乘细化;
// alpha 为 (a+8)/17 的 4bit 量化,不做端点搜索。quality 仅本格式生效:
// >= 160 时端点细化两轮,否则一轮。
//
// 本模块与 FEBc1 / FEBc3 / FEBc4 / FEBc5 完全独立:量化表、端点搜索、索引
// 匹配与各后端实现都在各自文件内,互不包含、互不调用。
// ============================================================================

#include    "FEBc2.h"

#include    <cstring>
#include    <cmath>
#include    <vector>
#include    <algorithm>

#if defined(FEBC2_SSE2_AVAILABLE)
    #include    <emmintrin.h>
#endif

#if defined(FEBC2_AVX2_AVAILABLE)
    #include    <immintrin.h>
#endif

namespace   FE
{
#if defined(FEBC2_AVX2_AVAILABLE)
    /// <summary>
    /// AVX2 后端的运行期探测(实现在本文件的 AVX2 段,结果内部缓存)
    /// </summary>
    /// <returns>true:可进入 AVX2 入口;false:回退 SSE2 或标量实现</returns>
    bool    bc2Avx2Supported();

    /// <summary>
    /// AVX2 版整图编码(实现在本文件的 AVX2 段)
    /// 调用前必须确认 bc2Avx2Supported() 为 true
    /// </summary>
    /// <param name="rgba">块对齐 RGBA8 紧凑图像(行距 width*4)</param>
    /// <param name="width">图像宽度(像素,4 的倍数)</param>
    /// <param name="height">图像高度(像素,4 的倍数)</param>
    /// <param name="out">目标块缓冲(每块 16 字节)</param>
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    compressImageBC2AVX2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality);
#endif

    namespace
    {
        /// <summary>
        /// 5bit 通道(32 级)单色块最优端点表:index 为原始 8bit 值,
        /// [0] 为 max 端点索引、[1] 为 min 端点索引
        /// </summary>
        inline  constexpr   uint8   OMATCH5[256][2] =
        {
            {  0,  0 }, {  0,  0 }, {  0,  1 }, {  0,  1 }, {  1,  0 }, {  1,  0 }, {  1,  0 }, {  1,  1 },
            {  1,  1 }, {  1,  1 }, {  1,  2 }, {  0,  4 }, {  2,  1 }, {  2,  1 }, {  2,  1 }, {  2,  2 },
            {  2,  2 }, {  2,  2 }, {  2,  3 }, {  1,  5 }, {  3,  2 }, {  3,  2 }, {  4,  0 }, {  3,  3 },
            {  3,  3 }, {  3,  3 }, {  3,  4 }, {  3,  4 }, {  3,  4 }, {  3,  5 }, {  4,  3 }, {  4,  3 },
            {  5,  2 }, {  4,  4 }, {  4,  4 }, {  4,  5 }, {  4,  5 }, {  5,  4 }, {  5,  4 }, {  5,  4 },
            {  6,  3 }, {  5,  5 }, {  5,  5 }, {  5,  6 }, {  4,  8 }, {  6,  5 }, {  6,  5 }, {  6,  5 },
            {  6,  6 }, {  6,  6 }, {  6,  6 }, {  6,  7 }, {  5,  9 }, {  7,  6 }, {  7,  6 }, {  8,  4 },
            {  7,  7 }, {  7,  7 }, {  7,  7 }, {  7,  8 }, {  7,  8 }, {  7,  8 }, {  7,  9 }, {  8,  7 },
            {  8,  7 }, {  9,  6 }, {  8,  8 }, {  8,  8 }, {  8,  9 }, {  8,  9 }, {  9,  8 }, {  9,  8 },
            {  9,  8 }, { 10,  7 }, {  9,  9 }, {  9,  9 }, {  9, 10 }, {  8, 12 }, { 10,  9 }, { 10,  9 },
            { 10,  9 }, { 10, 10 }, { 10, 10 }, { 10, 10 }, { 10, 11 }, {  9, 13 }, { 11, 10 }, { 11, 10 },
            { 12,  8 }, { 11, 11 }, { 11, 11 }, { 11, 11 }, { 11, 12 }, { 11, 12 }, { 11, 12 }, { 11, 13 },
            { 12, 11 }, { 12, 11 }, { 13, 10 }, { 12, 12 }, { 12, 12 }, { 12, 13 }, { 12, 13 }, { 13, 12 },
            { 13, 12 }, { 13, 12 }, { 14, 11 }, { 13, 13 }, { 13, 13 }, { 13, 14 }, { 12, 16 }, { 14, 13 },
            { 14, 13 }, { 14, 13 }, { 14, 14 }, { 14, 14 }, { 14, 14 }, { 14, 15 }, { 13, 17 }, { 15, 14 },
            { 15, 14 }, { 16, 12 }, { 15, 15 }, { 15, 15 }, { 15, 15 }, { 15, 16 }, { 15, 16 }, { 15, 16 },
            { 15, 17 }, { 16, 15 }, { 16, 15 }, { 17, 14 }, { 16, 16 }, { 16, 16 }, { 16, 17 }, { 16, 17 },
            { 17, 16 }, { 17, 16 }, { 17, 16 }, { 18, 15 }, { 17, 17 }, { 17, 17 }, { 17, 18 }, { 16, 20 },
            { 18, 17 }, { 18, 17 }, { 18, 17 }, { 18, 18 }, { 18, 18 }, { 18, 18 }, { 18, 19 }, { 17, 21 },
            { 19, 18 }, { 19, 18 }, { 20, 16 }, { 19, 19 }, { 19, 19 }, { 19, 19 }, { 19, 20 }, { 19, 20 },
            { 19, 20 }, { 19, 21 }, { 20, 19 }, { 20, 19 }, { 21, 18 }, { 20, 20 }, { 20, 20 }, { 20, 21 },
            { 20, 21 }, { 21, 20 }, { 21, 20 }, { 21, 20 }, { 22, 19 }, { 21, 21 }, { 21, 21 }, { 21, 22 },
            { 20, 24 }, { 22, 21 }, { 22, 21 }, { 22, 21 }, { 22, 22 }, { 22, 22 }, { 22, 22 }, { 22, 23 },
            { 21, 25 }, { 23, 22 }, { 23, 22 }, { 24, 20 }, { 23, 23 }, { 23, 23 }, { 23, 23 }, { 23, 24 },
            { 23, 24 }, { 23, 24 }, { 23, 25 }, { 24, 23 }, { 24, 23 }, { 25, 22 }, { 24, 24 }, { 24, 24 },
            { 24, 25 }, { 24, 25 }, { 25, 24 }, { 25, 24 }, { 25, 24 }, { 26, 23 }, { 25, 25 }, { 25, 25 },
            { 25, 26 }, { 24, 28 }, { 26, 25 }, { 26, 25 }, { 26, 25 }, { 26, 26 }, { 26, 26 }, { 26, 26 },
            { 26, 27 }, { 25, 29 }, { 27, 26 }, { 27, 26 }, { 28, 24 }, { 27, 27 }, { 27, 27 }, { 27, 27 },
            { 27, 28 }, { 27, 28 }, { 27, 28 }, { 27, 29 }, { 28, 27 }, { 28, 27 }, { 29, 26 }, { 28, 28 },
            { 28, 28 }, { 28, 29 }, { 28, 29 }, { 29, 28 }, { 29, 28 }, { 29, 28 }, { 30, 27 }, { 29, 29 },
            { 29, 29 }, { 29, 30 }, { 29, 30 }, { 30, 29 }, { 30, 29 }, { 30, 29 }, { 30, 30 }, { 30, 30 },
            { 30, 30 }, { 30, 31 }, { 30, 31 }, { 31, 30 }, { 31, 30 }, { 31, 30 }, { 31, 31 }, { 31, 31 },
        };
        /// <summary>
        /// 6bit 通道(64 级)单色块最优端点表
        /// </summary>
        inline  constexpr   uint8   OMATCH6[256][2] =
        {
            {  0,  0 }, {  0,  1 }, {  1,  0 }, {  1,  1 }, {  1,  1 }, {  1,  2 }, {  2,  1 }, {  2,  2 },
            {  2,  2 }, {  2,  3 }, {  3,  2 }, {  3,  3 }, {  3,  3 }, {  3,  4 }, {  4,  3 }, {  4,  4 },
            {  4,  4 }, {  4,  5 }, {  5,  4 }, {  5,  5 }, {  5,  5 }, {  5,  6 }, {  6,  5 }, {  6,  6 },
            {  6,  6 }, {  6,  7 }, {  7,  6 }, {  7,  7 }, {  7,  7 }, {  7,  8 }, {  8,  7 }, {  8,  8 },
            {  8,  8 }, {  8,  9 }, {  9,  8 }, {  9,  9 }, {  9,  9 }, {  9, 10 }, { 10,  9 }, { 10, 10 },
            { 10, 10 }, { 10, 11 }, { 11, 10 }, {  8, 16 }, { 11, 11 }, { 11, 12 }, { 12, 11 }, {  9, 17 },
            { 12, 12 }, { 12, 13 }, { 13, 12 }, { 11, 16 }, { 13, 13 }, { 13, 14 }, { 14, 13 }, { 12, 17 },
            { 14, 14 }, { 14, 15 }, { 15, 14 }, { 14, 16 }, { 15, 15 }, { 15, 16 }, { 16, 14 }, { 16, 15 },
            { 17, 14 }, { 16, 16 }, { 16, 17 }, { 17, 16 }, { 18, 15 }, { 17, 17 }, { 17, 18 }, { 18, 17 },
            { 20, 14 }, { 18, 18 }, { 18, 19 }, { 19, 18 }, { 21, 15 }, { 19, 19 }, { 19, 20 }, { 20, 19 },
            { 20, 20 }, { 20, 20 }, { 20, 21 }, { 21, 20 }, { 21, 21 }, { 21, 21 }, { 21, 22 }, { 22, 21 },
            { 22, 22 }, { 22, 22 }, { 22, 23 }, { 23, 22 }, { 23, 23 }, { 23, 23 }, { 23, 24 }, { 24, 23 },
            { 24, 24 }, { 24, 24 }, { 24, 25 }, { 25, 24 }, { 25, 25 }, { 25, 25 }, { 25, 26 }, { 26, 25 },
            { 26, 26 }, { 26, 26 }, { 26, 27 }, { 27, 26 }, { 24, 32 }, { 27, 27 }, { 27, 28 }, { 28, 27 },
            { 25, 33 }, { 28, 28 }, { 28, 29 }, { 29, 28 }, { 27, 32 }, { 29, 29 }, { 29, 30 }, { 30, 29 },
            { 28, 33 }, { 30, 30 }, { 30, 31 }, { 31, 30 }, { 30, 32 }, { 31, 31 }, { 31, 32 }, { 32, 30 },
            { 32, 31 }, { 33, 30 }, { 32, 32 }, { 32, 33 }, { 33, 32 }, { 34, 31 }, { 33, 33 }, { 33, 34 },
            { 34, 33 }, { 36, 30 }, { 34, 34 }, { 34, 35 }, { 35, 34 }, { 37, 31 }, { 35, 35 }, { 35, 36 },
            { 36, 35 }, { 36, 36 }, { 36, 36 }, { 36, 37 }, { 37, 36 }, { 37, 37 }, { 37, 37 }, { 37, 38 },
            { 38, 37 }, { 38, 38 }, { 38, 38 }, { 38, 39 }, { 39, 38 }, { 39, 39 }, { 39, 39 }, { 39, 40 },
            { 40, 39 }, { 40, 40 }, { 40, 40 }, { 40, 41 }, { 41, 40 }, { 41, 41 }, { 41, 41 }, { 41, 42 },
            { 42, 41 }, { 42, 42 }, { 42, 42 }, { 42, 43 }, { 43, 42 }, { 40, 48 }, { 43, 43 }, { 43, 44 },
            { 44, 43 }, { 41, 49 }, { 44, 44 }, { 44, 45 }, { 45, 44 }, { 43, 48 }, { 45, 45 }, { 45, 46 },
            { 46, 45 }, { 44, 49 }, { 46, 46 }, { 46, 47 }, { 47, 46 }, { 46, 48 }, { 47, 47 }, { 47, 48 },
            { 48, 46 }, { 48, 47 }, { 49, 46 }, { 48, 48 }, { 48, 49 }, { 49, 48 }, { 50, 47 }, { 49, 49 },
            { 49, 50 }, { 50, 49 }, { 52, 46 }, { 50, 50 }, { 50, 51 }, { 51, 50 }, { 53, 47 }, { 51, 51 },
            { 51, 52 }, { 52, 51 }, { 52, 52 }, { 52, 52 }, { 52, 53 }, { 53, 52 }, { 53, 53 }, { 53, 53 },
            { 53, 54 }, { 54, 53 }, { 54, 54 }, { 54, 54 }, { 54, 55 }, { 55, 54 }, { 55, 55 }, { 55, 55 },
            { 55, 56 }, { 56, 55 }, { 56, 56 }, { 56, 56 }, { 56, 57 }, { 57, 56 }, { 57, 57 }, { 57, 57 },
            { 57, 58 }, { 58, 57 }, { 58, 58 }, { 58, 58 }, { 58, 59 }, { 59, 58 }, { 59, 59 }, { 59, 59 },
            { 59, 60 }, { 60, 59 }, { 60, 60 }, { 60, 60 }, { 60, 61 }, { 61, 60 }, { 61, 61 }, { 61, 61 },
            { 61, 62 }, { 62, 61 }, { 62, 62 }, { 62, 62 }, { 62, 63 }, { 63, 62 }, { 63, 63 }, { 63, 63 },
        };
        /// <summary>
        /// 5bit 端点量化分界值
        /// </summary>
        inline  constexpr   float   MIDPOINT5[32] =
        {
            0.015686f, 0.047059f, 0.078431f, 0.111765f, 0.145098f, 0.176471f, 0.207843f, 0.241176f,
            0.274510f, 0.305882f, 0.337255f, 0.370588f, 0.403922f, 0.435294f, 0.466667f, 0.5f,
            0.533333f, 0.564706f, 0.596078f, 0.629412f, 0.662745f, 0.694118f, 0.725490f, 0.758824f,
            0.792157f, 0.823529f, 0.854902f, 0.888235f, 0.921569f, 0.952941f, 0.984314f, 1.0f
        };
        /// <summary>
        /// 6bit 端点量化分界值
        /// </summary>
        inline  constexpr   float   MIDPOINT6[64] =
        {
            0.007843f, 0.023529f, 0.039216f, 0.054902f, 0.070588f, 0.086275f, 0.101961f, 0.117647f,
            0.133333f, 0.149020f, 0.164706f, 0.180392f, 0.196078f, 0.211765f, 0.227451f, 0.245098f,
            0.262745f, 0.278431f, 0.294118f, 0.309804f, 0.325490f, 0.341176f, 0.356863f, 0.372549f,
            0.388235f, 0.403922f, 0.419608f, 0.435294f, 0.450980f, 0.466667f, 0.482353f, 0.500000f,
            0.517647f, 0.533333f, 0.549020f, 0.564706f, 0.580392f, 0.596078f, 0.611765f, 0.627451f,
            0.643137f, 0.658824f, 0.674510f, 0.690196f, 0.705882f, 0.721569f, 0.737255f, 0.754902f,
            0.772549f, 0.788235f, 0.803922f, 0.819608f, 0.835294f, 0.850980f, 0.866667f, 0.882353f,
            0.898039f, 0.913725f, 0.929412f, 0.945098f, 0.960784f, 0.976471f, 0.992157f, 1.0f
        };

        /// <summary>
        /// 8bit 定点乘法(四舍五入):(a*b)/255
        /// </summary>
        /// <param name="a">被乘数 0~255</param>
        /// <param name="b">乘数 0~255</param>
        /// <returns>乘积归一化结果</returns>
        inline  int     mul8Bit(int a,int b)
        {
            const   int     t   =   a * b + 128;
            return  (t + (t >> 8)) >> 8;
        }
        /// <summary>
        /// RGB565 → RGB888(按位复制扩展,与 GPU 解码一致)
        /// </summary>
        /// <param name="out">输出 4 字节(第 4 字节写 0)</param>
        /// <param name="v">RGB565 编码</param>
        inline  void    from16Bit(uint8* out,uint16 v)
        {
            const   int     rv  =   (v & 0xF800) >> 11;
            const   int     gv  =   (v & 0x07E0) >> 5;
            const   int     bv  =   (v & 0x001F) >> 0;
            out[0]  =   uint8((rv * 33) >> 2);
            out[1]  =   uint8((gv * 65) >> 4);
            out[2]  =   uint8((bv * 33) >> 2);
            out[3]  =   0;
        }
        /// <summary>
        /// RGB888 → RGB565(按 8bit 定点四舍五入)
        /// </summary>
        /// <param name="r">红通道 0~255</param>
        /// <param name="g">绿通道 0~255</param>
        /// <param name="b">蓝通道 0~255</param>
        /// <returns>RGB565 编码</returns>
        inline  uint16  as16Bit(int r,int g,int b)
        {
            return  uint16((mul8Bit(r,31) << 11) + (mul8Bit(g,63) << 5) + mul8Bit(b,31));
        }
        /// <summary>
        /// 端点间 1/3 线性插值(无舍入偏置,符合 S3TC/DX10 规范)
        /// </summary>
        /// <param name="a">起点</param>
        /// <param name="b">终点</param>
        /// <returns>(2a+b)/3</returns>
        inline  int     lerp13(int a,int b)
        {
            return  (2 * a + b) / 3;
        }
        /// <summary>
        /// 对 RGB 三通道同时做 1/3 插值
        /// </summary>
        /// <param name="out">输出颜色 4 字节(第 4 字节不写)</param>
        /// <param name="p1">起点颜色</param>
        /// <param name="p2">终点颜色</param>
        inline  void    lerp13RGB(uint8* out,const uint8* p1,const uint8* p2)
        {
            out[0]  =   uint8(lerp13(p1[0],p2[0]));
            out[1]  =   uint8(lerp13(p1[1],p2[1]));
            out[2]  =   uint8(lerp13(p1[2],p2[2]));
        }
        /// <summary>
        /// 由两个 565 端点展开出 BC1 的 4 色调色板
        /// </summary>
        /// <param name="color">输出 4×4 字节调色板</param>
        /// <param name="c0">端点 0</param>
        /// <param name="c1">端点 1</param>
        inline  void    evalColors(uint8* color,uint16 c0,uint16 c1)
        {
            from16Bit(color + 0,c0);
            from16Bit(color + 4,c1);
            lerp13RGB(color + 8,color + 0,color + 4);
            lerp13RGB(color + 12,color + 4,color + 0);
        }
        /// <summary>
        /// 浮点归一化值 → 5bit 索引(带分界值修正)
        /// </summary>
        /// <param name="x">[0,1] 归一化值</param>
        /// <returns>0~31</returns>
        inline  uint16  quantize5(float x)
        {
            x   =   x < 0 ? 0 : x > 1 ? 1 : x;
            uint16  q   =   uint16(x * 31);
            q   +=  (x > MIDPOINT5[q]) ? 1 : 0;
            return  q;
        }
        /// <summary>
        /// 浮点归一化值 → 6bit 索引(带分界值修正)
        /// </summary>
        /// <param name="x">[0,1] 归一化值</param>
        /// <returns>0~63</returns>
        inline  uint16  quantize6(float x)
        {
            x   =   x < 0 ? 0 : x > 1 ? 1 : x;
            uint16  q   =   uint16(x * 63);
            q   +=  (x > MIDPOINT6[q]) ? 1 : 0;
            return  q;
        }

        /// <summary>
        /// 统计 3 个颜色通道的均值(四舍五入)与极值,用于主元分析的初值与尺度
        /// </summary>
        /// <param name="block">4x4 RGBA8 块(64 字节)</param>
        /// <param name="mu">输出:通道均值</param>
        /// <param name="mn">输出:通道最小值</param>
        /// <param name="mx">输出:通道最大值</param>
        void    channelStats(const uint8* block,int mu[3],int mn[3],int mx[3])
        {
            for (int ch = 0; ch < 3; ++ch)
            {
                const   uint8*  bp  =   block + ch;
                int     muv =   bp[0];
                int     minv    =   bp[0];
                int     maxv    =   bp[0];
                for (int i = 4; i < 64; i += 4)
                {
                    muv +=  bp[i];
                    if (bp[i] < minv)           minv    =   bp[i];
                    else if (bp[i] > maxv)      maxv    =   bp[i];
                }
                mu[ch]  =   (muv + 8) >> 4;
                mn[ch]  =   minv;
                mx[ch]  =   maxv;
            }
        }

        /// <summary>
        /// 统计 16 像素的 3x3 协方差矩阵(6 个独立分量,整数累加)
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="mu">通道均值</param>
        /// <param name="cov">输出 cov[0]=rr cov[1]=rg cov[2]=rb cov[3]=gg cov[4]=gb cov[5]=bb</param>
        void    channelCovariance(const uint8* block,const int mu[3],int cov[6])
        {
            cov[0]  =   0;
            cov[1]  =   0;
            cov[2]  =   0;
            cov[3]  =   0;
            cov[4]  =   0;
            cov[5]  =   0;
            for (int i = 0; i < 16; ++i)
            {
                const   int     r   =   int(block[i * 4 + 0]) - mu[0];
                const   int     g   =   int(block[i * 4 + 1]) - mu[1];
                const   int     b   =   int(block[i * 4 + 2]) - mu[2];
                cov[0]  +=  r * r;
                cov[1]  +=  r * g;
                cov[2]  +=  r * b;
                cov[3]  +=  g * g;
                cov[4]  +=  g * b;
                cov[5]  +=  b * b;
            }
        }

        /// <summary>
        /// 颜色优化第一步:主元分析求主轴方向,再投影取极值点作为端点
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="pmax16">输出:最大端点(RGB565)</param>
        /// <param name="pmin16">输出:最小端点(RGB565)</param>
        void    optimizeColorsBlock(const uint8* block,uint16* pmax16,uint16* pmin16)
        {
            int     mu[3];
            int     mn[3];
            int     mx[3];
            int     cov[6];
            channelStats(block,mu,mn,mx);
            channelCovariance(block,mu,cov);

            float   covf[6];
            for (int i = 0; i < 6; ++i)
                covf[i] =   float(cov[i]) / 255.0f;

            float   vfr =   float(mx[0] - mn[0]);
            float   vfg =   float(mx[1] - mn[1]);
            float   vfb =   float(mx[2] - mn[2]);

            /// 幂迭代 4 次逼近协方差矩阵主特征向量
            for (int iter = 0; iter < 4; ++iter)
            {
                const   float   r   =   vfr * covf[0] + vfg * covf[1] + vfb * covf[2];
                const   float   g   =   vfr * covf[1] + vfg * covf[3] + vfb * covf[4];
                const   float   b   =   vfr * covf[2] + vfg * covf[4] + vfb * covf[5];
                vfr =   r;
                vfg =   g;
                vfb =   b;
            }

            double  magn    =   std::fabs(vfr);
            if (std::fabs(vfg) > magn)  magn    =   std::fabs(vfg);
            if (std::fabs(vfb) > magn)  magn    =   std::fabs(vfb);

            int     v_r;
            int     v_g;
            int     v_b;
            if (magn < 4.0f)
            {
                /// 主轴过短 → 退化为亮度方向(JPEG YCbCr 亮度系数 ×1000)
                v_r =   299;
                v_g =   587;
                v_b =   114;
            }
            else
            {
                magn    =   512.0 / magn;
                v_r =   int(vfr * magn);
                v_g =   int(vfg * magn);
                v_b =   int(vfb * magn);
            }

            /// 沿主轴投影取最远两点
            const   uint8*  minp    =   block;
            const   uint8*  maxp    =   block;
            int     mind    =   block[0] * v_r + block[1] * v_g + block[2] * v_b;
            int     maxd    =   mind;
            for (int i = 1; i < 16; ++i)
            {
                const   int     dot =   block[i * 4 + 0] * v_r + block[i * 4 + 1] * v_g + block[i * 4 + 2] * v_b;
                if (dot < mind)
                {
                    mind    =   dot;
                    minp    =   block + i * 4;
                }
                if (dot > maxd)
                {
                    maxd    =   dot;
                    maxp    =   block + i * 4;
                }
            }

            *pmax16 =   as16Bit(maxp[0],maxp[1],maxp[2]);
            *pmin16 =   as16Bit(minp[0],minp[1],minp[2]);
        }

        /// <summary>
        /// 颜色优化第二步:把 16 像素投影到"端点连线"这一维上选最近索引
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="color">evalColors 生成的 4 色调色板</param>
        /// <returns>16 像素 2bit 索引位掩码(像素 i 在 bit 2i)</returns>
        uint32  matchColorsBlock(const uint8* block,const uint8* color)
        {
            const   int     dirr    =   color[0 * 4 + 0] - color[1 * 4 + 0];
            const   int     dirg    =   color[0 * 4 + 1] - color[1 * 4 + 1];
            const   int     dirb    =   color[0 * 4 + 2] - color[1 * 4 + 2];
            int     dots[16];
            int     stops[4];
            for (int i = 0; i < 16; ++i)
                dots[i] =   block[i * 4 + 0] * dirr + block[i * 4 + 1] * dirg + block[i * 4 + 2] * dirb;
            for (int i = 0; i < 4; ++i)
                stops[i] =  color[i * 4 + 0] * dirr + color[i * 4 + 1] * dirg + color[i * 4 + 2] * dirb;

            const   int     c0Point     =   stops[1] + stops[3];
            const   int     halfPoint   =   stops[3] + stops[2];
            const   int     c3Point     =   stops[2] + stops[0];

            uint32  mask    =   0;
            for (int i = 15; i >= 0; --i)
            {
                const   int     dot =   dots[i] * 2;
                mask    <<= 2;
                if (dot < halfPoint)
                    mask    |=  (dot < c0Point) ? 1 : 3;
                else
                    mask    |=  (dot < c3Point) ? 2 : 0;
            }
            return  mask;
        }

        /// <summary>
        /// 颜色优化第三步:用最小二乘解端点(法方程 + 克莱姆法则),再量化回 565
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="pmax16">输入输出:最大端点</param>
        /// <param name="pmin16">输入输出:最小端点</param>
        /// <param name="mask">当前 2bit 索引掩码</param>
        /// <returns>true:端点发生变化,需要重新匹配索引</returns>
        bool    refineBlock(const uint8* block,uint16* pmax16,uint16* pmin16,uint32 mask)
        {
            /// 各索引对应的插值权重(索引 0/1 为端点,2/3 为 2/3、1/3 权重)
            static  const   int     w1Tab[4]    =   { 3,0,2,1 };
            /// 法方程系数的预乘表:每个像素按索引贡献一组 xxx/xy/yy
            static  const   int     prods[4]    =   { 0x090000,0x000900,0x040102,0x010402 };

            const   uint16  oldMin  =   *pmin16;
            const   uint16  oldMax  =   *pmax16;
            uint16          min16;
            uint16          max16;
            uint32          cm      =   mask;

            if ((mask ^ (mask << 2)) < 4)
            {
                /// 所有像素索引相同:法方程奇异,改用均值颜色的最优单色端点表
                int     r   =   8;
                int     g   =   8;
                int     b   =   8;
                for (int i = 0; i < 16; ++i)
                {
                    r   +=  block[i * 4 + 0];
                    g   +=  block[i * 4 + 1];
                    b   +=  block[i * 4 + 2];
                }
                r   >>= 4;
                g   >>= 4;
                b   >>= 4;
                max16   =   uint16((OMATCH5[r][0] << 11) | (OMATCH6[g][0] << 5) | OMATCH5[b][0]);
                min16   =   uint16((OMATCH5[r][1] << 11) | (OMATCH6[g][1] << 5) | OMATCH5[b][1]);
            }
            else
            {
                int     akku    =   0;
                int     At1_r   =   0;
                int     At1_g   =   0;
                int     At1_b   =   0;
                int     At2_r   =   0;
                int     At2_g   =   0;
                int     At2_b   =   0;
                for (int i = 0; i < 16; ++i, cm >>= 2)
                {
                    const   int     step    =   int(cm & 3);
                    const   int     w1      =   w1Tab[step];
                    const   int     r       =   block[i * 4 + 0];
                    const   int     g       =   block[i * 4 + 1];
                    const   int     b       =   block[i * 4 + 2];
                    akku    +=  prods[step];
                    At1_r   +=  w1 * r;
                    At1_g   +=  w1 * g;
                    At1_b   +=  w1 * b;
                    At2_r   +=  r;
                    At2_g   +=  g;
                    At2_b   +=  b;
                }
                At2_r   =   3 * At2_r - At1_r;
                At2_g   =   3 * At2_g - At1_g;
                At2_b   =   3 * At2_b - At1_b;

                /// 从累加器取出法方程的 xxx / yy / xy
                const   int     xx  =   akku >> 16;
                const   int     yy  =   (akku >> 8) & 0xFF;
                const   int     xy  =   (akku >> 0) & 0xFF;

                const   float   f   =   3.0f / 255.0f / float(xx * yy - xy * xy);

                max16   =   uint16(quantize5((At1_r * yy - At2_r * xy) * f) << 11);
                max16   |=  uint16(quantize6((At1_g * yy - At2_g * xy) * f) << 5);
                max16   |=  uint16(quantize5((At1_b * yy - At2_b * xy) * f) << 0);

                min16   =   uint16(quantize5((At2_r * xx - At1_r * xy) * f) << 11);
                min16   |=  uint16(quantize6((At2_g * xx - At1_g * xy) * f) << 5);
                min16   |=  uint16(quantize5((At2_b * xx - At1_b * xy) * f) << 0);
            }

            *pmin16 =   min16;
            *pmax16 =   max16;
            return  oldMin != min16 || oldMax != max16;
        }

        /// <summary>
        /// 颜色块编码:端点优化 → 索引匹配 → 细化
        /// </summary>
        /// <param name="dest">输出 8 字节颜色块</param>
        /// <param name="block">4x4 RGBA8 块(仅 RGB 参与,alpha 只影响"单色块"判定)</param>
        /// <param name="quality">质量参数,&gt;=160 时细化两轮</param>
        void    compressColorBlock(uint8* dest,const uint8* block,int quality)
        {
            const   int     refineCount =   (quality >= 160) ? 2 : 1;

            /// 单色块判定按 32bit 整像素比较(含 alpha)
            bool            constant    =   true;
            for (int i = 1; i < 16; ++i)
            {
                if (std::memcmp(block + i * 4,block,4) != 0)
                {
                    constant    =   false;
                    break;
                }
            }

            uint8           color[16];
            uint16          max16;
            uint16          min16;
            uint32          mask;
            if (constant)
            {
                const   int     r   =   block[0];
                const   int     g   =   block[1];
                const   int     b   =   block[2];
                mask    =   0xAAAAAAAAu;
                max16   =   uint16((OMATCH5[r][0] << 11) | (OMATCH6[g][0] << 5) | OMATCH5[b][0]);
                min16   =   uint16((OMATCH5[r][1] << 11) | (OMATCH6[g][1] << 5) | OMATCH5[b][1]);
            }
            else
            {
                /// 第一步:主元分析 + 沿主轴投影匹配索引
                optimizeColorsBlock(block,&max16,&min16);
                if (max16 != min16)
                {
                    evalColors(color,max16,min16);
                    mask    =   matchColorsBlock(block,color);
                }
                else
                {
                    mask    =   0;
                }

                /// 第三~N 步:端点细化(每轮解一次最小二乘并重新匹配索引)
                for (int i = 0; i < refineCount; ++i)
                {
                    const   uint32  lastMask    =   mask;
                    if (refineBlock(block,&max16,&min16,mask))
                    {
                        if (max16 != min16)
                        {
                            evalColors(color,max16,min16);
                            mask    =   matchColorsBlock(block,color);
                        }
                        else
                        {
                            mask    =   0;
                            break;
                        }
                    }
                    if (mask == lastMask)
                        break;
                }
            }

            /// BC1 规范要求端点 0 &gt;= 端点 1,否则三色模式语义改变
            if (max16 < min16)
            {
                const   uint16  t   =   min16;
                min16   =   max16;
                max16   =   t;
                mask    ^=  0x55555555u;
            }

            dest[0] =   uint8(max16);
            dest[1] =   uint8(max16 >> 8);
            dest[2] =   uint8(min16);
            dest[3] =   uint8(min16 >> 8);
            dest[4] =   uint8(mask);
            dest[5] =   uint8(mask >> 8);
            dest[6] =   uint8(mask >> 16);
            dest[7] =   uint8(mask >> 24);
        }

        /// <summary>
        /// BC2 显式 4bit alpha 打包:16 像素 × 4bit = 8 字节,
        /// 行主序 i = y*4 + x,偶数像素在字节低位
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="out">输出块首地址,只写前 8 字节</param>
        void    packBC2Alpha(const uint8* block,uint8* out)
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
        /// 取出整幅块对齐图像中的 4x4 块(64 字节 RGBA8,raster 行序)
        /// </summary>
        /// <param name="rgba">块对齐 RGBA8 紧凑图像(行距 width*4)</param>
        /// <param name="width">图像宽度(4 的倍数)</param>
        /// <param name="bx">块列索引</param>
        /// <param name="by">块行索引</param>
        /// <param name="block">输出 64 字节块</param>
        void    gatherBlock(const uint8* rgba,uint32 width,uint32 bx,uint32 by,uint8* block)
        {
            const   uint8*  src =   rgba + size_t(by * 4) * width * 4 + size_t(bx) * 16;
            for (int y = 0; y < 4; ++y)
                std::memcpy(block + y * 16,src + size_t(y) * width * 4,16);
        }

        /// <summary>
        /// 标量版单块编码:布局为 [8B 显式 4bit alpha][8B 颜色块]
        /// </summary>
        /// <param name="block">4x4 RGBA8 块(64 字节)</param>
        /// <param name="out">目标块缓冲(16 字节)</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        void    compressSingleBlockBC2(const uint8* block,uint8* out,int quality)
        {
            compressColorBlock(out + 8,block,quality);
            packBC2Alpha(block,out);
        }

        /// <summary>
        /// 标量版整图编码:按块行序串行处理(单块串行,无 lane 并行)
        /// </summary>
        /// <param name="rgba">块对齐 RGBA8 紧凑图像(行距 width*4)</param>
        /// <param name="width">图像宽度(像素,4 的倍数)</param>
        /// <param name="height">图像高度(像素,4 的倍数)</param>
        /// <param name="out">目标块缓冲(每块 16 字节)</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        void    compressImageBC2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
        {
            const   uint32      bw      =   width / 4;
            const   uint32      bh      =   height / 4;
            const   uint32      blkByte =   FEBc2::BLOCK_BYTES;

            uint8   block[64];
            for (uint32 by = 0; by < bh; ++by)
            {
                for (uint32 bx = 0; bx < bw; ++bx)
                {
                    gatherBlock(rgba,width,bx,by,block);
                    compressSingleBlockBC2(block,out + (size_t(by) * bw + bx) * blkByte,quality);
                }
            }
        }

#if defined(FEBC2_SSE2_AVAILABLE)
        /// <summary>
        /// SSE2 版 16 字节向量内取最小字节
        /// </summary>
        /// <param name="v">16 个 uint8</param>
        /// <returns>最小值</returns>
        inline  int     hminU8(const __m128i v)
        {
            __m128i t   =   _mm_min_epu8(v,_mm_srli_si128(v,8));
            t   =   _mm_min_epu8(t,_mm_srli_si128(t,4));
            t   =   _mm_min_epu8(t,_mm_srli_si128(t,2));
            t   =   _mm_min_epu8(t,_mm_srli_si128(t,1));
            return  _mm_cvtsi128_si32(t) & 0xFF;
        }
        /// <summary>
        /// SSE2 版 16 字节向量内取最大字节
        /// </summary>
        /// <param name="v">16 个 uint8</param>
        /// <returns>最大值</returns>
        inline  int     hmaxU8(const __m128i v)
        {
            __m128i t   =   _mm_max_epu8(v,_mm_srli_si128(v,8));
            t   =   _mm_max_epu8(t,_mm_srli_si128(t,4));
            t   =   _mm_max_epu8(t,_mm_srli_si128(t,2));
            t   =   _mm_max_epu8(t,_mm_srli_si128(t,1));
            return  _mm_cvtsi128_si32(t) & 0xFF;
        }
        /// <summary>
        /// SSE2 版 16 字节向量求和(两个 64bit 累加器相加)
        /// </summary>
        /// <param name="v">16 个 uint8</param>
        /// <returns>总和</returns>
        inline  int     hsumU8(const __m128i v)
        {
            const   __m128i s   =   _mm_sad_epu8(v,_mm_setzero_si128());
            return  _mm_cvtsi128_si32(s) + _mm_cvtsi128_si32(_mm_srli_si128(s,8));
        }

        /// <summary>
        /// SSE2 版从 4x4 RGBA8 块中抽出一个通道的 16 个字节(向量化前的紧凑化)
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="ch">通道索引 0/1/2</param>
        /// <param name="out">输出 16 字节(16 字节对齐)</param>
        inline  void    extractChannel(const uint8* block,int ch,uint8* out)
        {
            for (int i = 0; i < 16; ++i)
                out[i]  =   block[i * 4 + ch];
        }

        /// <summary>
        /// SSE2 版通道统计:均值(四舍五入)与极值
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="mu">输出:通道均值</param>
        /// <param name="mn">输出:通道最小值</param>
        /// <param name="mx">输出:通道最大值</param>
        void    channelStatsSSE2(const uint8* block,int mu[3],int mn[3],int mx[3])
        {
            alignas(16) uint8   ch[16];
            for (int c = 0; c < 3; ++c)
            {
                extractChannel(block,c,ch);
                const   __m128i v   =   _mm_load_si128(reinterpret_cast<const __m128i*>(ch));
                mu[c]   =   (hsumU8(v) + 8) >> 4;
                mn[c]   =   hminU8(v);
                mx[c]   =   hmaxU8(v);
            }
        }

        /// <summary>
        /// SSE2 版协方差矩阵:把 16 像素拆成 8+8 两组,用 pmaddwd 在 int32 通道累加
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="mu">通道均值</param>
        /// <param name="cov">输出 6 个独立分量</param>
        void    channelCovarianceSSE2(const uint8* block,const int mu[3],int cov[6])
        {
            alignas(16) int16   r[16];
            alignas(16) int16   g[16];
            alignas(16) int16   b[16];
            for (int i = 0; i < 16; ++i)
            {
                r[i]    =   int16(block[i * 4 + 0] - mu[0]);
                g[i]    =   int16(block[i * 4 + 1] - mu[1]);
                b[i]    =   int16(block[i * 4 + 2] - mu[2]);
            }

            const   __m128i zero    =   _mm_setzero_si128();
            __m128i         acc[6];
            for (int i = 0; i < 6; ++i)
                acc[i]  =   zero;

            for (int half = 0; half < 2; ++half)
            {
                const   __m128i vr  =   _mm_load_si128(reinterpret_cast<const __m128i*>(r + half * 8));
                const   __m128i vg  =   _mm_load_si128(reinterpret_cast<const __m128i*>(g + half * 8));
                const   __m128i vb  =   _mm_load_si128(reinterpret_cast<const __m128i*>(b + half * 8));
                /// madd([x,y],[y,0]) = x*y,把 int16 乘积无溢出地累加到 int32
                acc[0]  =   _mm_add_epi32(acc[0],_mm_madd_epi16(_mm_unpacklo_epi16(vr,zero),_mm_unpacklo_epi16(vr,zero)));
                acc[1]  =   _mm_add_epi32(acc[1],_mm_madd_epi16(_mm_unpacklo_epi16(vr,vg),_mm_unpacklo_epi16(vg,zero)));
                acc[2]  =   _mm_add_epi32(acc[2],_mm_madd_epi16(_mm_unpacklo_epi16(vr,vb),_mm_unpacklo_epi16(vb,zero)));
                acc[3]  =   _mm_add_epi32(acc[3],_mm_madd_epi16(_mm_unpacklo_epi16(vg,zero),_mm_unpacklo_epi16(vg,zero)));
                acc[4]  =   _mm_add_epi32(acc[4],_mm_madd_epi16(_mm_unpacklo_epi16(vg,vb),_mm_unpacklo_epi16(vb,zero)));
                acc[5]  =   _mm_add_epi32(acc[5],_mm_madd_epi16(_mm_unpacklo_epi16(vb,zero),_mm_unpacklo_epi16(vb,zero)));

                acc[0]  =   _mm_add_epi32(acc[0],_mm_madd_epi16(_mm_unpackhi_epi16(vr,zero),_mm_unpackhi_epi16(vr,zero)));
                acc[1]  =   _mm_add_epi32(acc[1],_mm_madd_epi16(_mm_unpackhi_epi16(vr,vg),_mm_unpackhi_epi16(vg,zero)));
                acc[2]  =   _mm_add_epi32(acc[2],_mm_madd_epi16(_mm_unpackhi_epi16(vr,vb),_mm_unpackhi_epi16(vb,zero)));
                acc[3]  =   _mm_add_epi32(acc[3],_mm_madd_epi16(_mm_unpackhi_epi16(vg,zero),_mm_unpackhi_epi16(vg,zero)));
                acc[4]  =   _mm_add_epi32(acc[4],_mm_madd_epi16(_mm_unpackhi_epi16(vg,vb),_mm_unpackhi_epi16(vb,zero)));
                acc[5]  =   _mm_add_epi32(acc[5],_mm_madd_epi16(_mm_unpackhi_epi16(vb,zero),_mm_unpackhi_epi16(vb,zero)));
            }

            for (int i = 0; i < 6; ++i)
            {
                /// 水平求和:4 个 int32 累加
                const   __m128i s   =   _mm_add_epi32(acc[i],_mm_srli_si128(acc[i],8));
                const   __m128i s2  =   _mm_add_epi32(s,_mm_srli_si128(s,4));
                cov[i]  =   _mm_cvtsi128_si32(s2);
            }
        }

        /// <summary>
        /// SSE2 版颜色优化:主元分析求主轴并取最远两点作为端点
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="pmax16">输出:最大端点</param>
        /// <param name="pmin16">输出:最小端点</param>
        void    optimizeColorsBlockSSE2(const uint8* block,uint16* pmax16,uint16* pmin16)
        {
            int     mu[3];
            int     mn[3];
            int     mx[3];
            int     cov[6];
            channelStatsSSE2(block,mu,mn,mx);
            channelCovarianceSSE2(block,mu,cov);

            float   covf[6];
            for (int i = 0; i < 6; ++i)
                covf[i] =   float(cov[i]) / 255.0f;

            float   vfr =   float(mx[0] - mn[0]);
            float   vfg =   float(mx[1] - mn[1]);
            float   vfb =   float(mx[2] - mn[2]);

            for (int iter = 0; iter < 4; ++iter)
            {
                const   float   r   =   vfr * covf[0] + vfg * covf[1] + vfb * covf[2];
                const   float   g   =   vfr * covf[1] + vfg * covf[3] + vfb * covf[4];
                const   float   b   =   vfr * covf[2] + vfg * covf[4] + vfb * covf[5];
                vfr =   r;
                vfg =   g;
                vfb =   b;
            }

            double  magn    =   std::fabs(vfr);
            if (std::fabs(vfg) > magn)  magn    =   std::fabs(vfg);
            if (std::fabs(vfb) > magn)  magn    =   std::fabs(vfb);

            int     v_r;
            int     v_g;
            int     v_b;
            if (magn < 4.0f)
            {
                v_r =   299;
                v_g =   587;
                v_b =   114;
            }
            else
            {
                magn    =   512.0 / magn;
                v_r =   int(vfr * magn);
                v_g =   int(vfg * magn);
                v_b =   int(vfb * magn);
            }

            const   uint8*  minp    =   block;
            const   uint8*  maxp    =   block;
            int     mind    =   block[0] * v_r + block[1] * v_g + block[2] * v_b;
            int     maxd    =   mind;
            for (int i = 1; i < 16; ++i)
            {
                const   int     dot =   block[i * 4 + 0] * v_r + block[i * 4 + 1] * v_g + block[i * 4 + 2] * v_b;
                if (dot < mind)
                {
                    mind    =   dot;
                    minp    =   block + i * 4;
                }
                if (dot > maxd)
                {
                    maxd    =   dot;
                    maxp    =   block + i * 4;
                }
            }

            *pmax16 =   as16Bit(maxp[0],maxp[1],maxp[2]);
            *pmin16 =   as16Bit(minp[0],minp[1],minp[2]);
        }

        /// <summary>
        /// SSE2 版索引匹配:16 像素沿端点方向投影用 pmaddwd 一次算 4 个
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="color">4 色调色板</param>
        /// <returns>16 像素 2bit 索引掩码</returns>
        uint32  matchColorsBlockSSE2(const uint8* block,const uint8* color)
        {
            const   int     dirr    =   color[0 * 4 + 0] - color[1 * 4 + 0];
            const   int     dirg    =   color[0 * 4 + 1] - color[1 * 4 + 1];
            const   int     dirb    =   color[0 * 4 + 2] - color[1 * 4 + 2];
            alignas(16) int dots[16];
            int     stops[4];
            for (int i = 0; i < 4; ++i)
                stops[i] =  color[i * 4 + 0] * dirr + color[i * 4 + 1] * dirg + color[i * 4 + 2] * dirb;

            alignas(16) int16   rg[32];
            alignas(16) int16   bb[32];
            for (int i = 0; i < 16; ++i)
            {
                rg[i * 2 + 0]   =   int16(block[i * 4 + 0]);
                rg[i * 2 + 1]   =   int16(block[i * 4 + 1]);
                bb[i * 2 + 0]   =   int16(block[i * 4 + 2]);
                bb[i * 2 + 1]   =   0;
            }

            alignas(16) int16   dirPair[8];
            alignas(16) int16   dirBlue[8];
            for (int i = 0; i < 4; ++i)
            {
                dirPair[i * 2 + 0]  =   int16(dirr);
                dirPair[i * 2 + 1]  =   int16(dirg);
                dirBlue[i * 2 + 0]  =   int16(dirb);
                dirBlue[i * 2 + 1]  =   0;
            }
            const   __m128i vdirRG    =   _mm_load_si128(reinterpret_cast<const __m128i*>(dirPair));
            const   __m128i vdirB0    =   _mm_load_si128(reinterpret_cast<const __m128i*>(dirBlue));
            for (int group = 0; group < 4; ++group)
            {
                const   __m128i vrg =   _mm_load_si128(reinterpret_cast<const __m128i*>(rg + group * 8));
                const   __m128i vbb =   _mm_load_si128(reinterpret_cast<const __m128i*>(bb + group * 8));
                const   __m128i s   =   _mm_add_epi32(_mm_madd_epi16(vrg,vdirRG),_mm_madd_epi16(vbb,vdirB0));
                _mm_store_si128(reinterpret_cast<__m128i*>(dots + group * 4),s);
            }

            const   int     c0Point     =   stops[1] + stops[3];
            const   int     halfPoint   =   stops[3] + stops[2];
            const   int     c3Point     =   stops[2] + stops[0];

            uint32  mask    =   0;
            for (int i = 15; i >= 0; --i)
            {
                const   int     dot =   dots[i] * 2;
                mask    <<= 2;
                if (dot < halfPoint)
                    mask    |=  (dot < c0Point) ? 1 : 3;
                else
                    mask    |=  (dot < c3Point) ? 2 : 0;
            }
            return  mask;
        }

        /// <summary>
        /// SSE2 版端点细化:法方程累加与标量版同序,仅把逐像素整数累加交给编译器向量化
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="pmax16">输入输出:最大端点</param>
        /// <param name="pmin16">输入输出:最小端点</param>
        /// <param name="mask">当前 2bit 索引掩码</param>
        /// <returns>true:端点发生变化</returns>
        bool    refineBlockSSE2(const uint8* block,uint16* pmax16,uint16* pmin16,uint32 mask)
        {
            static  const   int     w1Tab[4]    =   { 3,0,2,1 };
            static  const   int     prods[4]    =   { 0x090000,0x000900,0x040102,0x010402 };

            const   uint16  oldMin  =   *pmin16;
            const   uint16  oldMax  =   *pmax16;
            uint16          min16;
            uint16          max16;
            uint32          cm      =   mask;

            if ((mask ^ (mask << 2)) < 4)
            {
                /// 单色索引:全部像素权重相同,用 _mm_sad_epu8 一次求各通道和
                alignas(16) uint8   ch[16];
                int     sum[3];
                for (int c = 0; c < 3; ++c)
                {
                    extractChannel(block,c,ch);
                    sum[c]  =   hsumU8(_mm_load_si128(reinterpret_cast<const __m128i*>(ch)));
                }
                const   int     r   =   (sum[0] + 8) >> 4;
                const   int     g   =   (sum[1] + 8) >> 4;
                const   int     b   =   (sum[2] + 8) >> 4;
                max16   =   uint16((OMATCH5[r][0] << 11) | (OMATCH6[g][0] << 5) | OMATCH5[b][0]);
                min16   =   uint16((OMATCH5[r][1] << 11) | (OMATCH6[g][1] << 5) | OMATCH5[b][1]);
            }
            else
            {
                int     akku    =   0;
                int     At1_r   =   0;
                int     At1_g   =   0;
                int     At1_b   =   0;
                int     At2_r   =   0;
                int     At2_g   =   0;
                int     At2_b   =   0;
                for (int i = 0; i < 16; ++i, cm >>= 2)
                {
                    const   int     step    =   int(cm & 3);
                    const   int     w1      =   w1Tab[step];
                    const   int     r       =   block[i * 4 + 0];
                    const   int     g       =   block[i * 4 + 1];
                    const   int     b       =   block[i * 4 + 2];
                    akku    +=  prods[step];
                    At1_r   +=  w1 * r;
                    At1_g   +=  w1 * g;
                    At1_b   +=  w1 * b;
                    At2_r   +=  r;
                    At2_g   +=  g;
                    At2_b   +=  b;
                }
                At2_r   =   3 * At2_r - At1_r;
                At2_g   =   3 * At2_g - At1_g;
                At2_b   =   3 * At2_b - At1_b;

                const   int     xx  =   akku >> 16;
                const   int     yy  =   (akku >> 8) & 0xFF;
                const   int     xy  =   (akku >> 0) & 0xFF;

                const   float   f   =   3.0f / 255.0f / float(xx * yy - xy * xy);

                max16   =   uint16(quantize5((At1_r * yy - At2_r * xy) * f) << 11);
                max16   |=  uint16(quantize6((At1_g * yy - At2_g * xy) * f) << 5);
                max16   |=  uint16(quantize5((At1_b * yy - At2_b * xy) * f) << 0);

                min16   =   uint16(quantize5((At2_r * xx - At1_r * xy) * f) << 11);
                min16   |=  uint16(quantize6((At2_g * xx - At1_g * xy) * f) << 5);
                min16   |=  uint16(quantize5((At2_b * xx - At1_b * xy) * f) << 0);
            }

            *pmin16 =   min16;
            *pmax16 =   max16;
            return  oldMin != min16 || oldMax != max16;
        }

        /// <summary>
        /// SSE2 版颜色块编码:端点优化 → 索引匹配 → 细化
        /// </summary>
        /// <param name="dest">输出 8 字节颜色块</param>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="quality">质量参数,&gt;=160 时细化两轮</param>
        void    compressColorBlockSSE2(uint8* dest,const uint8* block,int quality)
        {
            const   int     refineCount =   (quality >= 160) ? 2 : 1;

            bool            constant    =   true;
            for (int i = 1; i < 16; ++i)
            {
                if (std::memcmp(block + i * 4,block,4) != 0)
                {
                    constant    =   false;
                    break;
                }
            }

            uint8           color[16];
            uint16          max16;
            uint16          min16;
            uint32          mask;
            if (constant)
            {
                const   int     r   =   block[0];
                const   int     g   =   block[1];
                const   int     b   =   block[2];
                mask    =   0xAAAAAAAAu;
                max16   =   uint16((OMATCH5[r][0] << 11) | (OMATCH6[g][0] << 5) | OMATCH5[b][0]);
                min16   =   uint16((OMATCH5[r][1] << 11) | (OMATCH6[g][1] << 5) | OMATCH5[b][1]);
            }
            else
            {
                optimizeColorsBlockSSE2(block,&max16,&min16);
                if (max16 != min16)
                {
                    evalColors(color,max16,min16);
                    mask    =   matchColorsBlockSSE2(block,color);
                }
                else
                {
                    mask    =   0;
                }

                for (int i = 0; i < refineCount; ++i)
                {
                    const   uint32  lastMask    =   mask;
                    if (refineBlockSSE2(block,&max16,&min16,mask))
                    {
                        if (max16 != min16)
                        {
                            evalColors(color,max16,min16);
                            mask    =   matchColorsBlockSSE2(block,color);
                        }
                        else
                        {
                            mask    =   0;
                            break;
                        }
                    }
                    if (mask == lastMask)
                        break;
                }
            }

            if (max16 < min16)
            {
                const   uint16  t   =   min16;
                min16   =   max16;
                max16   =   t;
                mask    ^=  0x55555555u;
            }

            dest[0] =   uint8(max16);
            dest[1] =   uint8(max16 >> 8);
            dest[2] =   uint8(min16);
            dest[3] =   uint8(min16 >> 8);
            dest[4] =   uint8(mask);
            dest[5] =   uint8(mask >> 8);
            dest[6] =   uint8(mask >> 16);
            dest[7] =   uint8(mask >> 24);
        }

        /// <summary>
        /// 批量抽取 4 个相邻块的同一通道值(向量化解交错)
        /// </summary>
        /// <param name="out">输出 4×16 字节(16 字节对齐)</param>
        /// <param name="src">首块首行首像素地址</param>
        /// <param name="imgStride">图像行字节数(width*4)</param>
        template<int SHIFT>
        inline  void    gatherQuadChannelSSE2(uint8* out,const uint8* src,uint32 imgStride)
        {
            const   __m128i mask    =   _mm_set1_epi32(0xFF);
            for (int b = 0; b < 4; ++b)
            {
                const   uint8*  p   =   src + size_t(b) * 16;
                __m128i r0  =   _mm_and_si128(_mm_srli_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p)),SHIFT),mask);
                __m128i r1  =   _mm_and_si128(_mm_srli_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p + imgStride)),SHIFT),mask);
                __m128i r2  =   _mm_and_si128(_mm_srli_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p + size_t(imgStride) * 2)),SHIFT),mask);
                __m128i r3  =   _mm_and_si128(_mm_srli_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p + size_t(imgStride) * 3)),SHIFT),mask);
                const   __m128i v   =   _mm_packus_epi16(_mm_packs_epi32(r0,r1),_mm_packs_epi32(r2,r3));
                _mm_store_si128(reinterpret_cast<__m128i*>(out + b * 16),v);
            }
        }

        /// <summary>
        /// SSE2 版 BC2 显式 4bit alpha 打包(与标量版同序)
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="out">输出块首地址</param>
        void    packBC2AlphaSSE2(const uint8* block,uint8* out)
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
        /// 16 个 alpha 字节 → 8 字节 4bit 打包(奇数像素进高半字节)
        /// </summary>
        /// <param name="out">输出 8 字节</param>
        /// <param name="a">16 个 alpha 值</param>
        inline  void    packAlphaNibblesSSE2(uint8* out,const __m128i a)
        {
            const   __m128i zero    =   _mm_setzero_si128();
            const   __m128i k8      =   _mm_set1_epi16(8);
            /// 17 的定点倒数:(x+8)*3856>>16 == (x+8)/17(x ≤ 263 时精确)
            const   __m128i kInv17  =   _mm_set1_epi16(3856);
            const   __m128i kF      =   _mm_set1_epi16(0xF);
            __m128i         lo      =   _mm_mulhi_epu16(_mm_add_epi16(_mm_unpacklo_epi8(a,zero),k8),kInv17);
            __m128i         hi      =   _mm_mulhi_epu16(_mm_add_epi16(_mm_unpackhi_epi8(a,zero),k8),kInv17);
            lo  =   _mm_and_si128(lo,kF);
            hi  =   _mm_and_si128(hi,kF);

            /// 相邻两个索引合成一个字节:低像素在低半字节
            const   __m128i w       =   _mm_set1_epi32(0x00100001);
            const   __m128i b       =   _mm_packs_epi32(_mm_madd_epi16(lo,w),_mm_madd_epi16(hi,w));
            _mm_storel_epi64(reinterpret_cast<__m128i*>(out),_mm_packus_epi16(b,b));
        }

        /// <summary>
        /// SSE2 版按掩码取值(掩码为 0 或全 1)
        /// </summary>
        /// <param name="mask">选择掩码</param>
        /// <param name="a">掩码为 1 时取的值</param>
        /// <param name="b">掩码为 0 时取的值</param>
        /// <returns>选择结果</returns>
        inline  __m128i selectMask(const __m128i mask,const __m128i a,const __m128i b)
        {
            return  _mm_or_si128(_mm_and_si128(mask,a),_mm_andnot_si128(mask,b));
        }

        /// <summary>
        /// SSE2 版块内第 i 个像素(RGBA8)的地址:i = 行*4 + 列
        /// </summary>
        /// <param name="base">块首像素地址</param>
        /// <param name="imgStride">图像行字节数</param>
        /// <param name="i">像素序号 0~15</param>
        /// <returns>像素地址</returns>
        inline  const   uint8*  lanePixel(const uint8* base,uint32 imgStride,int i)
        {
            return  base + size_t(i >> 2) * imgStride + size_t(i & 3) * 4;
        }

        /// <summary>
        /// SSE2 版 BC2 4 块编码(lane = 块):4x4 转置后,统计/协方差/端点投影/
        /// 索引匹配/最小二乘细化全部 4 块并行,水平归约与查表按 lane 标量完成
        /// </summary>
        /// <param name="dest">首块输出地址(BC2 块:8 字节 alpha + 8 字节颜色)</param>
        /// <param name="dstStride">块间输出字节步长(16)</param>
        /// <param name="src">首块首行首像素地址</param>
        /// <param name="imgStride">图像行字节数(width*4)</param>
        /// <param name="quality">质量参数,&gt;=160 时细化两轮</param>
        void    compressBC2QuadSSE2(uint8* dest,size_t dstStride,const uint8* src,uint32 imgStride,int quality)
        {
            const   int     refineCount =   (quality >= 160) ? 2 : 1;
            const   __m128i zero    =   _mm_setzero_si128();
            const   __m128i kAll    =   _mm_set1_epi32(-1);
            const   __m128i kFF00FF =   _mm_set1_epi32(0x00FF00FF);
            const   __m128i kFFFF   =   _mm_set1_epi32(0x0000FFFF);
            const   __m128i k00FF   =   _mm_set1_epi32(0x000000FF);
            const   __m128i k1      =   _mm_set1_epi32(1);
            const   __m128i k2      =   _mm_set1_epi32(2);
            const   __m128i k3      =   _mm_set1_epi32(3);

            /// 1) 批量取 4 个相邻块并做 4x4 转置:px[i] 的 4 个 lane 对应第 i 个像素
            __m128i         px[16];
            for (int r = 0; r < 4; ++r)
            {
                const   uint8*  p   =   src + size_t(r) * imgStride;
                const   __m128i b0  =   _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
                const   __m128i b1  =   _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + 16));
                const   __m128i b2  =   _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + 32));
                const   __m128i b3  =   _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + 48));
                const   __m128i t0  =   _mm_unpacklo_epi32(b0,b1);
                const   __m128i t1  =   _mm_unpackhi_epi32(b0,b1);
                const   __m128i t2  =   _mm_unpacklo_epi32(b2,b3);
                const   __m128i t3  =   _mm_unpackhi_epi32(b2,b3);
                px[r * 4 + 0]   =   _mm_unpacklo_epi64(t0,t2);
                px[r * 4 + 1]   =   _mm_unpackhi_epi64(t0,t2);
                px[r * 4 + 2]   =   _mm_unpacklo_epi64(t1,t3);
                px[r * 4 + 3]   =   _mm_unpackhi_epi64(t1,t3);
            }

            /// 2) 单色块判定(按 32bit 整像素比较)、通道和与通道极值
            __m128i         constMask   =   kAll;
            __m128i         minB        =   px[0];
            __m128i         maxB        =   px[0];
            const   __m128i kOne        =   _mm_set1_epi32(0x00000001);
            const   __m128i kOneB       =   _mm_set1_epi32(0x00010000);
            __m128i         sumR        =   _mm_madd_epi16(_mm_and_si128(px[0],kFF00FF),kOne);
            __m128i         sumB        =   _mm_madd_epi16(_mm_and_si128(px[0],kFF00FF),kOneB);
            __m128i         sumG        =   _mm_madd_epi16(_mm_and_si128(_mm_srli_epi32(px[0],8),k00FF),kOne);
            for (int i = 1; i < 16; ++i)
            {
                constMask   =   _mm_and_si128(constMask,_mm_cmpeq_epi32(px[i],px[0]));
                minB        =   _mm_min_epu8(minB,px[i]);
                maxB        =   _mm_max_epu8(maxB,px[i]);
                const   __m128i rb  =   _mm_and_si128(px[i],kFF00FF);
                const   __m128i g   =   _mm_and_si128(_mm_srli_epi32(px[i],8),k00FF);
                sumR        =   _mm_add_epi32(sumR,_mm_madd_epi16(rb,kOne));
                sumB        =   _mm_add_epi32(sumB,_mm_madd_epi16(rb,kOneB));
                sumG        =   _mm_add_epi32(sumG,_mm_madd_epi16(g,kOne));
            }

            const   __m128i k8      =   _mm_set1_epi32(8);
            const   __m128i muR     =   _mm_srli_epi32(_mm_add_epi32(sumR,k8),4);
            const   __m128i muG     =   _mm_srli_epi32(_mm_add_epi32(sumG,k8),4);
            const   __m128i muB     =   _mm_srli_epi32(_mm_add_epi32(sumB,k8),4);

            /// 3) 3x3 协方差(去均值后的整数累加,与标量版同值)
            const   __m128i muRB    =   _mm_or_si128(muR,_mm_slli_epi32(muB,16));
            __m128i         cov[6];
            for (int i = 0; i < 6; ++i)
                cov[i]  =   zero;
            for (int i = 0; i < 16; ++i)
            {
                const   __m128i drb =   _mm_sub_epi16(_mm_and_si128(px[i],kFF00FF),muRB);
                const   __m128i dg  =   _mm_sub_epi16(_mm_and_si128(_mm_srli_epi32(px[i],8),k00FF),muG);
                const   __m128i dr  =   _mm_and_si128(drb,kFFFF);
                const   __m128i db  =   _mm_srli_epi32(drb,16);
                cov[0]  =   _mm_add_epi32(cov[0],_mm_madd_epi16(drb,dr));
                cov[1]  =   _mm_add_epi32(cov[1],_mm_madd_epi16(drb,dg));
                cov[2]  =   _mm_add_epi32(cov[2],_mm_madd_epi16(drb,db));
                cov[3]  =   _mm_add_epi32(cov[3],_mm_madd_epi16(dg,dg));
                cov[4]  =   _mm_add_epi32(cov[4],_mm_madd_epi16(dg,db));
                cov[5]  =   _mm_add_epi32(cov[5],_mm_madd_epi16(db,db));
            }

            /// 4) 幂迭代求主轴(浮点表达式与标量版同序,不做重排)
            __m128          cf[6];
            for (int i = 0; i < 6; ++i)
                cf[i]   =   _mm_div_ps(_mm_cvtepi32_ps(cov[i]),_mm_set1_ps(255.0f));

            __m128          vfr     =   _mm_cvtepi32_ps(_mm_sub_epi32(
                                            _mm_and_si128(maxB,k00FF),_mm_and_si128(minB,k00FF)));
            __m128          vfg     =   _mm_cvtepi32_ps(_mm_sub_epi32(
                                            _mm_and_si128(_mm_srli_epi32(maxB,8),k00FF),
                                            _mm_and_si128(_mm_srli_epi32(minB,8),k00FF)));
            __m128          vfb     =   _mm_cvtepi32_ps(_mm_sub_epi32(
                                            _mm_and_si128(_mm_srli_epi32(maxB,16),k00FF),
                                            _mm_and_si128(_mm_srli_epi32(minB,16),k00FF)));
            for (int iter = 0; iter < 4; ++iter)
            {
                const   __m128  r   =   _mm_add_ps(_mm_add_ps(_mm_mul_ps(vfr,cf[0]),_mm_mul_ps(vfg,cf[1])),
                                                   _mm_mul_ps(vfb,cf[2]));
                const   __m128  g   =   _mm_add_ps(_mm_add_ps(_mm_mul_ps(vfr,cf[1]),_mm_mul_ps(vfg,cf[3])),
                                                   _mm_mul_ps(vfb,cf[4]));
                const   __m128  b   =   _mm_add_ps(_mm_add_ps(_mm_mul_ps(vfr,cf[2]),_mm_mul_ps(vfg,cf[4])),
                                                   _mm_mul_ps(vfb,cf[5]));
                vfr =   r;
                vfg =   g;
                vfb =   b;
            }

            /// 主轴长度与缩放必须按 lane 标量计算(标量版用 double 除法与截断)
            alignas(16) float   fvfr[4];
            alignas(16) float   fvfg[4];
            alignas(16) float   fvfb[4];
            _mm_store_ps(fvfr,vfr);
            _mm_store_ps(fvfg,vfg);
            _mm_store_ps(fvfb,vfb);

            int             dirR[4];
            int             dirG[4];
            int             dirB[4];
            for (int j = 0; j < 4; ++j)
            {
                double  magn    =   std::fabs(fvfr[j]);
                if (std::fabs(fvfg[j]) > magn)  magn    =   std::fabs(fvfg[j]);
                if (std::fabs(fvfb[j]) > magn)  magn    =   std::fabs(fvfb[j]);
                if (magn < 4.0f)
                {
                    dirR[j] =   299;
                    dirG[j] =   587;
                    dirB[j] =   114;
                }
                else
                {
                    magn    =   512.0 / magn;
                    dirR[j] =   int(fvfr[j] * magn);
                    dirG[j] =   int(fvfg[j] * magn);
                    dirB[j] =   int(fvfb[j] * magn);
                }
            }

            /// 5) 沿主轴投影取最远两点(4 块并行,同值保留首次出现)
            alignas(16) int     tDirRB[4];
            alignas(16) int     tDirG[4];
            for (int j = 0; j < 4; ++j)
            {
                tDirRB[j]   =   int(uint32(uint16(dirR[j])) | (uint32(uint16(dirB[j])) << 16));
                tDirG[j]    =   int(uint32(uint16(dirG[j])));
            }
            const   __m128i kRB     =   _mm_load_si128(reinterpret_cast<const __m128i*>(tDirRB));
            const   __m128i kG      =   _mm_load_si128(reinterpret_cast<const __m128i*>(tDirG));

            __m128i         mind    =   _mm_add_epi32(_mm_madd_epi16(_mm_and_si128(px[0],kFF00FF),kRB),
                                                      _mm_madd_epi16(_mm_and_si128(_mm_srli_epi32(px[0],8),k00FF),kG));
            __m128i         maxd    =   mind;
            __m128i         viMin   =   zero;
            __m128i         viMax   =   zero;
            for (int i = 1; i < 16; ++i)
            {
                const   __m128i d   =   _mm_add_epi32(_mm_madd_epi16(_mm_and_si128(px[i],kFF00FF),kRB),
                                                      _mm_madd_epi16(_mm_and_si128(_mm_srli_epi32(px[i],8),k00FF),kG));
                __m128i         m   =   _mm_cmpgt_epi32(mind,d);
                mind    =   selectMask(m,d,mind);
                viMin   =   selectMask(m,_mm_set1_epi32(i),viMin);
                m       =   _mm_cmpgt_epi32(d,maxd);
                maxd    =   selectMask(m,d,maxd);
                viMax   =   selectMask(m,_mm_set1_epi32(i),viMax);
            }

            alignas(16) int     tMinIdx[4];
            alignas(16) int     tMaxIdx[4];
            alignas(16) int     tConst[4];
            _mm_store_si128(reinterpret_cast<__m128i*>(tMinIdx),viMin);
            _mm_store_si128(reinterpret_cast<__m128i*>(tMaxIdx),viMax);
            _mm_store_si128(reinterpret_cast<__m128i*>(tConst),constMask);

            /// 6) 每 lane 取端点:单色块走 OMATCH 表,其余取极值像素的 565 编码
            alignas(16) int     maxArr[4];
            alignas(16) int     minArr[4];
            alignas(16) int     maskArr[4];
            for (int j = 0; j < 4; ++j)
            {
                const   uint8*  base    =   src + size_t(j) * 16;
                if (tConst[j] != 0)
                {
                    const   int     r   =   base[0];
                    const   int     g   =   base[1];
                    const   int     b   =   base[2];
                    maskArr[j]  =   int(0xAAAAAAAAu);
                    maxArr[j]   =   int((OMATCH5[r][0] << 11) | (OMATCH6[g][0] << 5) | OMATCH5[b][0]);
                    minArr[j]   =   int((OMATCH5[r][1] << 11) | (OMATCH6[g][1] << 5) | OMATCH5[b][1]);
                }
                else
                {
                    const   uint8*  mxp =   lanePixel(base,imgStride,tMaxIdx[j]);
                    const   uint8*  mnp =   lanePixel(base,imgStride,tMinIdx[j]);
                    maskArr[j]  =   0;
                    maxArr[j]   =   int(as16Bit(mxp[0],mxp[1],mxp[2]));
                    minArr[j]   =   int(as16Bit(mnp[0],mnp[1],mnp[2]));
                }
            }

            __m128i         vMax    =   _mm_load_si128(reinterpret_cast<const __m128i*>(maxArr));
            __m128i         vMin    =   _mm_load_si128(reinterpret_cast<const __m128i*>(minArr));
            __m128i         vMask   =   _mm_load_si128(reinterpret_cast<const __m128i*>(maskArr));

            /// 7) 由 565 端点展开 4 色调色板,得到索引匹配所需的每 lane 常量
            const   __m128i k1v     =   _mm_set1_epi32(1);
            const   __m128i k2v     =   _mm_set1_epi32(2);
            const   __m128i k3v     =   _mm_set1_epi32(3);
            __m128i         cRB;
            __m128i         cG;
            __m128i         cC0;
            __m128i         cHalf;
            __m128i         cC3;
            auto    buildPalette    =   [&](const int* maxL,const int* minL)
            {
                alignas(16) int16   dirRB[8];
                alignas(16) int16   dirGv[8];
                alignas(16) int     c0L[4];
                alignas(16) int     hL[4];
                alignas(16) int     c3L[4];
                for (int j = 0; j < 4; ++j)
                {
                    uint8   color[16]   =   { 0 };
                    evalColors(color,uint16(maxL[j]),uint16(minL[j]));
                    const   int     dr  =   int(color[0]) - int(color[4]);
                    const   int     dg  =   int(color[1]) - int(color[5]);
                    const   int     db  =   int(color[2]) - int(color[6]);
                    dirRB[j * 2 + 0]    =   int16(dr);
                    dirRB[j * 2 + 1]    =   int16(db);
                    dirGv[j * 2 + 0]    =   int16(dg);
                    dirGv[j * 2 + 1]    =   0;
                    int     stops[4];
                    for (int q = 0; q < 4; ++q)
                        stops[q]    =   int(color[q * 4 + 0]) * dr + int(color[q * 4 + 1]) * dg + int(color[q * 4 + 2]) * db;
                    c0L[j]  =   stops[1] + stops[3];
                    hL[j]   =   stops[3] + stops[2];
                    c3L[j]  =   stops[2] + stops[0];
                }
                cRB     =   _mm_load_si128(reinterpret_cast<const __m128i*>(dirRB));
                cG      =   _mm_load_si128(reinterpret_cast<const __m128i*>(dirGv));
                cC0     =   _mm_load_si128(reinterpret_cast<const __m128i*>(c0L));
                cHalf   =   _mm_load_si128(reinterpret_cast<const __m128i*>(hL));
                cC3     =   _mm_load_si128(reinterpret_cast<const __m128i*>(c3L));
            };

            /// 8) 4 块并行索引匹配(与标量同序:像素 15 先入最低位)
            auto    matchLanes      =   [&]() -> __m128i
            {
                __m128i acc =   zero;
                for (int i = 15; i >= 0; --i)
                {
                    const   __m128i d   =   _mm_slli_epi32(
                        _mm_add_epi32(_mm_madd_epi16(_mm_and_si128(px[i],kFF00FF),cRB),
                                      _mm_madd_epi16(_mm_and_si128(_mm_srli_epi32(px[i],8),k00FF),cG)),1);
                    const   __m128i mH  =   _mm_cmpgt_epi32(cHalf,d);
                    const   __m128i mA  =   _mm_cmpgt_epi32(cC0,d);
                    const   __m128i mB  =   _mm_cmpgt_epi32(cC3,d);
                    const   __m128i v1  =   _mm_and_si128(_mm_and_si128(mH,mA),k1v);
                    const   __m128i v3  =   _mm_and_si128(_mm_andnot_si128(mA,mH),k3v);
                    const   __m128i v2  =   _mm_and_si128(_mm_andnot_si128(mH,mB),k2v);
                    acc =   _mm_or_si128(_mm_slli_epi32(acc,2),
                                         _mm_or_si128(_mm_or_si128(v1,v3),v2));
                }
                return  acc;
            };

            buildPalette(maxArr,minArr);
            const   __m128i sameEnds0   =   _mm_cmpeq_epi32(vMax,vMin);
            vMask   =   selectMask(_mm_andnot_si128(sameEnds0,kAll),matchLanes(),zero);
            vMask   =   selectMask(constMask,_mm_set1_epi32(int(0xAAAAAAAAu)),vMask);

            /// 9) 最小二乘细化(refineCount 轮,per-lane 掩码模拟全部提前退出)
            alignas(16) int     tSumR[4];
            alignas(16) int     tSumG[4];
            alignas(16) int     tSumB[4];
            _mm_store_si128(reinterpret_cast<__m128i*>(tSumR),sumR);
            _mm_store_si128(reinterpret_cast<__m128i*>(tSumG),sumG);
            _mm_store_si128(reinterpret_cast<__m128i*>(tSumB),sumB);

            __m128i         alive   =   _mm_andnot_si128(constMask,kAll);
            for (int round = 0; round < refineCount; ++round)
            {
                const   __m128i lastMask    =   vMask;
                __m128i         at1r        =   zero;
                __m128i         at1g        =   zero;
                __m128i         at1b        =   zero;
                __m128i         akku        =   zero;
                __m128i         cm          =   vMask;
                for (int i = 0; i < 16; ++i)
                {
                    const   __m128i step    =   _mm_and_si128(cm,k3);
                    cm  =   _mm_srli_epi32(cm,2);
                    /// 4 路查表 w1Tab/prods:高 8bit 存 w1,低 24bit 存法方程系数
                    const   __m128i e0      =   _mm_cmpeq_epi32(step,zero);
                    const   __m128i e1      =   _mm_cmpeq_epi32(step,k1);
                    const   __m128i e2      =   _mm_cmpeq_epi32(step,k2);
                    const   __m128i e3      =   _mm_andnot_si128(_mm_or_si128(e0,_mm_or_si128(e1,e2)),kAll);
                    const   __m128i pv      =   _mm_or_si128(
                        _mm_or_si128(_mm_and_si128(e0,_mm_set1_epi32(int(0x03090000u))),
                                     _mm_and_si128(e1,_mm_set1_epi32(int(0x00000900u)))),
                        _mm_or_si128(_mm_and_si128(e2,_mm_set1_epi32(int(0x02040102u))),
                                     _mm_and_si128(e3,_mm_set1_epi32(int(0x01010402u)))));
                    akku    =   _mm_add_epi32(akku,_mm_and_si128(pv,_mm_set1_epi32(0x00FFFFFF)));
                    const   __m128i w1      =   _mm_srli_epi32(pv,24);
                    const   __m128i rb      =   _mm_and_si128(px[i],kFF00FF);
                    const   __m128i g       =   _mm_and_si128(_mm_srli_epi32(px[i],8),k00FF);
                    at1r    =   _mm_add_epi32(at1r,_mm_madd_epi16(rb,w1));
                    at1b    =   _mm_add_epi32(at1b,_mm_madd_epi16(rb,_mm_slli_epi32(w1,16)));
                    at1g    =   _mm_add_epi32(at1g,_mm_madd_epi16(g,w1));
                }

                alignas(16) int     tAt1r[4];
                alignas(16) int     tAt1g[4];
                alignas(16) int     tAt1b[4];
                alignas(16) int     tAkku[4];
                alignas(16) int     tMask[4];
                _mm_store_si128(reinterpret_cast<__m128i*>(tAt1r),at1r);
                _mm_store_si128(reinterpret_cast<__m128i*>(tAt1g),at1g);
                _mm_store_si128(reinterpret_cast<__m128i*>(tAt1b),at1b);
                _mm_store_si128(reinterpret_cast<__m128i*>(tAkku),akku);
                _mm_store_si128(reinterpret_cast<__m128i*>(tMask),vMask);

                alignas(16) int     nMax[4];
                alignas(16) int     nMin[4];
                for (int j = 0; j < 4; ++j)
                {
                    const   uint32  mk      =   uint32(tMask[j]);
                    uint16          nmax;
                    uint16          nmin;
                    if ((mk ^ (mk << 2)) < 4)
                    {
                        /// 所有索引相同:法方程奇异,改用均值色的最优单色端点
                        const   int     r   =   (tSumR[j] + 8) >> 4;
                        const   int     g   =   (tSumG[j] + 8) >> 4;
                        const   int     b   =   (tSumB[j] + 8) >> 4;
                        nmax    =   uint16((OMATCH5[r][0] << 11) | (OMATCH6[g][0] << 5) | OMATCH5[b][0]);
                        nmin    =   uint16((OMATCH5[r][1] << 11) | (OMATCH6[g][1] << 5) | OMATCH5[b][1]);
                    }
                    else
                    {
                        const   int     at2r    =   3 * tSumR[j] - tAt1r[j];
                        const   int     at2g    =   3 * tSumG[j] - tAt1g[j];
                        const   int     at2b    =   3 * tSumB[j] - tAt1b[j];
                        const   int     ak      =   tAkku[j];
                        const   int     xx      =   ak >> 16;
                        const   int     yy      =   (ak >> 8) & 0xFF;
                        const   int     xy      =   ak & 0xFF;
                        const   float   f       =   3.0f / 255.0f / float(xx * yy - xy * xy);

                        nmax    =   uint16(quantize5((tAt1r[j] * yy - at2r * xy) * f) << 11);
                        nmax    |=  uint16(quantize6((tAt1g[j] * yy - at2g * xy) * f) << 5);
                        nmax    |=  uint16(quantize5((tAt1b[j] * yy - at2b * xy) * f) << 0);

                        nmin    =   uint16(quantize5((at2r * xx - tAt1r[j] * xy) * f) << 11);
                        nmin    |=  uint16(quantize6((at2g * xx - tAt1g[j] * xy) * f) << 5);
                        nmin    |=  uint16(quantize5((at2b * xx - tAt1b[j] * xy) * f) << 0);
                    }
                    nMax[j] =   int(nmax);
                    nMin[j] =   int(nmin);
                }

                const   __m128i vNewMax =   _mm_load_si128(reinterpret_cast<const __m128i*>(nMax));
                const   __m128i vNewMin =   _mm_load_si128(reinterpret_cast<const __m128i*>(nMin));
                const   __m128i sameMax =   _mm_cmpeq_epi32(vNewMax,vMax);
                const   __m128i sameMin =   _mm_cmpeq_epi32(vNewMin,vMin);
                const   __m128i changed =   _mm_andnot_si128(_mm_and_si128(sameMax,sameMin),kAll);
                const   __m128i act     =   _mm_and_si128(alive,changed);
                if (_mm_movemask_epi8(act) == 0)
                {
                    alive   =   zero;
                    break;
                }

                /// 端点变化:用新端点重新展开调色板并匹配(只更新仍然存活的 lane)
                buildPalette(nMax,nMin);
                const   __m128i vNewMatch   =   matchLanes();
                const   __m128i sameEnds    =   _mm_cmpeq_epi32(vNewMax,vNewMin);
                const   __m128i updMatch    =   _mm_andnot_si128(sameEnds,act);
                const   __m128i updZero     =   _mm_and_si128(sameEnds,act);
                vMask   =   selectMask(updMatch,vNewMatch,selectMask(updZero,zero,vMask));
                vMax    =   selectMask(act,vNewMax,vMax);
                vMin    =   selectMask(act,vNewMin,vMin);
                alive   =   _mm_and_si128(act,_mm_andnot_si128(
                              _mm_or_si128(sameEnds,_mm_cmpeq_epi32(vNewMatch,lastMask)),kAll));
            }

            /// 10) 端点序修正(端点 0 必须不小于端点 1)与颜色块输出
            const   __m128i lt      =   _mm_cmpgt_epi32(vMin,vMax);
            const   __m128i oldMax  =   vMax;
            vMax    =   selectMask(lt,vMin,vMax);
            vMin    =   selectMask(lt,oldMax,vMin);
            vMask   =   _mm_xor_si128(vMask,_mm_and_si128(lt,_mm_set1_epi32(int(0x55555555u))));

            alignas(16) int     tOutMax[4];
            alignas(16) int     tOutMin[4];
            alignas(16) int     tOutMask[4];
            _mm_store_si128(reinterpret_cast<__m128i*>(tOutMax),vMax);
            _mm_store_si128(reinterpret_cast<__m128i*>(tOutMin),vMin);
            _mm_store_si128(reinterpret_cast<__m128i*>(tOutMask),vMask);
            for (int j = 0; j < 4; ++j)
            {
                uint8*  d   =   dest + dstStride * size_t(j) + 8;
                d[0]    =   uint8(tOutMax[j]);
                d[1]    =   uint8(tOutMax[j] >> 8);
                d[2]    =   uint8(tOutMin[j]);
                d[3]    =   uint8(tOutMin[j] >> 8);
                const   uint32  mk  =   uint32(tOutMask[j]);
                d[4]    =   uint8(mk);
                d[5]    =   uint8(mk >> 8);
                d[6]    =   uint8(mk >> 16);
                d[7]    =   uint8(mk >> 24);
            }

            /// 11) BC2 显式 4bit alpha:批量抽取 alpha 通道,按 17 量化并打包
            alignas(16) uint8   alpha[64];
            gatherQuadChannelSSE2<24>(alpha,src,imgStride);
            for (int j = 0; j < 4; ++j)
                packAlphaNibblesSSE2(dest + dstStride * size_t(j),
                                     _mm_load_si128(reinterpret_cast<const __m128i*>(alpha + j * 16)));
        }

        /// <summary>
        /// SSE2 版取出整幅块对齐图像中的 4x4 块(4 行 16 字节)
        /// </summary>
        /// <param name="rgba">块对齐 RGBA8 紧凑图像</param>
        /// <param name="width">图像宽度(4 的倍数)</param>
        /// <param name="bx">块列索引</param>
        /// <param name="by">块行索引</param>
        /// <param name="block">输出 64 字节块</param>
        void    gatherBlockSSE2(const uint8* rgba,uint32 width,uint32 bx,uint32 by,uint8* block)
        {
            const   uint8*  src =   rgba + size_t(by * 4) * width * 4 + size_t(bx) * 16;
            for (int y = 0; y < 4; ++y)
                _mm_store_si128(reinterpret_cast<__m128i*>(block + y * 16),
                                _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + size_t(y) * width * 4)));
        }

        /// <summary>
        /// SSE2 版单块编码:布局为 [8B 显式 4bit alpha][8B 颜色块]
        /// </summary>
        /// <param name="block">4x4 RGBA8 块(64 字节)</param>
        /// <param name="out">目标块缓冲(16 字节)</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        void    compressSingleBlockBC2SSE2(const uint8* block,uint8* out,int quality)
        {
            compressColorBlockSSE2(out + 8,block,quality);
            packBC2AlphaSSE2(block,out);
        }

        /// <summary>
        /// SSE2 版整图编码:BC2 颜色块按 4 块一组做 lane 并行,
        /// 行内不足一个 quad 的尾块回退单块编码
        /// </summary>
        /// <param name="rgba">块对齐 RGBA8 紧凑图像(行距 width*4)</param>
        /// <param name="width">图像宽度(像素,4 的倍数)</param>
        /// <param name="height">图像高度(像素,4 的倍数)</param>
        /// <param name="out">目标块缓冲(每块 16 字节)</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        void    compressImageBC2SSE2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
        {
            const   uint32      bw      =   width / 4;
            const   uint32      bh      =   height / 4;
            const   uint32      blkByte =   FEBc2::BLOCK_BYTES;
            const   uint32      rowBytes    =   width * 4;

            alignas(16) uint8   block[64];
            for (uint32 by = 0; by < bh; ++by)
            {
                const   uint8*  row =   rgba + size_t(by * 4) * rowBytes;
                uint32          bx  =   0;
                for (; bx + 4 <= bw; bx += 4)
                {
                    compressBC2QuadSSE2(out + (size_t(by) * bw + bx) * blkByte,blkByte,
                                        row + size_t(bx) * 16,rowBytes,quality);
                }
                for (; bx < bw; ++bx)
                {
                    gatherBlockSSE2(rgba,width,bx,by,block);
                    compressSingleBlockBC2SSE2(block,out + (size_t(by) * bw + bx) * blkByte,quality);
                }
            }
        }
#endif

        /// <summary>
        /// 把请求的后端解析为当前平台/CPU 真实可用的后端
        /// </summary>
        /// <param name="backend">请求的后端(可为 AUTO 或不可用后端)</param>
        /// <returns>实际执行的后端(不会返回 BACKEND_AUTO)</returns>
        FEBc2::EBackend     resolveBackend(FEBc2::EBackend backend)
        {
            if (backend == FEBc2::BACKEND_SCALAR || backend == FEBc2::BACKEND_SSE2 || backend == FEBc2::BACKEND_AVX2)
            {
                if (FEBc2::isBackendAvailable(backend))
                    return  backend;
            }
            return  FEBc2::bestBackend();
        }

        /// <summary>
        /// 用已解析出的后端编码块对齐(宽高均为 4 的倍数)的 RGBA8 图
        /// </summary>
        /// <param name="backend">已解析出的实际后端(不会为 BACKEND_AUTO)</param>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素,4 的倍数)</param>
        /// <param name="height">源图高度(像素,4 的倍数)</param>
        /// <param name="out">目标块缓冲(每块 16 字节)</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        void    encodeAligned(FEBc2::EBackend backend,const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
        {
            switch (backend)
            {
            case    FEBc2::BACKEND_SSE2:
#if defined(FEBC2_SSE2_AVAILABLE)
                compressImageBC2SSE2(rgba,width,height,out,quality);
#else
                compressImageBC2(rgba,width,height,out,quality);
#endif
                break;
            case    FEBc2::BACKEND_AVX2:
#if defined(FEBC2_AVX2_AVAILABLE)
                compressImageBC2AVX2(rgba,width,height,out,quality);
#else
                compressImageBC2(rgba,width,height,out,quality);
#endif
                break;
            default:
                compressImageBC2(rgba,width,height,out,quality);
                break;
            }
        }
    }

    /// <summary>
    /// 该格式是否由本模块处理
    /// </summary>
    /// <param name="fmt">目标块压缩格式</param>
    /// <returns>true:BC2 的 UNORM/sRGB 两个变体;false:其它格式</returns>
    bool    FEBc2::isValidFormat(FEFormat fmt)
    {
        switch (fmt)
        {
        case    FMT_BC2_UNORM:
        case    FMT_BC2_SRGB:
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
    uint32  FEBc2::blockByteOf(FEFormat fmt)
    {
        return  isValidFormat(fmt) ? BLOCK_BYTES : 0;
    }

    /// <summary>
    /// 该后端在当前平台/CPU 上是否可用
    /// </summary>
    /// <param name="backend">后端(传 BACKEND_AUTO 恒为 true)</param>
    /// <returns>true:可调用对应实现;false:需回退到其它后端</returns>
    bool    FEBc2::isBackendAvailable(EBackend backend)
    {
        switch (backend)
        {
        case    BACKEND_AUTO:
        case    BACKEND_SCALAR:
            return  true;
        case    BACKEND_SSE2:
#if defined(FEBC2_SSE2_AVAILABLE)
            return  true;
#else
            return  false;
#endif
        case    BACKEND_AVX2:
#if defined(FEBC2_AVX2_AVAILABLE)
            /// AVX2 必须做运行期探测(含 OS 对 YMM 上下文的保存能力)
            return  bc2Avx2Supported();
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
    FEBc2::EBackend    FEBc2::bestBackend()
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
    const char* FEBc2::backendName(EBackend backend)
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
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    FEBc2::encodeImage(EBackend backend,const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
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
                std::memcpy(drow,srow,size_t(width) * 4);
                for (uint32 x = width; x < pw; ++x)
                    std::memcpy(drow + size_t(x) * 4,drow + size_t(width - 1) * 4,4);
            }

            encodeImage(active,padded.data(),pw,ph,out,quality);
            return;
        }

        /// 已块对齐:quad 批量编码 + 余数单块编码
        encodeAligned(active,rgba,width,height,out,quality);
    }

    /// <summary>
    /// 单块编码(统一入口,指定后端),等价于 4x4 整图
    /// </summary>
    /// <param name="backend">后端;不可用或传 BACKEND_AUTO 时回退到最优可用实现</param>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    FEBc2::encodeBlock(EBackend backend,const uint8* block,uint8* out,int quality)
    {
        /// 入参校验:空指针直接返回,不写目标缓冲
        if (block == nullptr || out == nullptr)
            return;

        encodeImage(backend,block,4,4,out,quality);
    }

    /// <summary>
    /// 整图编码(自动调度到最优可用后端)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
    /// <param name="width">源图宽度(像素,&gt;0)</param>
    /// <param name="height">源图高度(像素,&gt;0)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    FEBc2::encodeImage(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_AUTO,rgba,width,height,out,quality);
    }

    /// <summary>
    /// 单块编码(自动调度到最优可用后端)
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    FEBc2::encodeBlock(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_AUTO,block,out,quality);
    }

    /// <summary>
    /// 通用 C++ 版整图编码(绕过自动调度)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    FEBc2::encodeImageScalar(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_SCALAR,rgba,width,height,out,quality);
    }

    /// <summary>
    /// 通用 C++ 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    FEBc2::encodeBlockScalar(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_SCALAR,block,out,quality);
    }

#if defined(FEBC2_SSE2_AVAILABLE)
    /// <summary>
    /// SSE2 版整图编码(绕过自动调度)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    FEBc2::encodeImageSSE2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_SSE2,rgba,width,height,out,quality);
    }

    /// <summary>
    /// SSE2 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    FEBc2::encodeBlockSSE2(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_SSE2,block,out,quality);
    }
#endif

#if defined(FEBC2_AVX2_AVAILABLE)
    /// <summary>
    /// AVX2 版整图编码(绕过自动调度)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    FEBc2::encodeImageAVX2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_AVX2,rgba,width,height,out,quality);
    }

    /// <summary>
    /// AVX2 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    FEBc2::encodeBlockAVX2(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_AVX2,block,out,quality);
    }
#endif

#if defined(FEBC2_AVX2_AVAILABLE)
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
        /// 5bit 通道(32 级)单色块最优端点表:index 为原始 8bit 值,
        /// [0] 为 max 端点索引、[1] 为 min 端点索引(与标量/SSE2 后端同表)
        /// </summary>
        inline  constexpr   uint8   OMATCH5_avx2[256][2] =
        {
            {  0,  0 }, {  0,  0 }, {  0,  1 }, {  0,  1 }, {  1,  0 }, {  1,  0 }, {  1,  0 }, {  1,  1 },
            {  1,  1 }, {  1,  1 }, {  1,  2 }, {  0,  4 }, {  2,  1 }, {  2,  1 }, {  2,  1 }, {  2,  2 },
            {  2,  2 }, {  2,  2 }, {  2,  3 }, {  1,  5 }, {  3,  2 }, {  3,  2 }, {  4,  0 }, {  3,  3 },
            {  3,  3 }, {  3,  3 }, {  3,  4 }, {  3,  4 }, {  3,  4 }, {  3,  5 }, {  4,  3 }, {  4,  3 },
            {  5,  2 }, {  4,  4 }, {  4,  4 }, {  4,  5 }, {  4,  5 }, {  5,  4 }, {  5,  4 }, {  5,  4 },
            {  6,  3 }, {  5,  5 }, {  5,  5 }, {  5,  6 }, {  4,  8 }, {  6,  5 }, {  6,  5 }, {  6,  5 },
            {  6,  6 }, {  6,  6 }, {  6,  6 }, {  6,  7 }, {  5,  9 }, {  7,  6 }, {  7,  6 }, {  8,  4 },
            {  7,  7 }, {  7,  7 }, {  7,  7 }, {  7,  8 }, {  7,  8 }, {  7,  8 }, {  7,  9 }, {  8,  7 },
            {  8,  7 }, {  9,  6 }, {  8,  8 }, {  8,  8 }, {  8,  9 }, {  8,  9 }, {  9,  8 }, {  9,  8 },
            {  9,  8 }, { 10,  7 }, {  9,  9 }, {  9,  9 }, {  9, 10 }, {  8, 12 }, { 10,  9 }, { 10,  9 },
            { 10,  9 }, { 10, 10 }, { 10, 10 }, { 10, 10 }, { 10, 11 }, {  9, 13 }, { 11, 10 }, { 11, 10 },
            { 12,  8 }, { 11, 11 }, { 11, 11 }, { 11, 11 }, { 11, 12 }, { 11, 12 }, { 11, 12 }, { 11, 13 },
            { 12, 11 }, { 12, 11 }, { 13, 10 }, { 12, 12 }, { 12, 12 }, { 12, 13 }, { 12, 13 }, { 13, 12 },
            { 13, 12 }, { 13, 12 }, { 14, 11 }, { 13, 13 }, { 13, 13 }, { 13, 14 }, { 12, 16 }, { 14, 13 },
            { 14, 13 }, { 14, 13 }, { 14, 14 }, { 14, 14 }, { 14, 14 }, { 14, 15 }, { 13, 17 }, { 15, 14 },
            { 15, 14 }, { 16, 12 }, { 15, 15 }, { 15, 15 }, { 15, 15 }, { 15, 16 }, { 15, 16 }, { 15, 16 },
            { 15, 17 }, { 16, 15 }, { 16, 15 }, { 17, 14 }, { 16, 16 }, { 16, 16 }, { 16, 17 }, { 16, 17 },
            { 17, 16 }, { 17, 16 }, { 17, 16 }, { 18, 15 }, { 17, 17 }, { 17, 17 }, { 17, 18 }, { 16, 20 },
            { 18, 17 }, { 18, 17 }, { 18, 17 }, { 18, 18 }, { 18, 18 }, { 18, 18 }, { 18, 19 }, { 17, 21 },
            { 19, 18 }, { 19, 18 }, { 20, 16 }, { 19, 19 }, { 19, 19 }, { 19, 19 }, { 19, 20 }, { 19, 20 },
            { 19, 20 }, { 19, 21 }, { 20, 19 }, { 20, 19 }, { 21, 18 }, { 20, 20 }, { 20, 20 }, { 20, 21 },
            { 20, 21 }, { 21, 20 }, { 21, 20 }, { 21, 20 }, { 22, 19 }, { 21, 21 }, { 21, 21 }, { 21, 22 },
            { 20, 24 }, { 22, 21 }, { 22, 21 }, { 22, 21 }, { 22, 22 }, { 22, 22 }, { 22, 22 }, { 22, 23 },
            { 21, 25 }, { 23, 22 }, { 23, 22 }, { 24, 20 }, { 23, 23 }, { 23, 23 }, { 23, 23 }, { 23, 24 },
            { 23, 24 }, { 23, 24 }, { 23, 25 }, { 24, 23 }, { 24, 23 }, { 25, 22 }, { 24, 24 }, { 24, 24 },
            { 24, 25 }, { 24, 25 }, { 25, 24 }, { 25, 24 }, { 25, 24 }, { 26, 23 }, { 25, 25 }, { 25, 25 },
            { 25, 26 }, { 24, 28 }, { 26, 25 }, { 26, 25 }, { 26, 25 }, { 26, 26 }, { 26, 26 }, { 26, 26 },
            { 26, 27 }, { 25, 29 }, { 27, 26 }, { 27, 26 }, { 28, 24 }, { 27, 27 }, { 27, 27 }, { 27, 27 },
            { 27, 28 }, { 27, 28 }, { 27, 28 }, { 27, 29 }, { 28, 27 }, { 28, 27 }, { 29, 26 }, { 28, 28 },
            { 28, 28 }, { 28, 29 }, { 28, 29 }, { 29, 28 }, { 29, 28 }, { 29, 28 }, { 30, 27 }, { 29, 29 },
            { 29, 29 }, { 29, 30 }, { 29, 30 }, { 30, 29 }, { 30, 29 }, { 30, 29 }, { 30, 30 }, { 30, 30 },
            { 30, 30 }, { 30, 31 }, { 30, 31 }, { 31, 30 }, { 31, 30 }, { 31, 30 }, { 31, 31 }, { 31, 31 },
        };
        /// <summary>
        /// 6bit 通道(64 级)单色块最优端点表(与标量/SSE2 后端同表)
        /// </summary>
        inline  constexpr   uint8   OMATCH6_avx2[256][2] =
        {
            {  0,  0 }, {  0,  1 }, {  1,  0 }, {  1,  1 }, {  1,  1 }, {  1,  2 }, {  2,  1 }, {  2,  2 },
            {  2,  2 }, {  2,  3 }, {  3,  2 }, {  3,  3 }, {  3,  3 }, {  3,  4 }, {  4,  3 }, {  4,  4 },
            {  4,  4 }, {  4,  5 }, {  5,  4 }, {  5,  5 }, {  5,  5 }, {  5,  6 }, {  6,  5 }, {  6,  6 },
            {  6,  6 }, {  6,  7 }, {  7,  6 }, {  7,  7 }, {  7,  7 }, {  7,  8 }, {  8,  7 }, {  8,  8 },
            {  8,  8 }, {  8,  9 }, {  9,  8 }, {  9,  9 }, {  9,  9 }, {  9, 10 }, { 10,  9 }, { 10, 10 },
            { 10, 10 }, { 10, 11 }, { 11, 10 }, {  8, 16 }, { 11, 11 }, { 11, 12 }, { 12, 11 }, {  9, 17 },
            { 12, 12 }, { 12, 13 }, { 13, 12 }, { 11, 16 }, { 13, 13 }, { 13, 14 }, { 14, 13 }, { 12, 17 },
            { 14, 14 }, { 14, 15 }, { 15, 14 }, { 14, 16 }, { 15, 15 }, { 15, 16 }, { 16, 14 }, { 16, 15 },
            { 17, 14 }, { 16, 16 }, { 16, 17 }, { 17, 16 }, { 18, 15 }, { 17, 17 }, { 17, 18 }, { 18, 17 },
            { 20, 14 }, { 18, 18 }, { 18, 19 }, { 19, 18 }, { 21, 15 }, { 19, 19 }, { 19, 20 }, { 20, 19 },
            { 20, 20 }, { 20, 20 }, { 20, 21 }, { 21, 20 }, { 21, 21 }, { 21, 21 }, { 21, 22 }, { 22, 21 },
            { 22, 22 }, { 22, 22 }, { 22, 23 }, { 23, 22 }, { 23, 23 }, { 23, 23 }, { 23, 24 }, { 24, 23 },
            { 24, 24 }, { 24, 24 }, { 24, 25 }, { 25, 24 }, { 25, 25 }, { 25, 25 }, { 25, 26 }, { 26, 25 },
            { 26, 26 }, { 26, 26 }, { 26, 27 }, { 27, 26 }, { 24, 32 }, { 27, 27 }, { 27, 28 }, { 28, 27 },
            { 25, 33 }, { 28, 28 }, { 28, 29 }, { 29, 28 }, { 27, 32 }, { 29, 29 }, { 29, 30 }, { 30, 29 },
            { 28, 33 }, { 30, 30 }, { 30, 31 }, { 31, 30 }, { 30, 32 }, { 31, 31 }, { 31, 32 }, { 32, 30 },
            { 32, 31 }, { 33, 30 }, { 32, 32 }, { 32, 33 }, { 33, 32 }, { 34, 31 }, { 33, 33 }, { 33, 34 },
            { 34, 33 }, { 36, 30 }, { 34, 34 }, { 34, 35 }, { 35, 34 }, { 37, 31 }, { 35, 35 }, { 35, 36 },
            { 36, 35 }, { 36, 36 }, { 36, 36 }, { 36, 37 }, { 37, 36 }, { 37, 37 }, { 37, 37 }, { 37, 38 },
            { 38, 37 }, { 38, 38 }, { 38, 38 }, { 38, 39 }, { 39, 38 }, { 39, 39 }, { 39, 39 }, { 39, 40 },
            { 40, 39 }, { 40, 40 }, { 40, 40 }, { 40, 41 }, { 41, 40 }, { 41, 41 }, { 41, 41 }, { 41, 42 },
            { 42, 41 }, { 42, 42 }, { 42, 42 }, { 42, 43 }, { 43, 42 }, { 40, 48 }, { 43, 43 }, { 43, 44 },
            { 44, 43 }, { 41, 49 }, { 44, 44 }, { 44, 45 }, { 45, 44 }, { 43, 48 }, { 45, 45 }, { 45, 46 },
            { 46, 45 }, { 44, 49 }, { 46, 46 }, { 46, 47 }, { 47, 46 }, { 46, 48 }, { 47, 47 }, { 47, 48 },
            { 48, 46 }, { 48, 47 }, { 49, 46 }, { 48, 48 }, { 48, 49 }, { 49, 48 }, { 50, 47 }, { 49, 49 },
            { 49, 50 }, { 50, 49 }, { 52, 46 }, { 50, 50 }, { 50, 51 }, { 51, 50 }, { 53, 47 }, { 51, 51 },
            { 51, 52 }, { 52, 51 }, { 52, 52 }, { 52, 52 }, { 52, 53 }, { 53, 52 }, { 53, 53 }, { 53, 53 },
            { 53, 54 }, { 54, 53 }, { 54, 54 }, { 54, 54 }, { 54, 55 }, { 55, 54 }, { 55, 55 }, { 55, 55 },
            { 55, 56 }, { 56, 55 }, { 56, 56 }, { 56, 56 }, { 56, 57 }, { 57, 56 }, { 57, 57 }, { 57, 57 },
            { 57, 58 }, { 58, 57 }, { 58, 58 }, { 58, 58 }, { 58, 59 }, { 59, 58 }, { 59, 59 }, { 59, 59 },
            { 59, 60 }, { 60, 59 }, { 60, 60 }, { 60, 60 }, { 60, 61 }, { 61, 60 }, { 61, 61 }, { 61, 61 },
            { 61, 62 }, { 62, 61 }, { 62, 62 }, { 62, 62 }, { 62, 63 }, { 63, 62 }, { 63, 63 }, { 63, 63 },
        };
        /// <summary>
        /// 5bit 端点量化分界值(与标量/SSE2 后端同一组数值)
        /// </summary>
        inline  constexpr   float   MIDPOINT5_avx2[32] =
        {
            0.015686f, 0.047059f, 0.078431f, 0.111765f, 0.145098f, 0.176471f, 0.207843f, 0.241176f,
            0.274510f, 0.305882f, 0.337255f, 0.370588f, 0.403922f, 0.435294f, 0.466667f, 0.5f,
            0.533333f, 0.564706f, 0.596078f, 0.629412f, 0.662745f, 0.694118f, 0.725490f, 0.758824f,
            0.792157f, 0.823529f, 0.854902f, 0.888235f, 0.921569f, 0.952941f, 0.984314f, 1.0f
        };
        /// <summary>
        /// 6bit 端点量化分界值(与标量/SSE2 后端同一组数值)
        /// </summary>
        inline  constexpr   float   MIDPOINT6_avx2[64] =
        {
            0.007843f, 0.023529f, 0.039216f, 0.054902f, 0.070588f, 0.086275f, 0.101961f, 0.117647f,
            0.133333f, 0.149020f, 0.164706f, 0.180392f, 0.196078f, 0.211765f, 0.227451f, 0.245098f,
            0.262745f, 0.278431f, 0.294118f, 0.309804f, 0.325490f, 0.341176f, 0.356863f, 0.372549f,
            0.388235f, 0.403922f, 0.419608f, 0.435294f, 0.450980f, 0.466667f, 0.482353f, 0.500000f,
            0.517647f, 0.533333f, 0.549020f, 0.564706f, 0.580392f, 0.596078f, 0.611765f, 0.627451f,
            0.643137f, 0.658824f, 0.674510f, 0.690196f, 0.705882f, 0.721569f, 0.737255f, 0.754902f,
            0.772549f, 0.788235f, 0.803922f, 0.819608f, 0.835294f, 0.850980f, 0.866667f, 0.882353f,
            0.898039f, 0.913725f, 0.929412f, 0.945098f, 0.960784f, 0.976471f, 0.992157f, 1.0f
        };

        /// <summary>
        /// 8bit 定点乘法(四舍五入):(a*b)/255
        /// </summary>
        /// <param name="a">被乘数 0~255</param>
        /// <param name="b">乘数 0~255</param>
        /// <returns>乘积归一化结果</returns>
        inline  int     mul8Bit_avx2(int a,int b)
        {
            const   int     t   =   a * b + 128;
            return  (t + (t >> 8)) >> 8;
        }
        /// <summary>
        /// RGB565 → RGB888(按位复制扩展,与 GPU 解码一致)
        /// </summary>
        /// <param name="out">输出 4 字节(第 4 字节写 0)</param>
        /// <param name="v">RGB565 编码</param>
        inline  void    from16Bit_avx2(uint8* out,uint16 v)
        {
            const   int     rv  =   (v & 0xF800) >> 11;
            const   int     gv  =   (v & 0x07E0) >> 5;
            const   int     bv  =   (v & 0x001F) >> 0;
            out[0]  =   uint8((rv * 33) >> 2);
            out[1]  =   uint8((gv * 65) >> 4);
            out[2]  =   uint8((bv * 33) >> 2);
            out[3]  =   0;
        }
        /// <summary>
        /// RGB888 → RGB565(按 8bit 定点四舍五入)
        /// </summary>
        /// <param name="r">红通道 0~255</param>
        /// <param name="g">绿通道 0~255</param>
        /// <param name="b">蓝通道 0~255</param>
        /// <returns>RGB565 编码</returns>
        inline  uint16  as16Bit_avx2(int r,int g,int b)
        {
            return  uint16((mul8Bit_avx2(r,31) << 11) + (mul8Bit_avx2(g,63) << 5) + mul8Bit_avx2(b,31));
        }
        /// <summary>
        /// 端点间 1/3 线性插值(无舍入偏置,符合 S3TC/DX10 规范)
        /// </summary>
        /// <param name="a">起点</param>
        /// <param name="b">终点</param>
        /// <returns>(2a+b)/3</returns>
        inline  int     lerp13_avx2(int a,int b)
        {
            return  (2 * a + b) / 3;
        }
        /// <summary>
        /// 对 RGB 三通道同时做 1/3 插值
        /// </summary>
        /// <param name="out">输出颜色 4 字节(第 4 字节不写)</param>
        /// <param name="p1">起点颜色</param>
        /// <param name="p2">终点颜色</param>
        inline  void    lerp13RGB_avx2(uint8* out,const uint8* p1,const uint8* p2)
        {
            out[0]  =   uint8(lerp13_avx2(p1[0],p2[0]));
            out[1]  =   uint8(lerp13_avx2(p1[1],p2[1]));
            out[2]  =   uint8(lerp13_avx2(p1[2],p2[2]));
        }
        /// <summary>
        /// 由两个 565 端点展开出 BC1 的 4 色调色板
        /// </summary>
        /// <param name="color">输出 4×4 字节调色板</param>
        /// <param name="c0">端点 0</param>
        /// <param name="c1">端点 1</param>
        inline  void    evalColors_avx2(uint8* color,uint16 c0,uint16 c1)
        {
            from16Bit_avx2(color + 0,c0);
            from16Bit_avx2(color + 4,c1);
            lerp13RGB_avx2(color + 8,color + 0,color + 4);
            lerp13RGB_avx2(color + 12,color + 4,color + 0);
        }
        /// <summary>
        /// 浮点归一化值 → 5bit 索引(带分界值修正)
        /// </summary>
        /// <param name="x">[0,1] 归一化值</param>
        /// <returns>0~31</returns>
        inline  uint16  quantize5_avx2(float x)
        {
            x   =   x < 0 ? 0 : x > 1 ? 1 : x;
            uint16  q   =   uint16(x * 31);
            q   +=  (x > MIDPOINT5_avx2[q]) ? 1 : 0;
            return  q;
        }
        /// <summary>
        /// 浮点归一化值 → 6bit 索引(带分界值修正)
        /// </summary>
        /// <param name="x">[0,1] 归一化值</param>
        /// <returns>0~63</returns>
        inline  uint16  quantize6_avx2(float x)
        {
            x   =   x < 0 ? 0 : x > 1 ? 1 : x;
            uint16  q   =   uint16(x * 63);
            q   +=  (x > MIDPOINT6_avx2[q]) ? 1 : 0;
            return  q;
        }

        /// <summary>
        /// AVX2 版 16 字节向量内取最小字节(128 位归约)
        /// </summary>
        /// <param name="v">16 个 uint8</param>
        /// <returns>最小值</returns>
        inline  int     hminU8_avx2(const __m128i v)
        {
            __m128i t   =   _mm_min_epu8(v,_mm_srli_si128(v,8));
            t   =   _mm_min_epu8(t,_mm_srli_si128(t,4));
            t   =   _mm_min_epu8(t,_mm_srli_si128(t,2));
            t   =   _mm_min_epu8(t,_mm_srli_si128(t,1));
            return  _mm_cvtsi128_si32(t) & 0xFF;
        }
        /// <summary>
        /// AVX2 版 16 字节向量内取最大字节(128 位归约)
        /// </summary>
        /// <param name="v">16 个 uint8</param>
        /// <returns>最大值</returns>
        inline  int     hmaxU8_avx2(const __m128i v)
        {
            __m128i t   =   _mm_max_epu8(v,_mm_srli_si128(v,8));
            t   =   _mm_max_epu8(t,_mm_srli_si128(t,4));
            t   =   _mm_max_epu8(t,_mm_srli_si128(t,2));
            t   =   _mm_max_epu8(t,_mm_srli_si128(t,1));
            return  _mm_cvtsi128_si32(t) & 0xFF;
        }
        /// <summary>
        /// AVX2 版 16 个 uint8 求和:零扩展为 16 个 int16 后用 pmaddwd 累加成 8 个 int32
        /// </summary>
        /// <param name="v">16 个 uint8</param>
        /// <returns>总和</returns>
        inline  int     hsumU8_avx2(const __m128i v)
        {
            const   __m256i w   =   _mm256_cvtepu8_epi16(v);
            const   __m256i s   =   _mm256_madd_epi16(w,_mm256_set1_epi16(1));
            __m128i         t   =   _mm_add_epi32(_mm256_castsi256_si128(s),_mm256_extracti128_si256(s,1));
            t   =   _mm_add_epi32(t,_mm_srli_si128(t,8));
            t   =   _mm_add_epi32(t,_mm_srli_si128(t,4));
            return  _mm_cvtsi128_si32(t);
        }

        /// <summary>
        /// AVX2 版从 4x4 RGBA8 块中抽出一个通道的 16 个字节
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="ch">通道索引 0/1/2</param>
        /// <param name="out">输出 16 字节(16 字节对齐)</param>
        inline  void    extractChannel_avx2(const uint8* block,int ch,uint8* out)
        {
            for (int i = 0; i < 16; ++i)
                out[i]  =   block[i * 4 + ch];
        }

        /// <summary>
        /// AVX2 版通道统计:均值(四舍五入)与极值
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="mu">输出:通道均值</param>
        /// <param name="mn">输出:通道最小值</param>
        /// <param name="mx">输出:通道最大值</param>
        void    channelStatsAVX2(const uint8* block,int mu[3],int mn[3],int mx[3])
        {
            alignas(16) uint8   ch[16];
            for (int c = 0; c < 3; ++c)
            {
                extractChannel_avx2(block,c,ch);
                const   __m128i v   =   _mm_load_si128(reinterpret_cast<const __m128i*>(ch));
                mu[c]   =   (hsumU8_avx2(v) + 8) >> 4;
                mn[c]   =   hminU8_avx2(v);
                mx[c]   =   hmaxU8_avx2(v);
            }
        }

        /// <summary>
        /// AVX2 版协方差矩阵:16 像素一次装进 256bit 的 16 个 int16 通道
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="mu">通道均值</param>
        /// <param name="cov">输出 6 个独立分量</param>
        void    channelCovarianceAVX2(const uint8* block,const int mu[3],int cov[6])
        {
            alignas(32) int16   r[16];
            alignas(32) int16   g[16];
            alignas(32) int16   b[16];
            for (int i = 0; i < 16; ++i)
            {
                r[i]    =   int16(block[i * 4 + 0] - mu[0]);
                g[i]    =   int16(block[i * 4 + 1] - mu[1]);
                b[i]    =   int16(block[i * 4 + 2] - mu[2]);
            }

            const   __m256i zero    =   _mm256_setzero_si256();
            const   __m256i vr      =   _mm256_load_si256(reinterpret_cast<const __m256i*>(r));
            const   __m256i vg      =   _mm256_load_si256(reinterpret_cast<const __m256i*>(g));
            const   __m256i vb      =   _mm256_load_si256(reinterpret_cast<const __m256i*>(b));

            __m256i         acc[6];
            for (int i = 0; i < 6; ++i)
                acc[i]  =   zero;

            /// madd([x,y],[y,0]) = x*y:把 int16 乘积无溢出地累加到 int32
            for (int part = 0; part < 2; ++part)
            {
                const   __m256i pr  =   (part == 0) ? _mm256_unpacklo_epi16(vr,zero) : _mm256_unpackhi_epi16(vr,zero);
                const   __m256i pg  =   (part == 0) ? _mm256_unpacklo_epi16(vg,zero) : _mm256_unpackhi_epi16(vg,zero);
                const   __m256i pb  =   (part == 0) ? _mm256_unpacklo_epi16(vb,zero) : _mm256_unpackhi_epi16(vb,zero);
                const   __m256i rg  =   (part == 0) ? _mm256_unpacklo_epi16(vr,vg) : _mm256_unpackhi_epi16(vr,vg);
                const   __m256i rb  =   (part == 0) ? _mm256_unpacklo_epi16(vr,vb) : _mm256_unpackhi_epi16(vr,vb);
                const   __m256i gb  =   (part == 0) ? _mm256_unpacklo_epi16(vg,vb) : _mm256_unpackhi_epi16(vg,vb);

                acc[0]  =   _mm256_add_epi32(acc[0],_mm256_madd_epi16(pr,pr));
                acc[1]  =   _mm256_add_epi32(acc[1],_mm256_madd_epi16(rg,pg));
                acc[2]  =   _mm256_add_epi32(acc[2],_mm256_madd_epi16(rb,pb));
                acc[3]  =   _mm256_add_epi32(acc[3],_mm256_madd_epi16(pg,pg));
                acc[4]  =   _mm256_add_epi32(acc[4],_mm256_madd_epi16(gb,pb));
                acc[5]  =   _mm256_add_epi32(acc[5],_mm256_madd_epi16(pb,pb));
            }

            for (int i = 0; i < 6; ++i)
            {
                __m128i t   =   _mm_add_epi32(_mm256_castsi256_si128(acc[i]),_mm256_extracti128_si256(acc[i],1));
                t   =   _mm_add_epi32(t,_mm_srli_si128(t,8));
                t   =   _mm_add_epi32(t,_mm_srli_si128(t,4));
                cov[i]  =   _mm_cvtsi128_si32(t);
            }
        }

        /// <summary>
        /// AVX2 版颜色优化:主元分析求主轴并取最远两点作为端点
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="pmax16">输出:最大端点</param>
        /// <param name="pmin16">输出:最小端点</param>
        void    optimizeColorsBlockAVX2(const uint8* block,uint16* pmax16,uint16* pmin16)
        {
            int     mu[3];
            int     mn[3];
            int     mx[3];
            int     cov[6];
            channelStatsAVX2(block,mu,mn,mx);
            channelCovarianceAVX2(block,mu,cov);

            float   covf[6];
            for (int i = 0; i < 6; ++i)
                covf[i] =   float(cov[i]) / 255.0f;

            float   vfr =   float(mx[0] - mn[0]);
            float   vfg =   float(mx[1] - mn[1]);
            float   vfb =   float(mx[2] - mn[2]);

            for (int iter = 0; iter < 4; ++iter)
            {
                const   float   r   =   vfr * covf[0] + vfg * covf[1] + vfb * covf[2];
                const   float   g   =   vfr * covf[1] + vfg * covf[3] + vfb * covf[4];
                const   float   b   =   vfr * covf[2] + vfg * covf[4] + vfb * covf[5];
                vfr =   r;
                vfg =   g;
                vfb =   b;
            }

            double  magn    =   std::fabs(vfr);
            if (std::fabs(vfg) > magn)  magn    =   std::fabs(vfg);
            if (std::fabs(vfb) > magn)  magn    =   std::fabs(vfb);

            int     v_r;
            int     v_g;
            int     v_b;
            if (magn < 4.0f)
            {
                v_r =   299;
                v_g =   587;
                v_b =   114;
            }
            else
            {
                magn    =   512.0 / magn;
                v_r =   int(vfr * magn);
                v_g =   int(vfg * magn);
                v_b =   int(vfb * magn);
            }

            const   uint8*  minp    =   block;
            const   uint8*  maxp    =   block;
            int     mind    =   block[0] * v_r + block[1] * v_g + block[2] * v_b;
            int     maxd    =   mind;
            for (int i = 1; i < 16; ++i)
            {
                const   int     dot =   block[i * 4 + 0] * v_r + block[i * 4 + 1] * v_g + block[i * 4 + 2] * v_b;
                if (dot < mind)
                {
                    mind    =   dot;
                    minp    =   block + i * 4;
                }
                if (dot > maxd)
                {
                    maxd    =   dot;
                    maxp    =   block + i * 4;
                }
            }

            *pmax16 =   as16Bit_avx2(maxp[0],maxp[1],maxp[2]);
            *pmin16 =   as16Bit_avx2(minp[0],minp[1],minp[2]);
        }

        /// <summary>
        /// AVX2 版索引匹配:16 像素的端点方向投影一次算 8 个
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="color">4 色调色板</param>
        /// <returns>16 像素 2bit 索引掩码</returns>
        uint32  matchColorsBlockAVX2(const uint8* block,const uint8* color)
        {
            const   int     dirr    =   color[0 * 4 + 0] - color[1 * 4 + 0];
            const   int     dirg    =   color[0 * 4 + 1] - color[1 * 4 + 1];
            const   int     dirb    =   color[0 * 4 + 2] - color[1 * 4 + 2];
            int     stops[4];
            for (int i = 0; i < 4; ++i)
                stops[i] =  color[i * 4 + 0] * dirr + color[i * 4 + 1] * dirg + color[i * 4 + 2] * dirb;

            alignas(32) int16  rg[32];
            alignas(32) int16  bb[32];
            for (int i = 0; i < 16; ++i)
            {
                rg[i * 2 + 0]   =   int16(block[i * 4 + 0]);
                rg[i * 2 + 1]   =   int16(block[i * 4 + 1]);
                bb[i * 2 + 0]   =   int16(block[i * 4 + 2]);
                bb[i * 2 + 1]   =   0;
            }

            alignas(32) int     dots[16];
            alignas(32) int16   dirPair[16];
            alignas(32) int16   dirBlue[16];
            for (int i = 0; i < 8; ++i)
            {
                dirPair[i * 2 + 0]  =   int16(dirr);
                dirPair[i * 2 + 1]  =   int16(dirg);
                dirBlue[i * 2 + 0]  =   int16(dirb);
                dirBlue[i * 2 + 1]  =   0;
            }
            const   __m256i vdirRG    =   _mm256_load_si256(reinterpret_cast<const __m256i*>(dirPair));
            const   __m256i vdirB0    =   _mm256_load_si256(reinterpret_cast<const __m256i*>(dirBlue));
            for (int group = 0; group < 2; ++group)
            {
                const   __m256i vrg =   _mm256_load_si256(reinterpret_cast<const __m256i*>(rg + group * 16));
                const   __m256i vbb =   _mm256_load_si256(reinterpret_cast<const __m256i*>(bb + group * 16));
                const   __m256i s   =   _mm256_add_epi32(_mm256_madd_epi16(vrg,vdirRG),_mm256_madd_epi16(vbb,vdirB0));
                _mm256_store_si256(reinterpret_cast<__m256i*>(dots + group * 8),s);
            }

            const   int     c0Point     =   stops[1] + stops[3];
            const   int     halfPoint   =   stops[3] + stops[2];
            const   int     c3Point     =   stops[2] + stops[0];

            uint32  mask    =   0;
            for (int i = 15; i >= 0; --i)
            {
                const   int     dot =   dots[i] * 2;
                mask    <<= 2;
                if (dot < halfPoint)
                    mask    |=  (dot < c0Point) ? 1 : 3;
                else
                    mask    |=  (dot < c3Point) ? 2 : 0;
            }
            return  mask;
        }

        /// <summary>
        /// AVX2 版端点细化:法方程累加与标量版同序
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="pmax16">输入输出:最大端点</param>
        /// <param name="pmin16">输入输出:最小端点</param>
        /// <param name="mask">当前 2bit 索引掩码</param>
        /// <returns>true:端点发生变化</returns>
        bool    refineBlockAVX2(const uint8* block,uint16* pmax16,uint16* pmin16,uint32 mask)
        {
            static  const   int     w1Tab[4]    =   { 3,0,2,1 };
            static  const   int     prods[4]    =   { 0x090000,0x000900,0x040102,0x010402 };

            const   uint16  oldMin  =   *pmin16;
            const   uint16  oldMax  =   *pmax16;
            uint16          min16;
            uint16          max16;
            uint32          cm      =   mask;

            if ((mask ^ (mask << 2)) < 4)
            {
                alignas(16) uint8   ch[16];
                int     sum[3];
                for (int c = 0; c < 3; ++c)
                {
                    extractChannel_avx2(block,c,ch);
                    sum[c]  =   hsumU8_avx2(_mm_load_si128(reinterpret_cast<const __m128i*>(ch)));
                }
                const   int     r   =   (sum[0] + 8) >> 4;
                const   int     g   =   (sum[1] + 8) >> 4;
                const   int     b   =   (sum[2] + 8) >> 4;
                max16   =   uint16((OMATCH5_avx2[r][0] << 11) | (OMATCH6_avx2[g][0] << 5) | OMATCH5_avx2[b][0]);
                min16   =   uint16((OMATCH5_avx2[r][1] << 11) | (OMATCH6_avx2[g][1] << 5) | OMATCH5_avx2[b][1]);
            }
            else
            {
                int     akku    =   0;
                int     At1_r   =   0;
                int     At1_g   =   0;
                int     At1_b   =   0;
                int     At2_r   =   0;
                int     At2_g   =   0;
                int     At2_b   =   0;
                for (int i = 0; i < 16; ++i, cm >>= 2)
                {
                    const   int     step    =   int(cm & 3);
                    const   int     w1      =   w1Tab[step];
                    const   int     r       =   block[i * 4 + 0];
                    const   int     g       =   block[i * 4 + 1];
                    const   int     b       =   block[i * 4 + 2];
                    akku    +=  prods[step];
                    At1_r   +=  w1 * r;
                    At1_g   +=  w1 * g;
                    At1_b   +=  w1 * b;
                    At2_r   +=  r;
                    At2_g   +=  g;
                    At2_b   +=  b;
                }
                At2_r   =   3 * At2_r - At1_r;
                At2_g   =   3 * At2_g - At1_g;
                At2_b   =   3 * At2_b - At1_b;

                const   int     xx  =   akku >> 16;
                const   int     yy  =   (akku >> 8) & 0xFF;
                const   int     xy  =   (akku >> 0) & 0xFF;

                const   float   f   =   3.0f / 255.0f / float(xx * yy - xy * xy);

                max16   =   uint16(quantize5_avx2((At1_r * yy - At2_r * xy) * f) << 11);
                max16   |=  uint16(quantize6_avx2((At1_g * yy - At2_g * xy) * f) << 5);
                max16   |=  uint16(quantize5_avx2((At1_b * yy - At2_b * xy) * f) << 0);

                min16   =   uint16(quantize5_avx2((At2_r * xx - At1_r * xy) * f) << 11);
                min16   |=  uint16(quantize6_avx2((At2_g * xx - At1_g * xy) * f) << 5);
                min16   |=  uint16(quantize5_avx2((At2_b * xx - At1_b * xy) * f) << 0);
            }

            *pmin16 =   min16;
            *pmax16 =   max16;
            return  oldMin != min16 || oldMax != max16;
        }

        /// <summary>
        /// AVX2 版颜色块编码:端点优化 → 索引匹配 → 细化
        /// </summary>
        /// <param name="dest">输出 8 字节颜色块</param>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="quality">质量参数,&gt;=160 时细化两轮</param>
        void    compressColorBlockAVX2(uint8* dest,const uint8* block,int quality)
        {
            const   int     refineCount =   (quality >= 160) ? 2 : 1;

            bool            constant    =   true;
            for (int i = 1; i < 16; ++i)
            {
                if (std::memcmp(block + i * 4,block,4) != 0)
                {
                    constant    =   false;
                    break;
                }
            }

            uint8           color[16];
            uint16          max16;
            uint16          min16;
            uint32          mask;
            if (constant)
            {
                const   int     r   =   block[0];
                const   int     g   =   block[1];
                const   int     b   =   block[2];
                mask    =   0xAAAAAAAAu;
                max16   =   uint16((OMATCH5_avx2[r][0] << 11) | (OMATCH6_avx2[g][0] << 5) | OMATCH5_avx2[b][0]);
                min16   =   uint16((OMATCH5_avx2[r][1] << 11) | (OMATCH6_avx2[g][1] << 5) | OMATCH5_avx2[b][1]);
            }
            else
            {
                optimizeColorsBlockAVX2(block,&max16,&min16);
                if (max16 != min16)
                {
                    evalColors_avx2(color,max16,min16);
                    mask    =   matchColorsBlockAVX2(block,color);
                }
                else
                {
                    mask    =   0;
                }

                for (int i = 0; i < refineCount; ++i)
                {
                    const   uint32  lastMask    =   mask;
                    if (refineBlockAVX2(block,&max16,&min16,mask))
                    {
                        if (max16 != min16)
                        {
                            evalColors_avx2(color,max16,min16);
                            mask    =   matchColorsBlockAVX2(block,color);
                        }
                        else
                        {
                            mask    =   0;
                            break;
                        }
                    }
                    if (mask == lastMask)
                        break;
                }
            }

            if (max16 < min16)
            {
                const   uint16  t   =   min16;
                min16   =   max16;
                max16   =   t;
                mask    ^=  0x55555555u;
            }

            dest[0] =   uint8(max16);
            dest[1] =   uint8(max16 >> 8);
            dest[2] =   uint8(min16);
            dest[3] =   uint8(min16 >> 8);
            dest[4] =   uint8(mask);
            dest[5] =   uint8(mask >> 8);
            dest[6] =   uint8(mask >> 16);
            dest[7] =   uint8(mask >> 24);
        }

        /// <summary>
        /// 批量抽取 8 个相邻块的同一通道值(向量化解交错,每次覆盖 2 个块)
        /// </summary>
        /// <param name="out">输出 8×16 字节(16 字节对齐)</param>
        /// <param name="src">首块首行首像素地址</param>
        /// <param name="imgStride">图像行字节数(width*4)</param>
        template<int SHIFT>
        inline  void    gatherOctChannelAVX2(uint8* out,const uint8* src,uint32 imgStride)
        {
            const   __m256i mask    =   _mm256_set1_epi32(0xFF);
            for (int pr = 0; pr < 4; ++pr)
            {
                const   uint8*  p   =   src + size_t(pr) * 32;
                __m256i r0  =   _mm256_and_si256(_mm256_srli_epi32(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p)),SHIFT),mask);
                __m256i r1  =   _mm256_and_si256(_mm256_srli_epi32(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + imgStride)),SHIFT),mask);
                __m256i r2  =   _mm256_and_si256(_mm256_srli_epi32(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + size_t(imgStride) * 2)),SHIFT),mask);
                __m256i r3  =   _mm256_and_si256(_mm256_srli_epi32(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + size_t(imgStride) * 3)),SHIFT),mask);
                const   __m256i v   =   _mm256_packus_epi16(_mm256_packs_epi32(r0,r1),_mm256_packs_epi32(r2,r3));
                _mm_store_si128(reinterpret_cast<__m128i*>(out + size_t(pr * 2 + 0) * 16),_mm256_castsi256_si128(v));
                _mm_store_si128(reinterpret_cast<__m128i*>(out + size_t(pr * 2 + 1) * 16),_mm256_extracti128_si256(v,1));
            }
        }

        /// <summary>
        /// AVX2 版 BC2 显式 4bit alpha 打包(与标量版同序)
        /// </summary>
        /// <param name="block">4x4 RGBA8 块</param>
        /// <param name="out">输出块首地址</param>
        void    packBC2AlphaAVX2(const uint8* block,uint8* out)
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
        /// AVX2 版按掩码取值(掩码为 0 或全 1)
        /// </summary>
        /// <param name="mask">选择掩码</param>
        /// <param name="a">掩码为 1 时取的值</param>
        /// <param name="b">掩码为 0 时取的值</param>
        /// <returns>选择结果</returns>
        inline  __m256i selectMask256(const __m256i mask,const __m256i a,const __m256i b)
        {
            return  _mm256_or_si256(_mm256_and_si256(mask,a),_mm256_andnot_si256(mask,b));
        }

        /// <summary>
        /// 8 块转置后的 lane 与块序号对应关系(unpack 后的自然顺序)
        /// </summary>
        /// <returns>8 个块索引的置换表</returns>
        inline  const   int*    lanePerm()
        {
            static  const   int     perm[8] =   { 0,2,4,6,1,3,5,7 };
            return  perm;
        }

        /// <summary>
        /// AVX2 版块内第 i 个像素(RGBA8)的地址:i = 行*4 + 列
        /// </summary>
        /// <param name="base">块首像素地址</param>
        /// <param name="imgStride">图像行字节数</param>
        /// <param name="i">像素序号 0~15</param>
        /// <returns>像素地址</returns>
        inline  const   uint8*  lanePixel_avx2(const uint8* base,uint32 imgStride,int i)
        {
            return  base + size_t(i >> 2) * imgStride + size_t(i & 3) * 4;
        }

        /// <summary>
        /// 16 个 alpha 字节 → 8 字节 4bit 打包(奇数像素进高半字节)
        /// </summary>
        /// <param name="out">输出 8 字节</param>
        /// <param name="a">16 个 alpha 值</param>
        inline  void    packAlphaNibblesAVX2(uint8* out,const __m128i a)
        {
            const   __m128i zero    =   _mm_setzero_si128();
            const   __m128i k8      =   _mm_set1_epi16(8);
            /// 17 的定点倒数:(x+8)*3856>>16 == (x+8)/17(x ≤ 263 时精确)
            const   __m128i kInv17  =   _mm_set1_epi16(3856);
            const   __m128i kF      =   _mm_set1_epi16(0xF);
            __m128i         lo      =   _mm_mulhi_epu16(_mm_add_epi16(_mm_unpacklo_epi8(a,zero),k8),kInv17);
            __m128i         hi      =   _mm_mulhi_epu16(_mm_add_epi16(_mm_unpackhi_epi8(a,zero),k8),kInv17);
            lo  =   _mm_and_si128(lo,kF);
            hi  =   _mm_and_si128(hi,kF);

            /// 相邻两个索引合成一个字节:低像素在低半字节
            const   __m128i w       =   _mm_set1_epi32(0x00100001);
            const   __m128i b       =   _mm_packs_epi32(_mm_madd_epi16(lo,w),_mm_madd_epi16(hi,w));
            _mm_storel_epi64(reinterpret_cast<__m128i*>(out),_mm_packus_epi16(b,b));
        }

        /// <summary>
        /// AVX2 版 BC2 8 块编码(lane = 块):8x16 转置后,统计/协方差/端点投影/
        /// 索引匹配/最小二乘细化全部 8 块并行,水平归约与查表按 lane 标量完成
        /// </summary>
        /// <param name="dest">首块输出地址(BC2 块:8 字节 alpha + 8 字节颜色)</param>
        /// <param name="dstStride">块间输出字节步长(16)</param>
        /// <param name="src">首块首行首像素地址</param>
        /// <param name="imgStride">图像行字节数(width*4)</param>
        /// <param name="quality">质量参数,&gt;=160 时细化两轮</param>
        void    compressBC2OctAVX2(uint8* dest,size_t dstStride,const uint8* src,uint32 imgStride,int quality)
        {
            const   int     refineCount =   (quality >= 160) ? 2 : 1;
            const   __m256i zero    =   _mm256_setzero_si256();
            const   __m256i kAll    =   _mm256_set1_epi32(-1);
            const   __m256i kFF00FF =   _mm256_set1_epi32(0x00FF00FF);
            const   __m256i k00FF   =   _mm256_set1_epi32(0x000000FF);
            const   __m256i kFFFF   =   _mm256_set1_epi32(0x0000FFFF);
            const   __m256i k1      =   _mm256_set1_epi32(1);
            const   __m256i k2      =   _mm256_set1_epi32(2);
            const   __m256i k3      =   _mm256_set1_epi32(3);
            const   int*    perm    =   lanePerm();

            /// 1) 批量取 8 个相邻块并转置:px[i] 的 8 个 lane 对应第 i 个像素
            __m256i         px[16];
            for (int r = 0; r < 4; ++r)
            {
                const   uint8*  p   =   src + size_t(r) * imgStride;
                const   __m256i i0  =   _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
                const   __m256i i1  =   _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 32));
                const   __m256i i2  =   _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 64));
                const   __m256i i3  =   _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 96));
                const   __m256i t0  =   _mm256_unpacklo_epi32(i0,i1);
                const   __m256i t1  =   _mm256_unpackhi_epi32(i0,i1);
                const   __m256i t2  =   _mm256_unpacklo_epi32(i2,i3);
                const   __m256i t3  =   _mm256_unpackhi_epi32(i2,i3);
                px[r * 4 + 0]   =   _mm256_unpacklo_epi64(t0,t2);
                px[r * 4 + 1]   =   _mm256_unpackhi_epi64(t0,t2);
                px[r * 4 + 2]   =   _mm256_unpacklo_epi64(t1,t3);
                px[r * 4 + 3]   =   _mm256_unpackhi_epi64(t1,t3);
            }

            /// 2) 单色块判定(按 32bit 整像素比较)、通道和与通道极值
            __m256i         constMask   =   kAll;
            __m256i         minB        =   px[0];
            __m256i         maxB        =   px[0];
            const   __m256i kOne        =   _mm256_set1_epi32(0x00000001);
            const   __m256i kOneB       =   _mm256_set1_epi32(0x00010000);
            __m256i         sumR        =   _mm256_madd_epi16(_mm256_and_si256(px[0],kFF00FF),kOne);
            __m256i         sumB        =   _mm256_madd_epi16(_mm256_and_si256(px[0],kFF00FF),kOneB);
            __m256i         sumG        =   _mm256_madd_epi16(_mm256_and_si256(_mm256_srli_epi32(px[0],8),k00FF),kOne);
            for (int i = 1; i < 16; ++i)
            {
                constMask   =   _mm256_and_si256(constMask,_mm256_cmpeq_epi32(px[i],px[0]));
                minB        =   _mm256_min_epu8(minB,px[i]);
                maxB        =   _mm256_max_epu8(maxB,px[i]);
                const   __m256i rb  =   _mm256_and_si256(px[i],kFF00FF);
                const   __m256i g   =   _mm256_and_si256(_mm256_srli_epi32(px[i],8),k00FF);
                sumR        =   _mm256_add_epi32(sumR,_mm256_madd_epi16(rb,kOne));
                sumB        =   _mm256_add_epi32(sumB,_mm256_madd_epi16(rb,kOneB));
                sumG        =   _mm256_add_epi32(sumG,_mm256_madd_epi16(g,kOne));
            }

            const   __m256i k8      =   _mm256_set1_epi32(8);
            const   __m256i muR     =   _mm256_srli_epi32(_mm256_add_epi32(sumR,k8),4);
            const   __m256i muG     =   _mm256_srli_epi32(_mm256_add_epi32(sumG,k8),4);
            const   __m256i muB     =   _mm256_srli_epi32(_mm256_add_epi32(sumB,k8),4);

            /// 3) 3x3 协方差(去均值后的整数累加,与标量版同值)
            const   __m256i muRB    =   _mm256_or_si256(muR,_mm256_slli_epi32(muB,16));
            __m256i         cov[6];
            for (int i = 0; i < 6; ++i)
                cov[i]  =   zero;
            for (int i = 0; i < 16; ++i)
            {
                const   __m256i drb =   _mm256_sub_epi16(_mm256_and_si256(px[i],kFF00FF),muRB);
                const   __m256i dg  =   _mm256_sub_epi16(_mm256_and_si256(_mm256_srli_epi32(px[i],8),k00FF),muG);
                const   __m256i dr  =   _mm256_and_si256(drb,kFFFF);
                const   __m256i db  =   _mm256_srli_epi32(drb,16);
                cov[0]  =   _mm256_add_epi32(cov[0],_mm256_madd_epi16(drb,dr));
                cov[1]  =   _mm256_add_epi32(cov[1],_mm256_madd_epi16(drb,dg));
                cov[2]  =   _mm256_add_epi32(cov[2],_mm256_madd_epi16(drb,db));
                cov[3]  =   _mm256_add_epi32(cov[3],_mm256_madd_epi16(dg,dg));
                cov[4]  =   _mm256_add_epi32(cov[4],_mm256_madd_epi16(dg,db));
                cov[5]  =   _mm256_add_epi32(cov[5],_mm256_madd_epi16(db,db));
            }

            /// 4) 幂迭代求主轴(浮点表达式与标量版同序,不做重排)
            __m256          cf[6];
            for (int i = 0; i < 6; ++i)
                cf[i]   =   _mm256_div_ps(_mm256_cvtepi32_ps(cov[i]),_mm256_set1_ps(255.0f));

            __m256          vfr     =   _mm256_cvtepi32_ps(_mm256_sub_epi32(
                                            _mm256_and_si256(maxB,k00FF),_mm256_and_si256(minB,k00FF)));
            __m256          vfg     =   _mm256_cvtepi32_ps(_mm256_sub_epi32(
                                            _mm256_and_si256(_mm256_srli_epi32(maxB,8),k00FF),
                                            _mm256_and_si256(_mm256_srli_epi32(minB,8),k00FF)));
            __m256          vfb     =   _mm256_cvtepi32_ps(_mm256_sub_epi32(
                                            _mm256_and_si256(_mm256_srli_epi32(maxB,16),k00FF),
                                            _mm256_and_si256(_mm256_srli_epi32(minB,16),k00FF)));
            for (int iter = 0; iter < 4; ++iter)
            {
                const   __m256  r   =   _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(vfr,cf[0]),_mm256_mul_ps(vfg,cf[1])),
                                                      _mm256_mul_ps(vfb,cf[2]));
                const   __m256  g   =   _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(vfr,cf[1]),_mm256_mul_ps(vfg,cf[3])),
                                                      _mm256_mul_ps(vfb,cf[4]));
                const   __m256  b   =   _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(vfr,cf[2]),_mm256_mul_ps(vfg,cf[4])),
                                                      _mm256_mul_ps(vfb,cf[5]));
                vfr =   r;
                vfg =   g;
                vfb =   b;
            }

            /// 主轴长度与缩放必须按 lane 标量计算(标量版用 double 除法与截断)
            alignas(32) float   fvfr[8];
            alignas(32) float   fvfg[8];
            alignas(32) float   fvfb[8];
            _mm256_store_ps(fvfr,vfr);
            _mm256_store_ps(fvfg,vfg);
            _mm256_store_ps(fvfb,vfb);

            alignas(32) int     tDirRB[8];
            alignas(32) int     tDirG[8];
            for (int j = 0; j < 8; ++j)
            {
                double  magn    =   std::fabs(fvfr[j]);
                if (std::fabs(fvfg[j]) > magn)  magn    =   std::fabs(fvfg[j]);
                if (std::fabs(fvfb[j]) > magn)  magn    =   std::fabs(fvfb[j]);
                int     dr;
                int     dg;
                int     db;
                if (magn < 4.0f)
                {
                    dr  =   299;
                    dg  =   587;
                    db  =   114;
                }
                else
                {
                    magn    =   512.0 / magn;
                    dr      =   int(fvfr[j] * magn);
                    dg      =   int(fvfg[j] * magn);
                    db      =   int(fvfb[j] * magn);
                }
                tDirRB[j]   =   int(uint32(uint16(dr)) | (uint32(uint16(db)) << 16));
                tDirG[j]    =   int(uint32(uint16(dg)));
            }
            const   __m256i kRB     =   _mm256_load_si256(reinterpret_cast<const __m256i*>(tDirRB));
            const   __m256i kG      =   _mm256_load_si256(reinterpret_cast<const __m256i*>(tDirG));

            /// 5) 沿主轴投影取最远两点(8 块并行,同值保留首次出现)
            __m256i         mind    =   _mm256_add_epi32(_mm256_madd_epi16(_mm256_and_si256(px[0],kFF00FF),kRB),
                                                         _mm256_madd_epi16(_mm256_and_si256(_mm256_srli_epi32(px[0],8),k00FF),kG));
            __m256i         maxd    =   mind;
            __m256i         viMin   =   zero;
            __m256i         viMax   =   zero;
            for (int i = 1; i < 16; ++i)
            {
                const   __m256i d   =   _mm256_add_epi32(_mm256_madd_epi16(_mm256_and_si256(px[i],kFF00FF),kRB),
                                                         _mm256_madd_epi16(_mm256_and_si256(_mm256_srli_epi32(px[i],8),k00FF),kG));
                __m256i         m   =   _mm256_cmpgt_epi32(mind,d);
                mind    =   selectMask256(m,d,mind);
                viMin   =   selectMask256(m,_mm256_set1_epi32(i),viMin);
                m       =   _mm256_cmpgt_epi32(d,maxd);
                maxd    =   selectMask256(m,d,maxd);
                viMax   =   selectMask256(m,_mm256_set1_epi32(i),viMax);
            }

            alignas(32) int     tMinIdx[8];
            alignas(32) int     tMaxIdx[8];
            alignas(32) int     tConst[8];
            _mm256_store_si256(reinterpret_cast<__m256i*>(tMinIdx),viMin);
            _mm256_store_si256(reinterpret_cast<__m256i*>(tMaxIdx),viMax);
            _mm256_store_si256(reinterpret_cast<__m256i*>(tConst),constMask);

            /// 6) 每 lane 取端点:单色块走 OMATCH 表,其余取极值像素的 565 编码
            alignas(32) int     maxArr[8];
            alignas(32) int     minArr[8];
            alignas(32) int     maskArr[8];
            for (int j = 0; j < 8; ++j)
            {
                const   uint8*  base    =   src + size_t(perm[j]) * 16;
                if (tConst[j] != 0)
                {
                    const   int     r   =   base[0];
                    const   int     g   =   base[1];
                    const   int     b   =   base[2];
                    maskArr[j]  =   int(0xAAAAAAAAu);
                    maxArr[j]   =   int((OMATCH5_avx2[r][0] << 11) | (OMATCH6_avx2[g][0] << 5) | OMATCH5_avx2[b][0]);
                    minArr[j]   =   int((OMATCH5_avx2[r][1] << 11) | (OMATCH6_avx2[g][1] << 5) | OMATCH5_avx2[b][1]);
                }
                else
                {
                    const   uint8*  mxp =   lanePixel_avx2(base,imgStride,tMaxIdx[j]);
                    const   uint8*  mnp =   lanePixel_avx2(base,imgStride,tMinIdx[j]);
                    maskArr[j]  =   0;
                    maxArr[j]   =   int(as16Bit_avx2(mxp[0],mxp[1],mxp[2]));
                    minArr[j]   =   int(as16Bit_avx2(mnp[0],mnp[1],mnp[2]));
                }
            }

            __m256i         vMax    =   _mm256_load_si256(reinterpret_cast<const __m256i*>(maxArr));
            __m256i         vMin    =   _mm256_load_si256(reinterpret_cast<const __m256i*>(minArr));
            __m256i         vMask   =   _mm256_load_si256(reinterpret_cast<const __m256i*>(maskArr));

            /// 7) 由 565 端点展开 4 色调色板,得到索引匹配所需的每 lane 常量
            const   __m256i k1v     =   _mm256_set1_epi32(1);
            const   __m256i k2v     =   _mm256_set1_epi32(2);
            const   __m256i k3v     =   _mm256_set1_epi32(3);
            __m256i         cRB;
            __m256i         cG;
            __m256i         cC0;
            __m256i         cHalf;
            __m256i         cC3;
            auto    buildPalette    =   [&](const int* maxL,const int* minL)
            {
                alignas(32) int16   dirRB[16];
                alignas(32) int16   dirGv[16];
                alignas(32) int     c0L[8];
                alignas(32) int     hL[8];
                alignas(32) int     c3L[8];
                for (int j = 0; j < 8; ++j)
                {
                    uint8   color[16]   =   { 0 };
                    evalColors_avx2(color,uint16(maxL[j]),uint16(minL[j]));
                    const   int     dr  =   int(color[0]) - int(color[4]);
                    const   int     dg  =   int(color[1]) - int(color[5]);
                    const   int     db  =   int(color[2]) - int(color[6]);
                    dirRB[j * 2 + 0]    =   int16(dr);
                    dirRB[j * 2 + 1]    =   int16(db);
                    dirGv[j * 2 + 0]    =   int16(dg);
                    dirGv[j * 2 + 1]    =   0;
                    int     stops[4];
                    for (int q = 0; q < 4; ++q)
                        stops[q]    =   int(color[q * 4 + 0]) * dr + int(color[q * 4 + 1]) * dg + int(color[q * 4 + 2]) * db;
                    c0L[j]  =   stops[1] + stops[3];
                    hL[j]   =   stops[3] + stops[2];
                    c3L[j]  =   stops[2] + stops[0];
                }
                cRB     =   _mm256_load_si256(reinterpret_cast<const __m256i*>(dirRB));
                cG      =   _mm256_load_si256(reinterpret_cast<const __m256i*>(dirGv));
                cC0     =   _mm256_load_si256(reinterpret_cast<const __m256i*>(c0L));
                cHalf   =   _mm256_load_si256(reinterpret_cast<const __m256i*>(hL));
                cC3     =   _mm256_load_si256(reinterpret_cast<const __m256i*>(c3L));
            };

            /// 8) 8 块并行索引匹配(与标量同序:像素 15 先入最低位)
            auto    matchLanes      =   [&]() -> __m256i
            {
                __m256i acc =   zero;
                for (int i = 15; i >= 0; --i)
                {
                    const   __m256i d   =   _mm256_slli_epi32(
                        _mm256_add_epi32(_mm256_madd_epi16(_mm256_and_si256(px[i],kFF00FF),cRB),
                                         _mm256_madd_epi16(_mm256_and_si256(_mm256_srli_epi32(px[i],8),k00FF),cG)),1);
                    const   __m256i mH  =   _mm256_cmpgt_epi32(cHalf,d);
                    const   __m256i mA  =   _mm256_cmpgt_epi32(cC0,d);
                    const   __m256i mB  =   _mm256_cmpgt_epi32(cC3,d);
                    const   __m256i v1  =   _mm256_and_si256(_mm256_and_si256(mH,mA),k1v);
                    const   __m256i v3  =   _mm256_and_si256(_mm256_andnot_si256(mA,mH),k3v);
                    const   __m256i v2  =   _mm256_and_si256(_mm256_andnot_si256(mH,mB),k2v);
                    acc =   _mm256_or_si256(_mm256_slli_epi32(acc,2),
                                            _mm256_or_si256(_mm256_or_si256(v1,v3),v2));
                }
                return  acc;
            };

            buildPalette(maxArr,minArr);
            const   __m256i sameEnds0   =   _mm256_cmpeq_epi32(vMax,vMin);
            vMask   =   selectMask256(_mm256_andnot_si256(sameEnds0,kAll),matchLanes(),zero);
            vMask   =   selectMask256(constMask,_mm256_set1_epi32(int(0xAAAAAAAAu)),vMask);

            /// 9) 最小二乘细化(refineCount 轮,per-lane 掩码模拟全部提前退出)
            alignas(32) int     tSumR[8];
            alignas(32) int     tSumG[8];
            alignas(32) int     tSumB[8];
            _mm256_store_si256(reinterpret_cast<__m256i*>(tSumR),sumR);
            _mm256_store_si256(reinterpret_cast<__m256i*>(tSumG),sumG);
            _mm256_store_si256(reinterpret_cast<__m256i*>(tSumB),sumB);

            __m256i         alive   =   _mm256_andnot_si256(constMask,kAll);
            for (int round = 0; round < refineCount; ++round)
            {
                const   __m256i lastMask    =   vMask;
                __m256i         at1r        =   zero;
                __m256i         at1g        =   zero;
                __m256i         at1b        =   zero;
                __m256i         akku        =   zero;
                __m256i         cm          =   vMask;
                for (int i = 0; i < 16; ++i)
                {
                    const   __m256i step    =   _mm256_and_si256(cm,k3);
                    cm  =   _mm256_srli_epi32(cm,2);
                    /// 4 路查表 w1Tab/prods:高 8bit 存 w1,低 24bit 存法方程系数
                    const   __m256i e0      =   _mm256_cmpeq_epi32(step,zero);
                    const   __m256i e1      =   _mm256_cmpeq_epi32(step,k1);
                    const   __m256i e2      =   _mm256_cmpeq_epi32(step,k2);
                    const   __m256i e3      =   _mm256_andnot_si256(_mm256_or_si256(e0,_mm256_or_si256(e1,e2)),kAll);
                    const   __m256i pv      =   _mm256_or_si256(
                        _mm256_or_si256(_mm256_and_si256(e0,_mm256_set1_epi32(int(0x03090000u))),
                                        _mm256_and_si256(e1,_mm256_set1_epi32(int(0x00000900u)))),
                        _mm256_or_si256(_mm256_and_si256(e2,_mm256_set1_epi32(int(0x02040102u))),
                                        _mm256_and_si256(e3,_mm256_set1_epi32(int(0x01010402u)))));
                    akku    =   _mm256_add_epi32(akku,_mm256_and_si256(pv,_mm256_set1_epi32(0x00FFFFFF)));
                    const   __m256i w1      =   _mm256_srli_epi32(pv,24);
                    const   __m256i rb      =   _mm256_and_si256(px[i],kFF00FF);
                    const   __m256i g       =   _mm256_and_si256(_mm256_srli_epi32(px[i],8),k00FF);
                    at1r    =   _mm256_add_epi32(at1r,_mm256_madd_epi16(rb,w1));
                    at1b    =   _mm256_add_epi32(at1b,_mm256_madd_epi16(rb,_mm256_slli_epi32(w1,16)));
                    at1g    =   _mm256_add_epi32(at1g,_mm256_madd_epi16(g,w1));
                }

                alignas(32) int     tAt1r[8];
                alignas(32) int     tAt1g[8];
                alignas(32) int     tAt1b[8];
                alignas(32) int     tAkku[8];
                alignas(32) int     tMask[8];
                _mm256_store_si256(reinterpret_cast<__m256i*>(tAt1r),at1r);
                _mm256_store_si256(reinterpret_cast<__m256i*>(tAt1g),at1g);
                _mm256_store_si256(reinterpret_cast<__m256i*>(tAt1b),at1b);
                _mm256_store_si256(reinterpret_cast<__m256i*>(tAkku),akku);
                _mm256_store_si256(reinterpret_cast<__m256i*>(tMask),vMask);

                alignas(32) int     nMax[8];
                alignas(32) int     nMin[8];
                for (int j = 0; j < 8; ++j)
                {
                    const   uint32  mk      =   uint32(tMask[j]);
                    uint16          nmax;
                    uint16          nmin;
                    if ((mk ^ (mk << 2)) < 4)
                    {
                        /// 所有索引相同:法方程奇异,改用均值色的最优单色端点
                        const   int     r   =   (tSumR[j] + 8) >> 4;
                        const   int     g   =   (tSumG[j] + 8) >> 4;
                        const   int     b   =   (tSumB[j] + 8) >> 4;
                        nmax    =   uint16((OMATCH5_avx2[r][0] << 11) | (OMATCH6_avx2[g][0] << 5) | OMATCH5_avx2[b][0]);
                        nmin    =   uint16((OMATCH5_avx2[r][1] << 11) | (OMATCH6_avx2[g][1] << 5) | OMATCH5_avx2[b][1]);
                    }
                    else
                    {
                        const   int     at2r    =   3 * tSumR[j] - tAt1r[j];
                        const   int     at2g    =   3 * tSumG[j] - tAt1g[j];
                        const   int     at2b    =   3 * tSumB[j] - tAt1b[j];
                        const   int     ak      =   tAkku[j];
                        const   int     xx      =   ak >> 16;
                        const   int     yy      =   (ak >> 8) & 0xFF;
                        const   int     xy      =   ak & 0xFF;
                        const   float   f       =   3.0f / 255.0f / float(xx * yy - xy * xy);

                        nmax    =   uint16(quantize5_avx2((tAt1r[j] * yy - at2r * xy) * f) << 11);
                        nmax    |=  uint16(quantize6_avx2((tAt1g[j] * yy - at2g * xy) * f) << 5);
                        nmax    |=  uint16(quantize5_avx2((tAt1b[j] * yy - at2b * xy) * f) << 0);

                        nmin    =   uint16(quantize5_avx2((at2r * xx - tAt1r[j] * xy) * f) << 11);
                        nmin    |=  uint16(quantize6_avx2((at2g * xx - tAt1g[j] * xy) * f) << 5);
                        nmin    |=  uint16(quantize5_avx2((at2b * xx - tAt1b[j] * xy) * f) << 0);
                    }
                    nMax[j] =   int(nmax);
                    nMin[j] =   int(nmin);
                }

                const   __m256i vNewMax =   _mm256_load_si256(reinterpret_cast<const __m256i*>(nMax));
                const   __m256i vNewMin =   _mm256_load_si256(reinterpret_cast<const __m256i*>(nMin));
                const   __m256i sameMax =   _mm256_cmpeq_epi32(vNewMax,vMax);
                const   __m256i sameMin =   _mm256_cmpeq_epi32(vNewMin,vMin);
                const   __m256i changed =   _mm256_andnot_si256(_mm256_and_si256(sameMax,sameMin),kAll);
                const   __m256i act     =   _mm256_and_si256(alive,changed);
                if (_mm256_movemask_epi8(act) == 0)
                {
                    alive   =   zero;
                    break;
                }

                /// 端点变化:用新端点重新展开调色板并匹配(只更新仍然存活的 lane)
                buildPalette(nMax,nMin);
                const   __m256i vNewMatch   =   matchLanes();
                const   __m256i sameEnds    =   _mm256_cmpeq_epi32(vNewMax,vNewMin);
                const   __m256i updMatch    =   _mm256_andnot_si256(sameEnds,act);
                const   __m256i updZero     =   _mm256_and_si256(sameEnds,act);
                vMask   =   selectMask256(updMatch,vNewMatch,selectMask256(updZero,zero,vMask));
                vMax    =   selectMask256(act,vNewMax,vMax);
                vMin    =   selectMask256(act,vNewMin,vMin);
                alive   =   _mm256_and_si256(act,_mm256_andnot_si256(
                              _mm256_or_si256(sameEnds,_mm256_cmpeq_epi32(vNewMatch,lastMask)),kAll));
            }

            /// 10) 端点序修正(端点 0 必须不小于端点 1)与颜色块输出
            const   __m256i lt      =   _mm256_cmpgt_epi32(vMin,vMax);
            const   __m256i oldMax  =   vMax;
            vMax    =   selectMask256(lt,vMin,vMax);
            vMin    =   selectMask256(lt,oldMax,vMin);
            vMask   =   _mm256_xor_si256(vMask,_mm256_and_si256(lt,_mm256_set1_epi32(int(0x55555555u))));

            alignas(32) int     tOutMax[8];
            alignas(32) int     tOutMin[8];
            alignas(32) int     tOutMask[8];
            _mm256_store_si256(reinterpret_cast<__m256i*>(tOutMax),vMax);
            _mm256_store_si256(reinterpret_cast<__m256i*>(tOutMin),vMin);
            _mm256_store_si256(reinterpret_cast<__m256i*>(tOutMask),vMask);
            for (int j = 0; j < 8; ++j)
            {
                uint8*  d   =   dest + dstStride * size_t(perm[j]) + 8;
                d[0]    =   uint8(tOutMax[j]);
                d[1]    =   uint8(tOutMax[j] >> 8);
                d[2]    =   uint8(tOutMin[j]);
                d[3]    =   uint8(tOutMin[j] >> 8);
                const   uint32  mk  =   uint32(tOutMask[j]);
                d[4]    =   uint8(mk);
                d[5]    =   uint8(mk >> 8);
                d[6]    =   uint8(mk >> 16);
                d[7]    =   uint8(mk >> 24);
            }

            /// 11) BC2 显式 4bit alpha:批量抽取 alpha 通道,按 17 量化并打包
            alignas(32) uint8   alpha[128];
            gatherOctChannelAVX2<24>(alpha,src,imgStride);
            for (int j = 0; j < 8; ++j)
                packAlphaNibblesAVX2(dest + dstStride * size_t(j),
                                     _mm_load_si128(reinterpret_cast<const __m128i*>(alpha + j * 16)));
        }

        /// <summary>
        /// AVX2 版取出整幅块对齐图像中的 4x4 块(每两行 32 字节成对搬运)
        /// </summary>
        /// <param name="rgba">块对齐 RGBA8 紧凑图像</param>
        /// <param name="width">图像宽度(4 的倍数)</param>
        /// <param name="bx">块列索引</param>
        /// <param name="by">块行索引</param>
        /// <param name="block">输出 64 字节块</param>
        void    gatherBlockAVX2(const uint8* rgba,uint32 width,uint32 bx,uint32 by,uint8* block)
        {
            const   uint8*  src =   rgba + size_t(by * 4) * width * 4 + size_t(bx) * 16;
            _mm256_store_si256(reinterpret_cast<__m256i*>(block + 0),
                               _mm256_loadu2_m128i(reinterpret_cast<const __m128i*>(src + size_t(1) * width * 4),
                                                   reinterpret_cast<const __m128i*>(src + size_t(0) * width * 4)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(block + 32),
                               _mm256_loadu2_m128i(reinterpret_cast<const __m128i*>(src + size_t(3) * width * 4),
                                                   reinterpret_cast<const __m128i*>(src + size_t(2) * width * 4)));
        }

        /// <summary>
        /// AVX2 版单块编码:布局为 [8B 显式 4bit alpha][8B 颜色块]
        /// </summary>
        /// <param name="block">4x4 RGBA8 块(64 字节)</param>
        /// <param name="out">目标块缓冲(16 字节)</param>
        /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
        void    compressSingleBlockBC2AVX2(const uint8* block,uint8* out,int quality)
        {
            compressColorBlockAVX2(out + 8,block,quality);
            packBC2AlphaAVX2(block,out);
        }
    }

    /// <summary>
    /// 运行时探测 CPU/OS 是否支持 AVX2(结果缓存,后续调用直接返回)
    /// </summary>
    /// <returns>true:可进入 AVX2 入口;false:回退 SSE2 或标量实现</returns>
    bool    bc2Avx2Supported()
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
    /// AVX2 版整图编码:块对齐(宽高均为 4 的倍数)的 RGBA8 图 → BC2 块数据
    /// 每行按 8 块一组做 lane 并行,行内不足一个 oct 的尾块回退单块编码
    /// </summary>
    /// <param name="rgba">块对齐 RGBA8 紧凑图像(行距 width*4)</param>
    /// <param name="width">图像宽度(像素,4 的倍数)</param>
    /// <param name="height">图像高度(像素,4 的倍数)</param>
    /// <param name="out">目标块缓冲(每块 16 字节)</param>
    /// <param name="quality">质量参数,&gt;=160 启用双轮端点细化</param>
    void    compressImageBC2AVX2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        const   uint32      bw      =   width / 4;
        const   uint32      bh      =   height / 4;
        const   uint32      blkByte =   FEBc2::BLOCK_BYTES;
        const   uint32      rowBytes    =   width * 4;

        alignas(32) uint8   block[64];
        for (uint32 by = 0; by < bh; ++by)
        {
            const   uint8*  row =   rgba + size_t(by * 4) * rowBytes;
            uint32          bx  =   0;
            for (; bx + 8 <= bw; bx += 8)
            {
                compressBC2OctAVX2(out + (size_t(by) * bw + bx) * blkByte,blkByte,
                                   row + size_t(bx) * 16,rowBytes,quality);
            }
            for (; bx < bw; ++bx)
            {
                gatherBlockAVX2(rgba,width,bx,by,block);
                compressSingleBlockBC2AVX2(block,out + (size_t(by) * bw + bx) * blkByte,quality);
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
