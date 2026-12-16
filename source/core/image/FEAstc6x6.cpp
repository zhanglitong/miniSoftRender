// ============================================================================
// FEAstc6x6 - ASTC 6x6 块压缩/解压缩(自研实现,不依赖 libktx / astcenc)
//
// 本文件与 FEAstc6x6.cpp / FEAstc8x8.cpp 相互独立:量化表、位流读写、
// 块模式解析、分区解码、编码器全部自带一份,块尺寸差异只体现为本文件顶部
// 的 k_blockWidth / k_blockHeight 等常量。
//
// 解码:按 ASTC LDR 规范实现完整 2D 块模式(void-extent 常色块、1~4 分区、
//       双平面权重、全部 LDR CEM、权重网格截断精度双线性上采样),
//       位排布与 astcenc 一致,故对 libktx 编码的块逐像素一致;
//       非法块返回 false 由调用方写 error color,HDR 块输出 error color。
//
// 编码:单分区 + 端点优化的快速编码器
//       - 端点初值:块内最远点对(避免主元分析的特征分解)
//       - 端点细化:给定(量化后的)权重做逐通道最小二乘,迭代 2 轮
//       - 权重:4x4 网格 + QUANT_16(16 级,4bit 纯位打包,64bit)
//       - 端点量化级别按剩余位预算自动选择,规则与解码端完全一致,
//         保证编码端写出的级别就是解码端将要读出的级别
//       - 整块同色时写 void-extent 常色块(无损)
// ============================================================================

#include    "FEAstc6x6.h"

#include    <cstring>
#include    <cmath>

#if defined(FEASTC6X6_SSE2_AVAILABLE)
    #include    <emmintrin.h>
#endif

#if defined(FEASTC6X6_AVX2_AVAILABLE)
    #include    <immintrin.h>
#endif

namespace   FE
{
#if defined(FEASTC6X6_AVX2_AVAILABLE)
    // ----------------------------------------------------------------------
    // AVX2 内核与运行期探测:定义在本文件的 AVX2 段
    // (该段用 pragma GCC target 局部开启指令集,未探测到 AVX2 时本模块不会调用它们)
    // ----------------------------------------------------------------------
    bool    astc6x6Avx2Supported();
    bool    astc6x6Avx2SameColor(const uint8* rgba);
    bool    astc6x6Avx2Opaque(const uint8* rgba);
    void    astc6x6Avx2FarthestPair(const uint8* rgba,int chans,int& bestA,int& bestB,int& bestD);
    void    astc6x6Avx2QuantizeGrid(const int* vals,int* idx);
    void    astc6x6Avx2RefineEndpoints(const uint8* rgba,int chans,const int* tw,
                                       double a,double b,double c,double* ep0,double* ep1);
    // 4 块合批:一个块占一个双精度通道(端点 / 权重索引均按 [块通道][元素] 排布)
    void    astc6x6Avx2FitRefineBatch(const uint8* const* rgba,const int* chans,
                                      double* ep0,double* ep1,int* wIdx,int* wVal);
    void    astc6x6Avx2FitBatch(const uint8* const* rgba,const int* chans,
                                const double* ep0,const double* ep1,int* wIdx,int* wVal);
#endif

    namespace
    {
        // ------------------------------------------------------------------
        // 块尺寸与编码器配置(唯一与块尺寸相关的部分)
        // ------------------------------------------------------------------
        /// 块宽 / 块高(texel)
        constexpr   int     k_blockWidth    =   6;
        constexpr   int     k_blockHeight   =   6;
        /// 每块 texel 数
        constexpr   int     k_texelCount    =   k_blockWidth * k_blockHeight;
        /// 权重网格尺寸(编码器固定 4x4,解码端按块内实际网格工作)
        constexpr   int     k_gridWidth     =   4;
        constexpr   int     k_gridHeight    =   4;
        constexpr   int     k_gridCount     =   k_gridWidth * k_gridHeight;
        /// 编码器权重量化级别:8 = QUANT_16(16 级,每值 4bit,共 64bit)
        constexpr   int     k_weightLevel   =   8;
        /// 块模式位(bits0..10):4x4 权重网格 + QUANT_16 + 单平面
        constexpr   int     k_blockMode     =   0x242;
        /// 权重位流长度
        constexpr   int     k_weightBits    =   k_gridCount * 4;

        // ------------------------------------------------------------------
        // ASTC 规范表:权重反量化(0..64 刻度)
        // 行 = 权重量化级别 0..11(QUANT_2 / 3 / 4 / 5 / 6 / 8 / 10 / 12 /
        //      16 / 20 / 24 / 32),每行有效项数见 k_weightCount
        // ------------------------------------------------------------------
        const   uint8   k_weightUnquant[12][32] =
        {
            {   0, 64 },
            {   0, 32, 64 },
            {   0, 21, 43, 64 },
            {   0, 16, 32, 48, 64 },
            {   0, 64, 12, 52, 25, 39 },
            {   0,  9, 18, 27, 37, 46, 55, 64 },
            {   0, 64,  7, 57, 14, 50, 21, 43, 28, 36 },
            {   0, 64, 17, 47,  5, 59, 23, 41, 11, 53, 28, 36 },
            {   0,  4,  8, 12, 17, 21, 25, 29, 35, 39, 43, 47, 52, 56, 60, 64 },
            {   0, 64, 16, 48,  3, 61, 19, 45,  6, 58, 23, 41,  9, 55, 26, 38, 13, 51, 29, 35 },
            {   0, 64,  8, 56, 16, 48, 24, 40,  2, 62, 11, 53, 19, 45, 27, 37,  5, 59, 13, 51,
                22, 42, 30, 34 },
            {   0,  2,  4,  6,  8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 34, 36, 38, 40,
                42, 44, 46, 48, 50, 52, 54, 56, 58, 60, 62, 64 },
        };
        /// 每个权重级别有效项数
        const   int     k_weightCount[12]   =   { 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32 };

        /// 端点(颜色)反量化表:级别 4..20 依次为 QUANT_6..QUANT_256
        const   uint8   k_eqQuant6[6]   =   { 0, 255, 51, 204, 102, 153 };
        const   uint8   k_eqQuant8[8]   =   { 0, 36, 73, 109, 146, 182, 219, 255 };
        const   uint8   k_eqQuant10[10] =   { 0, 255, 28, 227, 56, 199, 84, 171, 113, 142 };
        const   uint8   k_eqQuant12[12] =   { 0, 255, 69, 186, 23, 232, 92, 163, 46, 209, 116, 139 };
        const   uint8   k_eqQuant16[16] =   { 0, 17, 34, 51, 68, 85, 102, 119,
                                              136, 153, 170, 187, 204, 221, 238, 255 };
        const   uint8   k_eqQuant20[20] =   { 0, 255, 67, 188, 13, 242, 80, 175, 27, 228,
                                              94, 161, 40, 215, 107, 148, 54, 201, 121, 134 };
        const   uint8   k_eqQuant24[24] =   { 0, 255, 33, 222, 66, 189, 99, 156, 11, 244, 44, 211,
                                              77, 178, 110, 145, 22, 233, 55, 200, 88, 167, 121, 134 };
        const   uint8   k_eqQuant32[32] =   { 0, 8, 16, 24, 33, 41, 49, 57, 66, 74, 82, 90, 99, 107, 115, 123,
                                              132, 140, 148, 156, 165, 173, 181, 189, 198, 206, 214, 222,
                                              231, 239, 247, 255 };
        const   uint8   k_eqQuant40[40] =   { 0, 255, 32, 223, 65, 190, 97, 158, 6, 249, 39, 216, 71, 184,
                                              104, 151, 13, 242, 45, 210, 78, 177, 110, 145, 19, 236, 52, 203,
                                              84, 171, 117, 138, 26, 229, 58, 197, 91, 164, 123, 132 };
        const   uint8   k_eqQuant48[48] =   { 0, 255, 16, 239, 32, 223, 48, 207, 65, 190, 81, 174, 97, 158,
                                              113, 142, 5, 250, 21, 234, 38, 217, 54, 201, 70, 185, 86, 169,
                                              103, 152, 119, 136, 11, 244, 27, 228, 43, 212, 59, 196, 76, 179,
                                              92, 163, 108, 147, 124, 131 };
        const   uint8   k_eqQuant64[64] =
        {
            0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60,
            65, 69, 73, 77, 81, 85, 89, 93, 97, 101, 105, 109, 113, 117, 121, 125,
            130, 134, 138, 142, 146, 150, 154, 158, 162, 166, 170, 174, 178, 182, 186, 190,
            195, 199, 203, 207, 211, 215, 219, 223, 227, 231, 235, 239, 243, 247, 251, 255
        };
        const   uint8   k_eqQuant80[80] =
        {
            0, 255, 16, 239, 32, 223, 48, 207, 64, 191, 80, 175, 96, 159, 112, 143,
            3, 252, 19, 236, 35, 220, 51, 204, 67, 188, 83, 172, 100, 155, 116, 139,
            6, 249, 22, 233, 38, 217, 54, 201, 71, 184, 87, 168, 103, 152, 119, 136,
            9, 246, 25, 230, 42, 213, 58, 197, 74, 181, 90, 165, 106, 149, 122, 133,
            13, 242, 29, 226, 45, 210, 61, 194, 77, 178, 93, 162, 109, 146, 125, 130
        };
        const   uint8   k_eqQuant96[96] =
        {
            0, 255, 8, 247, 16, 239, 24, 231, 32, 223, 40, 215, 48, 207, 56, 199,
            64, 191, 72, 183, 80, 175, 88, 167, 96, 159, 104, 151, 112, 143, 120, 135,
            2, 253, 10, 245, 18, 237, 26, 229, 35, 220, 43, 212, 51, 204, 59, 196,
            67, 188, 75, 180, 83, 172, 91, 164, 99, 156, 107, 148, 115, 140, 123, 132,
            5, 250, 13, 242, 21, 234, 29, 226, 37, 218, 45, 210, 53, 202, 61, 194,
            70, 185, 78, 177, 86, 169, 94, 161, 102, 153, 110, 145, 118, 137, 126, 129
        };
        const   uint8   k_eqQuant128[128] =
        {
            0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30,
            32, 34, 36, 38, 40, 42, 44, 46, 48, 50, 52, 54, 56, 58, 60, 62,
            64, 66, 68, 70, 72, 74, 76, 78, 80, 82, 84, 86, 88, 90, 92, 94,
            96, 98, 100, 102, 104, 106, 108, 110, 112, 114, 116, 118, 120, 122, 124, 126,
            129, 131, 133, 135, 137, 139, 141, 143, 145, 147, 149, 151, 153, 155, 157, 159,
            161, 163, 165, 167, 169, 171, 173, 175, 177, 179, 181, 183, 185, 187, 189, 191,
            193, 195, 197, 199, 201, 203, 205, 207, 209, 211, 213, 215, 217, 219, 221, 223,
            225, 227, 229, 231, 233, 235, 237, 239, 241, 243, 245, 247, 249, 251, 253, 255
        };
        const   uint8   k_eqQuant160[160] =
        {
            0, 255, 8, 247, 16, 239, 24, 231, 32, 223, 40, 215, 48, 207, 56, 199,
            64, 191, 72, 183, 80, 175, 88, 167, 96, 159, 104, 151, 112, 143, 120, 135,
            1, 254, 9, 246, 17, 238, 25, 230, 33, 222, 41, 214, 49, 206, 57, 198,
            65, 190, 73, 182, 81, 174, 89, 166, 97, 158, 105, 150, 113, 142, 121, 134,
            3, 252, 11, 244, 19, 236, 27, 228, 35, 220, 43, 212, 51, 204, 59, 196,
            67, 188, 75, 180, 83, 172, 91, 164, 99, 156, 107, 148, 115, 140, 123, 132,
            4, 251, 12, 243, 20, 235, 28, 227, 36, 219, 44, 211, 52, 203, 60, 195,
            68, 187, 76, 179, 84, 171, 92, 163, 100, 155, 108, 147, 116, 139, 124, 131,
            6, 249, 14, 241, 22, 233, 30, 225, 38, 217, 46, 209, 54, 201, 62, 193,
            70, 185, 78, 177, 86, 169, 94, 161, 102, 153, 110, 145, 118, 137, 126, 129
        };
        const   uint8   k_eqQuant192[192] =
        {
            0, 255, 4, 251, 8, 247, 12, 243, 16, 239, 20, 235, 24, 231, 28, 227,
            32, 223, 36, 219, 40, 215, 44, 211, 48, 207, 52, 203, 56, 199, 60, 195,
            64, 191, 68, 187, 72, 183, 76, 179, 80, 175, 84, 171, 88, 167, 92, 163,
            96, 159, 100, 155, 104, 151, 108, 147, 112, 143, 116, 139, 120, 135, 124, 131,
            1, 254, 5, 250, 9, 246, 13, 242, 17, 238, 21, 234, 25, 230, 29, 226,
            33, 222, 37, 218, 41, 214, 45, 210, 49, 206, 53, 202, 57, 198, 61, 194,
            65, 190, 69, 186, 73, 182, 77, 178, 81, 174, 85, 170, 89, 166, 93, 162,
            97, 158, 101, 154, 105, 150, 109, 146, 113, 142, 117, 138, 121, 134, 125, 130,
            2, 253, 6, 249, 10, 245, 14, 241, 18, 237, 22, 233, 26, 229, 30, 225,
            34, 221, 38, 217, 42, 213, 46, 209, 50, 205, 54, 201, 58, 197, 62, 193,
            66, 189, 70, 185, 74, 181, 78, 177, 82, 173, 86, 169, 90, 165, 94, 161,
            98, 157, 102, 153, 106, 149, 110, 145, 114, 141, 118, 137, 122, 133, 126, 129
        };
        const   uint8   k_eqQuant256[256] =
        {
            0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
            16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
            32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47,
            48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63,
            64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
            80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95,
            96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111,
            112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127,
            128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143,
            144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159,
            160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175,
            176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191,
            192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207,
            208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223,
            224, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239,
            240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255
        };
        /// 级别 4..20 对应的端点反量化表
        const   uint8*  k_eqTable[21]   =
        {
            nullptr, nullptr, nullptr, nullptr,
            k_eqQuant6,  k_eqQuant8,  k_eqQuant10, k_eqQuant12, k_eqQuant16,
            k_eqQuant20, k_eqQuant24, k_eqQuant32, k_eqQuant40, k_eqQuant48,
            k_eqQuant64, k_eqQuant80, k_eqQuant96, k_eqQuant128, k_eqQuant160,
            k_eqQuant192, k_eqQuant256
        };
        /// 级别 4..20 对应的端点量化级数
        const   int     k_eqCount[21]   =
        {
            0, 0, 0, 0,
            6, 8, 10, 12, 16, 20, 24, 32, 40, 48, 64, 80, 96, 128, 160, 192, 256
        };

        /// trit 五元组查表(打包值 → 5 个 trit)
        const   uint8   k_trits[256][5] =
        {
            {0,0,0,0,0},{1,0,0,0,0},{2,0,0,0,0},{0,0,2,0,0},{0,1,0,0,0},{1,1,0,0,0},{2,1,0,0,0},{1,0,2,0,0},
            {0,2,0,0,0},{1,2,0,0,0},{2,2,0,0,0},{2,0,2,0,0},{0,2,2,0,0},{1,2,2,0,0},{2,2,2,0,0},{2,0,2,0,0},
            {0,0,1,0,0},{1,0,1,0,0},{2,0,1,0,0},{0,1,2,0,0},{0,1,1,0,0},{1,1,1,0,0},{2,1,1,0,0},{1,1,2,0,0},
            {0,2,1,0,0},{1,2,1,0,0},{2,2,1,0,0},{2,1,2,0,0},{0,0,0,2,2},{1,0,0,2,2},{2,0,0,2,2},{0,0,2,2,2},
            {0,0,0,1,0},{1,0,0,1,0},{2,0,0,1,0},{0,0,2,1,0},{0,1,0,1,0},{1,1,0,1,0},{2,1,0,1,0},{1,0,2,1,0},
            {0,2,0,1,0},{1,2,0,1,0},{2,2,0,1,0},{2,0,2,1,0},{0,2,2,1,0},{1,2,2,1,0},{2,2,2,1,0},{2,0,2,1,0},
            {0,0,1,1,0},{1,0,1,1,0},{2,0,1,1,0},{0,1,2,1,0},{0,1,1,1,0},{1,1,1,1,0},{2,1,1,1,0},{1,1,2,1,0},
            {0,2,1,1,0},{1,2,1,1,0},{2,2,1,1,0},{2,1,2,1,0},{0,1,0,2,2},{1,1,0,2,2},{2,1,0,2,2},{1,0,2,2,2},
            {0,0,0,2,0},{1,0,0,2,0},{2,0,0,2,0},{0,0,2,2,0},{0,1,0,2,0},{1,1,0,2,0},{2,1,0,2,0},{1,0,2,2,0},
            {0,2,0,2,0},{1,2,0,2,0},{2,2,0,2,0},{2,0,2,2,0},{0,2,2,2,0},{1,2,2,2,0},{2,2,2,2,0},{2,0,2,2,0},
            {0,0,1,2,0},{1,0,1,2,0},{2,0,1,2,0},{0,1,2,2,0},{0,1,1,2,0},{1,1,1,2,0},{2,1,1,2,0},{1,1,2,2,0},
            {0,2,1,2,0},{1,2,1,2,0},{2,2,1,2,0},{2,1,2,2,0},{0,2,0,2,2},{1,2,0,2,2},{2,2,0,2,2},{2,0,2,2,2},
            {0,0,0,0,2},{1,0,0,0,2},{2,0,0,0,2},{0,0,2,0,2},{0,1,0,0,2},{1,1,0,0,2},{2,1,0,0,2},{1,0,2,0,2},
            {0,2,0,0,2},{1,2,0,0,2},{2,2,0,0,2},{2,0,2,0,2},{0,2,2,0,2},{1,2,2,0,2},{2,2,2,0,2},{2,0,2,0,2},
            {0,0,1,0,2},{1,0,1,0,2},{2,0,1,0,2},{0,1,2,0,2},{0,1,1,0,2},{1,1,1,0,2},{2,1,1,0,2},{1,1,2,0,2},
            {0,2,1,0,2},{1,2,1,0,2},{2,2,1,0,2},{2,1,2,0,2},{0,2,2,2,2},{1,2,2,2,2},{2,2,2,2,2},{2,0,2,2,2},
            {0,0,0,0,1},{1,0,0,0,1},{2,0,0,0,1},{0,0,2,0,1},{0,1,0,0,1},{1,1,0,0,1},{2,1,0,0,1},{1,0,2,0,1},
            {0,2,0,0,1},{1,2,0,0,1},{2,2,0,0,1},{2,0,2,0,1},{0,2,2,0,1},{1,2,2,0,1},{2,2,2,0,1},{2,0,2,0,1},
            {0,0,1,0,1},{1,0,1,0,1},{2,0,1,0,1},{0,1,2,0,1},{0,1,1,0,1},{1,1,1,0,1},{2,1,1,0,1},{1,1,2,0,1},
            {0,2,1,0,1},{1,2,1,0,1},{2,2,1,0,1},{2,1,2,0,1},{0,0,1,2,2},{1,0,1,2,2},{2,0,1,2,2},{0,1,2,2,2},
            {0,0,0,1,1},{1,0,0,1,1},{2,0,0,1,1},{0,0,2,1,1},{0,1,0,1,1},{1,1,0,1,1},{2,1,0,1,1},{1,0,2,1,1},
            {0,2,0,1,1},{1,2,0,1,1},{2,2,0,1,1},{2,0,2,1,1},{0,2,2,1,1},{1,2,2,1,1},{2,2,2,1,1},{2,0,2,1,1},
            {0,0,1,1,1},{1,0,1,1,1},{2,0,1,1,1},{0,1,2,1,1},{0,1,1,1,1},{1,1,1,1,1},{2,1,1,1,1},{1,1,2,1,1},
            {0,2,1,1,1},{1,2,1,1,1},{2,2,1,1,1},{2,1,2,1,1},{0,1,1,2,2},{1,1,1,2,2},{2,1,1,2,2},{1,1,2,2,2},
            {0,0,0,2,1},{1,0,0,2,1},{2,0,0,2,1},{0,0,2,2,1},{0,1,0,2,1},{1,1,0,2,1},{2,1,0,2,1},{1,0,2,2,1},
            {0,2,0,2,1},{1,2,0,2,1},{2,2,0,2,1},{2,0,2,2,1},{0,2,2,2,1},{1,2,2,2,1},{2,2,2,2,1},{2,0,2,2,1},
            {0,0,1,2,1},{1,0,1,2,1},{2,0,1,2,1},{0,1,2,2,1},{0,1,1,2,1},{1,1,1,2,1},{2,1,1,2,1},{1,1,2,2,1},
            {0,2,1,2,1},{1,2,1,2,1},{2,2,1,2,1},{2,1,2,2,1},{0,2,1,2,2},{1,2,1,2,2},{2,2,1,2,2},{2,1,2,2,2},
            {0,0,0,1,2},{1,0,0,1,2},{2,0,0,1,2},{0,0,2,1,2},{0,1,0,1,2},{1,1,0,1,2},{2,1,0,1,2},{1,0,2,1,2},
            {0,2,0,1,2},{1,2,0,1,2},{2,2,0,1,2},{2,0,2,1,2},{0,2,2,1,2},{1,2,2,1,2},{2,2,2,1,2},{2,0,2,1,2},
            {0,0,1,1,2},{1,0,1,1,2},{2,0,1,1,2},{0,1,2,1,2},{0,1,1,1,2},{1,1,1,1,2},{2,1,1,1,2},{1,1,2,1,2},
            {0,2,1,1,2},{1,2,1,1,2},{2,2,1,1,2},{2,1,2,1,2},{0,2,2,2,2},{1,2,2,2,2},{2,2,2,2,2},{2,1,2,2,2}
        };
        /// quint 三元组查表(打包值 → 3 个 quint)
        const   uint8   k_quints[128][3]    =
        {
            {0,0,0},{1,0,0},{2,0,0},{3,0,0},{4,0,0},{0,4,0},{4,4,0},{4,4,4},
            {0,1,0},{1,1,0},{2,1,0},{3,1,0},{4,1,0},{1,4,0},{4,4,1},{4,4,4},
            {0,2,0},{1,2,0},{2,2,0},{3,2,0},{4,2,0},{2,4,0},{4,4,2},{4,4,4},
            {0,3,0},{1,3,0},{2,3,0},{3,3,0},{4,3,0},{3,4,0},{4,4,3},{4,4,4},
            {0,0,1},{1,0,1},{2,0,1},{3,0,1},{4,0,1},{0,4,1},{4,0,4},{0,4,4},
            {0,1,1},{1,1,1},{2,1,1},{3,1,1},{4,1,1},{1,4,1},{4,1,4},{1,4,4},
            {0,2,1},{1,2,1},{2,2,1},{3,2,1},{4,2,1},{2,4,1},{4,2,4},{2,4,4},
            {0,3,1},{1,3,1},{2,3,1},{3,3,1},{4,3,1},{3,4,1},{4,3,4},{3,4,4},
            {0,0,2},{1,0,2},{2,0,2},{3,0,2},{4,0,2},{0,4,2},{2,0,4},{3,0,4},
            {0,1,2},{1,1,2},{2,1,2},{3,1,2},{4,1,2},{1,4,2},{2,1,4},{3,1,4},
            {0,2,2},{1,2,2},{2,2,2},{3,2,2},{4,2,2},{2,4,2},{2,2,4},{3,2,4},
            {0,3,2},{1,3,2},{2,3,2},{3,3,2},{4,3,2},{3,4,2},{2,3,4},{3,3,4},
            {0,0,3},{1,0,3},{2,0,3},{3,0,3},{4,0,3},{0,4,3},{0,0,4},{1,0,4},
            {0,1,3},{1,1,3},{2,1,3},{3,1,3},{4,1,3},{1,4,3},{0,1,4},{1,1,4},
            {0,2,3},{1,2,3},{2,2,3},{3,2,3},{4,2,3},{2,4,3},{0,2,4},{1,2,4},
            {0,3,3},{1,3,3},{2,3,3},{3,3,3},{4,3,3},{3,4,3},{0,3,4},{1,3,4}
        };

        // ------------------------------------------------------------------
        // 基础工具
        // ------------------------------------------------------------------
        /// <summary>
        /// 整数夹取到 [lo, hi]
        /// </summary>
        inline  int     clampInt(int v,int lo,int hi)
        {
            return  v < lo ? lo : (v > hi ? hi : v);
        }

        /// <summary>
        /// 浮点夹取到 [lo, hi]
        /// </summary>
        inline  double  clampDouble(double v,double lo,double hi)
        {
            return  v < lo ? lo : (v > hi ? hi : v);
        }

        /// <summary>
        /// 字节内位反转
        /// </summary>
        inline  uint8   bitReverse8(uint8 v)
        {
            v   =   uint8(((v & 0xF0u) >> 4) | ((v & 0x0Fu) << 4));
            v   =   uint8(((v & 0xCCu) >> 2) | ((v & 0x33u) << 2));
            v   =   uint8(((v & 0xAAu) >> 1) | ((v & 0x55u) << 1));
            return  v;
        }

        /// <summary>
        /// little-endian 位流读取
        /// </summary>
        /// <param name="data">位流起点</param>
        /// <param name="count">位数(0..16)</param>
        /// <param name="offset">起始位偏移</param>
        /// <returns>读出的无符号值</returns>
        inline  int     readBits(const uint8* data,int count,int offset)
        {
            int     v   =   0;
            for (int i = 0; i < count; ++i)
            {
                int     bit =   offset + i;
                v       |=  ((data[bit >> 3] >> (bit & 7)) & 1) << i;
            }
            return  v;
        }

        /// <summary>
        /// little-endian 位流写入(只写 count 位,其余位保持不变)
        /// </summary>
        /// <param name="data">位流起点</param>
        /// <param name="value">待写入值(低 count 位有效)</param>
        /// <param name="count">位数</param>
        /// <param name="offset">起始位偏移</param>
        inline  void    writeBits(uint8* data,uint32 value,int count,int offset)
        {
            for (int i = 0; i < count; ++i)
            {
                int     bit =   offset + i;
                uint8   msk =   uint8(1u << (bit & 7));
                if ((value >> i) & 1u)  { data[bit >> 3] |=  msk; }
                else                    { data[bit >> 3] &=  uint8(~msk); }
            }
        }

        /// <summary>
        /// 量化级别 → {每值位数, 是否含 trit, 是否含 quint}
        /// </summary>
        /// <param name="level">量化级别 0..20(QUANT_2..QUANT_256)</param>
        /// <param name="bits">输出:每值位宽</param>
        /// <param name="trits">输出:是否带 trit 包</param>
        /// <param name="quints">输出:是否带 quint 包</param>
        inline  void    btqOfLevel(int level,int& bits,bool& trits,bool& quints)
        {
            static const int    k_bits[21]  =   { 1,0,2,0,1,3,1,2,4,2,3,5,3,4,6,4,5,7,5,6,8 };
            bits    =   k_bits[level];
            trits   =   (level == 1 || level == 4 || level == 7 || level == 10 ||
                         level == 13 || level == 16 || level == 19);
            quints  =   (level == 3 || level == 6 || level == 9 || level == 12 ||
                         level == 15 || level == 18);
        }

        /// <summary>
        /// 整数序列(ISE)总位数
        /// </summary>
        /// <param name="count">序列长度</param>
        /// <param name="level">量化级别</param>
        /// <returns>位数</returns>
        inline  int     iseBitCount(int count,int level)
        {
            int     bits; bool trits, quints;
            btqOfLevel(level, bits, trits, quints);
            if (trits)  { return  count * bits + (8 * count + 4) / 5; }
            if (quints) { return  count * bits + (7 * count + 2) / 3; }
            return  count * bits;
        }

        /// <summary>
        /// 整数序列解码(ISE):从 bitOffset 起解 count 个值
        /// </summary>
        /// <param name="level">量化级别</param>
        /// <param name="count">序列长度</param>
        /// <param name="data">位流</param>
        /// <param name="out">输出值(每个 &lt; 量化级数)</param>
        /// <param name="bitOffset">起始位偏移</param>
        inline  void    decodeIse(int level,int count,const uint8* data,uint8* out,int bitOffset)
        {
            int     bits; bool trits, quints;
            btqOfLevel(level, bits, trits, quints);

            uint8   tqBlocks[24]    =   { 0 };
            uint8   results[64]     =   { 0 };
            int     lcounter    =   0;
            int     hcounter    =   0;

            for (int i = 0; i < count; ++i)
            {
                results[i]  =   uint8(readBits(data, bits, bitOffset));
                bitOffset   +=  bits;
                if (trits)
                {
                    static const uint8  toRead[5]   =   { 2, 2, 1, 2, 1 };
                    static const uint8  shift[5]    =   { 0, 2, 4, 5, 7 };
                    static const uint8  nextL[5]    =   { 1, 2, 3, 4, 0 };
                    static const uint8  hIncr[5]    =   { 0, 0, 0, 0, 1 };
                    int     t   =   readBits(data, toRead[lcounter], bitOffset);
                    bitOffset   +=  toRead[lcounter];
                    tqBlocks[hcounter]  |=  uint8(t << shift[lcounter]);
                    hcounter    +=  hIncr[lcounter];
                    lcounter    =   nextL[lcounter];
                }
                if (quints)
                {
                    static const uint8  toRead[3]   =   { 3, 2, 2 };
                    static const uint8  shift[3]    =   { 0, 3, 5 };
                    static const uint8  nextL[3]    =   { 1, 2, 0 };
                    static const uint8  hIncr[3]    =   { 0, 0, 1 };
                    int     t   =   readBits(data, toRead[lcounter], bitOffset);
                    bitOffset   +=  toRead[lcounter];
                    tqBlocks[hcounter]  |=  uint8(t << shift[lcounter]);
                    hcounter    +=  hIncr[lcounter];
                    lcounter    =   nextL[lcounter];
                }
            }
            if (trits)
            {
                int     blocks  =   (count + 4) / 5;
                for (int i = 0; i < blocks; ++i)
                {
                    const   uint8*  tr  =   k_trits[tqBlocks[i] & 255];
                    for (int j = 0; j < 5; ++j) { results[5 * i + j] |= uint8(tr[j] << bits); }
                }
            }
            if (quints)
            {
                int     blocks  =   (count + 2) / 3;
                for (int i = 0; i < blocks; ++i)
                {
                    const   uint8*  qu  =   k_quints[tqBlocks[i] & 127];
                    for (int j = 0; j < 3; ++j) { results[3 * i + j] |= uint8(qu[j] << bits); }
                }
            }
            for (int i = 0; i < count; ++i) { out[i] = results[i]; }
        }

        /// <summary>
        /// trit / quint 组合 → 打包字节的反映射表
        /// 由本文件的解码表反推:保证"编码端写入的打包值"一定能被解码端
        /// 还原成期望的 trit/quint 组合(因此不需要依赖外部表)
        /// </summary>
        struct  IsePackTables
        {
            uint8   tritPack[243];
            uint8   quintPack[125];

            IsePackTables()
            {
                for (int i = 0; i < 243; ++i)   { tritPack[i]    =   0; }
                for (int i = 0; i < 125; ++i)   { quintPack[i]   =   0; }
                bool    tritSeen[243]   =   { false };
                bool    quintSeen[125]  =   { false };
                for (int p = 0; p < 256; ++p)
                {
                    const   uint8*  tr  =   k_trits[p];
                    if (tr[0] <= 2 && tr[1] <= 2 && tr[2] <= 2 && tr[3] <= 2 && tr[4] <= 2)
                    {
                        int     key =   tr[0] + 3 * tr[1] + 9 * tr[2] + 27 * tr[3] + 81 * tr[4];
                        if (!tritSeen[key]) { tritSeen[key] = true; tritPack[key] = uint8(p); }
                    }
                }
                for (int p = 0; p < 128; ++p)
                {
                    const   uint8*  qu  =   k_quints[p];
                    if (qu[0] <= 4 && qu[1] <= 4 && qu[2] <= 4)
                    {
                        int     key =   qu[0] + 5 * qu[1] + 25 * qu[2];
                        if (!quintSeen[key]) { quintSeen[key] = true; quintPack[key] = uint8(p); }
                    }
                }
            }
        };

        /// <summary>
        /// 取 trit/quint 反映射表(函数内静态对象,首次调用时构建)
        /// </summary>
        const   IsePackTables&  packTables()
        {
            static  const   IsePackTables   k_tables;
            return  k_tables;
        }

        /// <summary>
        /// 整数序列编码(ISE):按解码端相同的位交织顺序写入
        /// </summary>
        /// <param name="level">量化级别</param>
        /// <param name="count">序列长度</param>
        /// <param name="values">输入值(每个 &lt; 量化级数)</param>
        /// <param name="data">目标位流(调用方保证低位已清零)</param>
        /// <param name="bitOffset">起始位偏移</param>
        void    encodeIse(int level,int count,const uint8* values,uint8* data,int bitOffset)
        {
            int     bits; bool trits, quints;
            btqOfLevel(level, bits, trits, quints);
            const   uint32  mask    =   (1u << bits) - 1u;
            const   IsePackTables&  tbl =   packTables();

            if (trits)
            {
                static const int    toWrite[5]  =   { 2, 2, 1, 2, 1 };
                static const int    shift[5]    =   { 0, 2, 4, 5, 7 };
                int     i   =   0;
                while (i < count)
                {
                    int     group   =   (count - i) < 5 ? (count - i) : 5;
                    int     t[5]    =   { 0, 0, 0, 0, 0 };
                    for (int k = 0; k < group; ++k) { t[k] = values[i + k] >> bits; }
                    int     key =   t[0] + 3 * t[1] + 9 * t[2] + 27 * t[3] + 81 * t[4];
                    uint32  packed  =   tbl.tritPack[key];
                    for (int k = 0; k < group; ++k)
                    {
                        uint32  chunk   =   (packed >> shift[k]) & ((1u << toWrite[k]) - 1u);
                        writeBits(data, (uint32(values[i + k]) & mask) | (chunk << bits),
                                  bits + toWrite[k], bitOffset);
                        bitOffset   +=  bits + toWrite[k];
                    }
                    i   +=  group;
                }
            }
            else if (quints)
            {
                static const int    toWrite[3]  =   { 3, 2, 2 };
                static const int    shift[3]    =   { 0, 3, 5 };
                int     i   =   0;
                while (i < count)
                {
                    int     group   =   (count - i) < 3 ? (count - i) : 3;
                    int     q[3]    =   { 0, 0, 0 };
                    for (int k = 0; k < group; ++k) { q[k] = values[i + k] >> bits; }
                    int     key =   q[0] + 5 * q[1] + 25 * q[2];
                    uint32  packed  =   tbl.quintPack[key];
                    for (int k = 0; k < group; ++k)
                    {
                        uint32  chunk   =   (packed >> shift[k]) & ((1u << toWrite[k]) - 1u);
                        writeBits(data, (uint32(values[i + k]) & mask) | (chunk << bits),
                                  bits + toWrite[k], bitOffset);
                        bitOffset   +=  bits + toWrite[k];
                    }
                    i   +=  group;
                }
            }
            else
            {
                for (int i = 0; i < count; ++i)
                {
                    writeBits(data, uint32(values[i]) & mask, bits, bitOffset);
                    bitOffset   +=  bits;
                }
            }
        }

        // ------------------------------------------------------------------
        // 解码:块模式 / 分区 / 端点
        // ------------------------------------------------------------------
        /// <summary>
        /// 2D 块模式解码
        /// </summary>
        /// <param name="blockMode">块模式位(bits0..10)</param>
        /// <param name="xw">输出:权重网格宽</param>
        /// <param name="yw">输出:权重网格高</param>
        /// <param name="dual">输出:是否双平面权重</param>
        /// <param name="quantLevel">输出:权重量化级别</param>
        /// <param name="weightBits">输出:权重量化数据位数</param>
        /// <returns>true:合法;false:void-extent 或非法模式</returns>
        bool    blockMode2d(int blockMode,int& xw,int& yw,bool& dual,int& quantLevel,int& weightBits)
        {
            if ((blockMode & 0x1FF) == 0x1FC) { return  false; }

            int     baseQuant   =   (blockMode >> 4) & 1;
            int     H   =   (blockMode >> 9) & 1;
            int     D   =   (blockMode >> 10) & 1;
            int     A   =   (blockMode >> 5) & 0x3;

            xw  =   0;
            yw  =   0;
            if ((blockMode & 3) != 0)
            {
                baseQuant   |=  (blockMode & 3) << 1;
                int     B   =   (blockMode >> 7) & 3;
                switch ((blockMode >> 2) & 3)
                {
                case 0:     xw = B + 4;     yw = A + 2;     break;
                case 1:     xw = B + 8;     yw = A + 2;     break;
                case 2:     xw = A + 2;     yw = B + 8;     break;
                default:
                    B   &=  1;
                    if (blockMode & 0x100)  { xw = B + 2;   yw = A + 2; }
                    else                    { xw = A + 2;   yw = B + 6; }
                    break;
                }
            }
            else
            {
                baseQuant   |=  ((blockMode >> 2) & 3) << 1;
                if (((blockMode >> 2) & 3) == 0) { return  false; }
                int     B   =   (blockMode >> 9) & 3;
                switch ((blockMode >> 7) & 3)
                {
                case 0:     xw = 12;        yw = A + 2;     break;
                case 1:     xw = A + 2;     yw = 12;        break;
                case 2:
                    xw = A + 6;  yw = B + 6;  D = 0;  H = 0;
                    break;
                default:
                    switch ((blockMode >> 5) & 3)
                    {
                    case 0:     xw = 6;     yw = 10;    break;
                    case 1:     xw = 10;    yw = 6;     break;
                    default:    return  false;
                    }
                    break;
                }
            }

            int     weightCount =   xw * yw * (D + 1);
            quantLevel  =   (baseQuant - 2) + 6 * H;
            dual        =   D != 0;
            weightBits  =   iseBitCount(weightCount, quantLevel);
            return  weightCount <= 64 && weightBits >= 24 && weightBits <= 96;
        }

        /// <summary>
        /// ASTC 分区 hash(hash52)
        /// </summary>
        /// <param name="inp">输入种子</param>
        /// <returns>hash 值</returns>
        inline  uint32  hash52(uint32 inp)
        {
            inp ^=  inp >> 15;
            inp *=  0xEEDE0891u;
            inp ^=  inp >> 5;
            inp +=  inp << 16;
            inp ^=  inp >> 7;
            inp ^=  inp >> 3;
            inp ^=  inp << 6;
            inp ^=  inp >> 17;
            return  inp;
        }

        /// <summary>
        /// 分区归属选择(与规范 hash 一致)
        /// </summary>
        /// <param name="seed">分区索引(10bit)</param>
        /// <param name="x">texel x</param>
        /// <param name="y">texel y</param>
        /// <param name="partitionCount">分区数</param>
        /// <param name="smallBlock">是否小块(texel 数 &lt; 32)</param>
        /// <returns>分区编号 0..partitionCount-1</returns>
        int     selectPartition(int seed,int x,int y,int partitionCount,bool smallBlock)
        {
            if (smallBlock) { x <<= 1; y <<= 1; }
            seed    +=  (partitionCount - 1) * 1024;
            uint32  rnum    =   hash52(uint32(seed));

            uint32  s[13];
            s[1]    =   rnum & 0xF;
            s[2]    =   (rnum >> 4) & 0xF;
            s[3]    =   (rnum >> 8) & 0xF;
            s[4]    =   (rnum >> 12) & 0xF;
            s[5]    =   (rnum >> 16) & 0xF;
            s[6]    =   (rnum >> 20) & 0xF;
            s[7]    =   (rnum >> 24) & 0xF;
            s[8]    =   (rnum >> 28) & 0xF;
            s[9]    =   (rnum >> 18) & 0xF;
            s[10]   =   (rnum >> 22) & 0xF;
            s[11]   =   (rnum >> 26) & 0xF;
            s[12]   =   ((rnum >> 30) | (rnum << 2)) & 0xF;
            for (int i = 1; i <= 12; ++i) { s[i] *= s[i]; }

            int     sh1, sh2;
            if (seed & 1)
            {
                sh1 =   (seed & 2) ? 4 : 5;
                sh2 =   (partitionCount == 3) ? 6 : 5;
            }
            else
            {
                sh1 =   (partitionCount == 3) ? 6 : 5;
                sh2 =   (seed & 2) ? 4 : 5;
            }
            int     sh3 =   (seed & 0x10) ? sh1 : sh2;

            s[1] >>= sh1;   s[2] >>= sh2;   s[3] >>= sh1;   s[4] >>= sh2;
            s[5] >>= sh1;   s[6] >>= sh2;   s[7] >>= sh1;   s[8] >>= sh2;
            s[9] >>= sh3;   s[10] >>= sh3;  s[11] >>= sh3;  s[12] >>= sh3;

            int     a   =   int(s[1] * uint32(x) + s[2] * uint32(y)) + int(rnum >> 14);
            int     b   =   int(s[3] * uint32(x) + s[4] * uint32(y)) + int(rnum >> 10);
            int     c   =   int(s[5] * uint32(x) + s[6] * uint32(y)) + int(rnum >> 6);
            int     d   =   int(s[7] * uint32(x) + s[8] * uint32(y)) + int(rnum >> 2);

            a   &=  0x3F;
            b   &=  0x3F;
            c   &=  0x3F;
            d   &=  0x3F;
            if (partitionCount <= 3) { d = 0; }
            if (partitionCount <= 2) { c = 0; }
            if (partitionCount <= 1) { b = 0; }

            if (a >= b && a >= c && a >= d) { return  0; }
            if (b >= c && b >= d)           { return  1; }
            if (c >= d)                     { return  2; }
            return  3;
        }

        /// <summary>
        /// 有符号位传递:hi 为 delta 高位,lo 为 base 低位
        /// </summary>
        /// <param name="hi">输入/输出:delta 高位</param>
        /// <param name="lo">输入/输出:base 低位</param>
        inline  void    bitTransferSigned(int& hi,int& lo)
        {
            lo  >>=  1;
            lo  |=  hi & 0x80;
            hi  >>=  1;
            hi  &=  0x3F;
            if (hi & 0x20)  { hi -= 0x40; }
        }

        /// <summary>
        /// 反蓝收缩(8bit 域):把(r,g) 与 b 解耦回彩色端点
        /// </summary>
        /// <param name="r">输入/输出:R</param>
        /// <param name="g">输入/输出:G</param>
        /// <param name="b">输入:B</param>
        inline  void    uncontractColor(int& r,int& g,int b)
        {
            r   =   (r + b) >> 1;
            g   =   (g + b) >> 1;
        }

        /// <summary>
        /// LDR 端点解包:量化后的 0..255 整数 → 两个 RGBA8 端点
        /// </summary>
        /// <param name="cem">颜色编码模式(4bit)</param>
        /// <param name="vals">反量化后的端点整数</param>
        /// <param name="ep0">输出:端点 0(RGBA8)</param>
        /// <param name="ep1">输出:端点 1(RGBA8)</param>
        /// <returns>true:LDR 模式;false:HDR 或保留模式</returns>
        bool    unpackEndpoints(int cem,const uint8* vals,int ep0[4],int ep1[4])
        {
            switch (cem)
            {
            case 0:     // LDR luminance direct
                ep0[0]  =   ep0[1]  =   ep0[2]  =   vals[0];
                ep0[3]  =   255;
                ep1[0]  =   ep1[1]  =   ep1[2]  =   vals[1];
                ep1[3]  =   255;
                return  true;
            case 1:     // LDR luminance base+scale
                {
                    int     l0  =   (vals[0] >> 2) | (vals[1] & 0xC0);
                    int     l1  =   clampInt(l0 + (vals[1] & 0x3F), 0, 255);
                    ep0[0]  =   ep0[1]  =   ep0[2]  =   l0;
                    ep0[3]  =   255;
                    ep1[0]  =   ep1[1]  =   ep1[2]  =   l1;
                    ep1[3]  =   255;
                }
                return  true;
            case 4:     // LDR luminance-alpha direct
                ep0[0]  =   ep0[1]  =   ep0[2]  =   vals[0];
                ep0[3]  =   vals[2];
                ep1[0]  =   ep1[1]  =   ep1[2]  =   vals[1];
                ep1[3]  =   vals[3];
                return  true;
            case 5:     // LDR luminance-alpha base+scale
                {
                    int     lum0    =   vals[0], lum1   =   vals[1];
                    int     alp0    =   vals[2], alp1   =   vals[3];
                    lum0    |=  (lum1 & 0x80) << 1;
                    alp0    |=  (alp1 & 0x80) << 1;
                    lum1    &=  0x7F;
                    alp1    &=  0x7F;
                    if (lum1 & 0x40)    { lum1 -= 0x80; }
                    if (alp1 & 0x40)    { alp1 -= 0x80; }
                    lum0    >>=  1;
                    lum1    >>=  1;
                    alp0    >>=  1;
                    alp1    >>=  1;
                    lum1    +=  lum0;
                    alp1    +=  alp0;
                    lum1    =   clampInt(lum1, 0, 255);
                    alp1    =   clampInt(alp1, 0, 255);
                    ep0[0]  =   ep0[1]  =   ep0[2]  =   lum0;
                    ep0[3]  =   alp0;
                    ep1[0]  =   ep1[1]  =   ep1[2]  =   lum1;
                    ep1[3]  =   alp1;
                }
                return  true;
            case 6:     // LDR RGB base+scale
                {
                    int     s   =   vals[3];
                    ep1[0]  =   vals[0];
                    ep1[1]  =   vals[1];
                    ep1[2]  =   vals[2];
                    ep1[3]  =   255;
                    ep0[0]  =   (vals[0] * s) >> 8;
                    ep0[1]  =   (vals[1] * s) >> 8;
                    ep0[2]  =   (vals[2] * s) >> 8;
                    ep0[3]  =   255;
                }
                return  true;
            case 8:     // LDR RGB direct
                {
                    /// 整数流按通道交织排列:r0,r1,g0,g1,b0,b1
                    int     r0  =   vals[0], r1  =   vals[1];
                    int     g0  =   vals[2], g1  =   vals[3];
                    int     b0  =   vals[4], b1  =   vals[5];
                    if (r0 + g0 + b0 > r1 + g1 + b1)
                    {
                        uncontractColor(r0, g0, b0);
                        uncontractColor(r1, g1, b1);
                        int     t;
                        t = r0; r0 = r1; r1 = t;
                        t = g0; g0 = g1; g1 = t;
                        t = b0; b0 = b1; b1 = t;
                    }
                    ep0[0]  =   r0; ep0[1]  =   g0; ep0[2]  =   b0; ep0[3]  =   255;
                    ep1[0]  =   r1; ep1[1]  =   g1; ep1[2]  =   b1; ep1[3]  =   255;
                }
                return  true;
            case 9:     // LDR RGB delta
                {
                    int     v[6]    =   { vals[0], vals[1], vals[2], vals[3], vals[4], vals[5] };
                    bitTransferSigned(v[1], v[0]);
                    bitTransferSigned(v[3], v[2]);
                    bitTransferSigned(v[5], v[4]);
                    int     rgbSum  =   v[1] + v[3] + v[5];
                    int     r0  =   v[0], g0  =   v[2], b0  =   v[4];
                    int     r1  =   r0 + v[1], g1  =   g0 + v[3], b1  =   b0 + v[5];
                    if (rgbSum < 0)
                    {
                        uncontractColor(r0, g0, b0);
                        uncontractColor(r1, g1, b1);
                        int     t;
                        t = r0; r0 = r1; r1 = t;
                        t = g0; g0 = g1; g1 = t;
                        t = b0; b0 = b1; b1 = t;
                    }
                    ep0[0]  =   clampInt(r0, 0, 255);
                    ep0[1]  =   clampInt(g0, 0, 255);
                    ep0[2]  =   clampInt(b0, 0, 255);
                    ep0[3]  =   255;
                    ep1[0]  =   clampInt(r1, 0, 255);
                    ep1[1]  =   clampInt(g1, 0, 255);
                    ep1[2]  =   clampInt(b1, 0, 255);
                    ep1[3]  =   255;
                }
                return  true;
            case 10:    // LDR RGB base+scale + alpha direct
                {
                    int     s   =   vals[3];
                    ep1[0]  =   vals[0];
                    ep1[1]  =   vals[1];
                    ep1[2]  =   vals[2];
                    ep1[3]  =   vals[5];
                    ep0[0]  =   (vals[0] * s) >> 8;
                    ep0[1]  =   (vals[1] * s) >> 8;
                    ep0[2]  =   (vals[2] * s) >> 8;
                    ep0[3]  =   vals[4];
                }
                return  true;
            case 12:    // LDR RGBA direct
                {
                    /// 整数流按通道交织排列:r0,r1,g0,g1,b0,b1,a0,a1
                    int     r0  =   vals[0], r1  =   vals[1];
                    int     g0  =   vals[2], g1  =   vals[3];
                    int     b0  =   vals[4], b1  =   vals[5];
                    int     a0  =   vals[6], a1  =   vals[7];
                    if (r0 + g0 + b0 > r1 + g1 + b1)
                    {
                        uncontractColor(r0, g0, b0);
                        uncontractColor(r1, g1, b1);
                        int     t;
                        t = r0; r0 = r1; r1 = t;
                        t = g0; g0 = g1; g1 = t;
                        t = b0; b0 = b1; b1 = t;
                    }
                    ep0[0]  =   r0; ep0[1]  =   g0; ep0[2]  =   b0; ep0[3]  =   a0;
                    ep1[0]  =   r1; ep1[1]  =   g1; ep1[2]  =   b1; ep1[3]  =   a1;
                }
                return  true;
            case 13:    // LDR RGBA delta
                {
                    int     v[8]    =   { vals[0], vals[1], vals[2], vals[3],
                                          vals[4], vals[5], vals[6], vals[7] };
                    bitTransferSigned(v[1], v[0]);
                    bitTransferSigned(v[3], v[2]);
                    bitTransferSigned(v[5], v[4]);
                    bitTransferSigned(v[7], v[6]);
                    int     rgbSum  =   v[1] + v[3] + v[5];
                    int     r0  =   v[0], g0  =   v[2], b0  =   v[4], a0  =   v[6];
                    int     r1  =   r0 + v[1], g1  =   g0 + v[3], b1  =   b0 + v[5], a1  =   a0 + v[7];
                    if (rgbSum < 0)
                    {
                        uncontractColor(r0, g0, b0);
                        uncontractColor(r1, g1, b1);
                        int     t;
                        t = r0; r0 = r1; r1 = t;
                        t = g0; g0 = g1; g1 = t;
                        t = b0; b0 = b1; b1 = t;
                    }
                    ep0[0]  =   clampInt(r0, 0, 255);
                    ep0[1]  =   clampInt(g0, 0, 255);
                    ep0[2]  =   clampInt(b0, 0, 255);
                    ep0[3]  =   clampInt(a0, 0, 255);
                    ep1[0]  =   clampInt(r1, 0, 255);
                    ep1[1]  =   clampInt(g1, 0, 255);
                    ep1[2]  =   clampInt(b1, 0, 255);
                    ep1[3]  =   clampInt(a1, 0, 255);
                }
                return  true;
            default:
                /// HDR CEM(2/3/7/11)与保留(14/15):LDR 目标按 error color 处理
                return  false;
            }
        }

        /// <summary>
        /// ASTC 单块解码(LDR)→ k_texelCount 个 RGBA8 texel(raster 行序)
        /// </summary>
        /// <param name="block">16 字节 block</param>
        /// <param name="out">输出缓冲(k_texelCount*4 字节)</param>
        /// <returns>true:成功(含 error color 块);false:非法块(调用方写 error color)</returns>
        bool    decodeBlock(const uint8* block,uint8* out)
        {
            const   uint8   errorColor[4]   =   { 255, 0, 255, 255 };
            uint8   (*px)[4]    =   (uint8(*)[4])out;
            const   bool    smallBlock  =   (k_texelCount < 32);

            int     blockMode   =   readBits(block, 11, 0);

            // ---- void-extent 常色块 ----
            if ((blockMode & 0x1FF) == 0x1FC)
            {
                int     hdr =   (blockMode >> 9) & 1;
                int     rsv =   readBits(block, 2, 10);
                if (rsv != 3)   { return  false; }

                int     vxLowS  =   readBits(block, 8, 12) | (readBits(block, 5, 20) << 8);
                int     vxHighS =   readBits(block, 13, 25);
                int     vxLowT  =   readBits(block, 8, 38) | (readBits(block, 5, 46) << 8);
                int     vxHighT =   readBits(block, 13, 51);
                bool    allOnes =   vxLowS == 0x1FFF && vxHighS == 0x1FFF &&
                                    vxLowT == 0x1FFF && vxHighT == 0x1FFF;
                if ((vxLowS >= vxHighS || vxLowT >= vxHighT) && !allOnes) { return  false; }

                if (hdr)        { return  false; }    // LDR 目标不支持 HDR 常色
                /// UNORM16 颜色:每通道 16bit 小端,取高字节即 8bit 值
                uint8   c[4]    =   { block[9], block[11], block[13], block[15] };
                for (int i = 0; i < k_texelCount; ++i) { std::memcpy(px[i], c, 4); }
                return  true;
            }

            // ---- 块模式 ----
            int     xw, yw, wQuant, wBits;
            bool    dual;
            if (!blockMode2d(blockMode, xw, yw, dual, wQuant, wBits))   { return  false; }
            /// 与规范/astcenc 一致的合法性检查:权重网格不得大于块尺寸,
            /// 且必须给端点留出正数个比特,否则视为非法块
            if (xw > k_blockWidth || yw > k_blockHeight)    { return  false; }
            if ((dual ? 109 : 111) - wBits <= 0)            { return  false; }

            // ---- 分区数 ----
            int     partCount   =   readBits(block, 2, 11) + 1;

            // ---- 权重:从 bit127 向下填充,按字节反转后从 bit0 读 ----
            int     realWeightCount =   xw * yw * (dual ? 2 : 1);
            uint8   bswapped[16];
            for (int i = 0; i < 16; ++i)    { bswapped[i] = bitReverse8(block[15 - i]); }
            uint8   wIndices[64];
            decodeIse(wQuant, realWeightCount, bswapped, wIndices, 0);

            uint8   weights[64];
            /// 双平面时整数流按"权重节点"交织(plane1[i], plane2[i], ...),
            /// 单平面时就是权重节点的顺序
            for (int i = 0; i < realWeightCount; ++i)
            {
                weights[i]  =   k_weightUnquant[wQuant][wIndices[i]];
            }

            if (dual && partCount == 4) { return  false; }

            // ---- CEM 解析 ----
            int     cem[4]  =   { 0, 0, 0, 0 };
            int     highpartSize    =   0;
            int     startBit        =   17;
            int     belowWeightsPos =   128 - wBits;
            if (partCount == 1)
            {
                cem[0]  =   readBits(block, 4, 13);
            }
            else
            {
                highpartSize    =   3 * partCount - 4;
                belowWeightsPos -=  highpartSize;
                int     encoded =   readBits(block, 6, 23) |
                                    (readBits(block, highpartSize, belowWeightsPos) << 6);
                int     baseclass   =   encoded & 0x3;
                if (baseclass == 0)
                {
                    int     f   =   (encoded >> 2) & 0xF;
                    for (int i = 0; i < partCount; ++i) { cem[i] = f; }
                    belowWeightsPos +=  highpartSize;
                    highpartSize    =   0;
                }
                else
                {
                    baseclass--;
                    int     bitpos  =   2;
                    for (int i = 0; i < partCount; ++i)
                    {
                        cem[i]  =   (((encoded >> bitpos) & 1) + baseclass) << 2;
                        ++bitpos;
                    }
                    for (int i = 0; i < partCount; ++i)
                    {
                        cem[i]  |=  (encoded >> bitpos) & 3;
                        bitpos  +=  2;
                    }
                }
                startBit    =   29;
            }

            // ---- 双平面分量 ----
            int     plane2Component =   -1;
            if (dual)
            {
                plane2Component =   readBits(block, 2, belowWeightsPos - 2);
            }

            // ---- 端点量化级别:能塞进剩余位的最大级别 ----
            int     integerCount    =   0;
            for (int i = 0; i < partCount; ++i)
            {
                int     klass   =   cem[i] >> 2;
                integerCount    +=  (klass + 1) * 2;
            }
            if (integerCount > 18)  { return  false; }

            int     colorBits   =   (partCount == 1 ? 111 : 99) - wBits - highpartSize - (dual ? 2 : 0);
            if (colorBits < 0)  { colorBits = 0; }

            int     eQuant  =   4;
            bool    quantOk =   false;
            for (int ql = 20; ql >= 4; --ql)
            {
                if (iseBitCount(integerCount, ql) <= colorBits)
                {
                    eQuant  =   ql;
                    quantOk =   true;
                    break;
                }
            }
            if (!quantOk)   { return  false; }

            // ---- 端点整数解码 + 反量化 ----
            uint8   eValues[32];
            decodeIse(eQuant, integerCount, block, eValues, startBit);

            const   uint8*  epTable =   k_eqTable[eQuant];

            uint8   epVals[4][18];
            {
                int     k   =   0;
                for (int p = 0; p < partCount; ++p)
                {
                    int     klass   =   cem[p] >> 2;
                    int     n       =   (klass + 1) * 2;
                    for (int j = 0; j < n; ++j)
                    {
                        epVals[p][j]    =   epTable[eValues[k++]];
                    }
                }
            }

            // ---- 端点颜色解包 ----
            int     ep0[4][4], ep1[4][4];
            for (int p = 0; p < partCount; ++p)
            {
                if (!unpackEndpoints(cem[p], epVals[p], ep0[p], ep1[p]))
                {
                    for (int i = 0; i < k_texelCount; ++i)  { std::memcpy(px[i], errorColor, 4); }
                    return  true;
                }
            }

            // ---- 分区归属 ----
            int     partitionIndex  =   (partCount > 1) ? readBits(block, 10, 13) : 0;
            uint8   partOfTexel[k_texelCount];
            for (int y = 0; y < k_blockHeight; ++y)
            {
                for (int x = 0; x < k_blockWidth; ++x)
                {
                    int     t   =   y * k_blockWidth + x;
                    partOfTexel[t]  =   (partCount > 1)
                        ?   uint8(selectPartition(partitionIndex, x, y, partCount, smallBlock))
                        :   0;
                }
            }

            // ---- 权重双线性上采样 + 端点插值 ----
            for (int y = 0; y < k_blockHeight; ++y)
            {
                for (int x = 0; x < k_blockWidth; ++x)
                {
                    int     t       =   y * k_blockWidth + x;
                    int     p       =   partOfTexel[t];

                    int     xwv     =   xw > 1 ?
                        ((((1024 + k_blockWidth / 2) / (k_blockWidth - 1)) * x * (xw - 1) + 32) >> 6) : 0;
                    int     ywv     =   yw > 1 ?
                        ((((1024 + k_blockHeight / 2) / (k_blockHeight - 1)) * y * (yw - 1) + 32) >> 6) : 0;
                    int     xFrac   =   xwv & 0xF;
                    int     yFrac   =   ywv & 0xF;
                    int     xInt    =   xwv >> 4;
                    int     yInt    =   ywv >> 4;

                    int     qweight[4];
                    qweight[0]  =   xInt + yInt * xw;
                    qweight[1]  =   qweight[0] + 1;
                    qweight[2]  =   qweight[0] + xw;
                    qweight[3]  =   qweight[2] + 1;

                    int     prod    =   xFrac * yFrac;
                    int     wv[4];
                    wv[3]   =   (prod + 8) >> 4;
                    wv[1]   =   xFrac - wv[3];
                    wv[2]   =   yFrac - wv[3];
                    wv[0]   =   16 - xFrac - yFrac + wv[3];

                    int     sum1    =   8;
                    int     sum2    =   8;
                    for (int k = 0; k < 4; ++k)
                    {
                        if (wv[k] == 0) { continue; }
                        if (dual)
                        {
                            sum1    +=  wv[k] * weights[2 * qweight[k] + 0];
                            sum2    +=  wv[k] * weights[2 * qweight[k] + 1];
                        }
                        else
                        {
                            sum1    +=  wv[k] * weights[qweight[k]];
                        }
                    }
                    int     wPlane1 =   sum1 >> 4;
                    int     wPlane2 =   sum2 >> 4;

                    uint8*  o   =   px[t];
                    for (int c = 0; c < 4; ++c)
                    {
                        int     w   =   (dual && c == plane2Component) ? wPlane2 : wPlane1;
                        /// LDR 端点按 16bit 口径(8bit 值 * 257)插值后再取高 8bit,
                        /// 与 astcenc 的 unorm16 中间精度完全一致(逐位对齐)
                        int     v   =   ep0[p][c] * (64 - w) + ep1[p][c] * w;
                        o[c]    =   uint8((257 * v + 32) >> 14);
                    }
                }
            }
            return  true;
        }

        // ------------------------------------------------------------------
        // 编码:单分区 + 端点优化
        // ------------------------------------------------------------------
        /// <summary>
        /// 权重索引 → 反量化权重(0..64)
        /// </summary>
        /// <param name="idx">量化索引</param>
        /// <returns>反量化权重</returns>
        inline  int     weightValueOf(int idx)
        {
            return  int(k_weightUnquant[k_weightLevel][idx]);
        }

        /// <summary>
        /// 端点量化级别 → 0..255 期望值对应的最接近表索引
        /// (按需构建的反向表,级别 4..20 全量缓存)
        /// </summary>
        struct  EndpointQuantizer
        {
            uint8   index[21][256];

            EndpointQuantizer()
            {
                for (int lv = 0; lv < 21; ++lv)
                {
                    const   uint8*  tbl =   k_eqTable[lv];
                    const   int     n   =   k_eqCount[lv];
                    for (int v = 0; v < 256; ++v)
                    {
                        int     best    =   0;
                        int     bestErr =   1 << 20;
                        for (int i = 0; i < n; ++i)
                        {
                            int     e   =   int(tbl[i]) - v;
                            if (e < 0)  { e = -e; }
                            if (e < bestErr)    { bestErr = e; best = i; }
                        }
                        index[lv][v]    =   uint8(best);
                    }
                }
            }
        };

        /// <summary>
        /// 端点量化器(函数内静态对象,首次调用时构建)
        /// </summary>
        const   EndpointQuantizer&  endpointQuantizer()
        {
            static  const   EndpointQuantizer   k_quantizer;
            return  k_quantizer;
        }

        /// <summary>
        /// texel (x,y) 在权重网格上的 4 个邻接节点与截断精度双线性核
        /// 公式与解码端完全一致,保证编码端的权重拟合与解码端重建一致
        /// </summary>
        /// <param name="x">texel x</param>
        /// <param name="y">texel y</param>
        /// <param name="node">输出:4 个网格节点线性索引</param>
        /// <param name="kern">输出:4 个核权重(0..16,总和 16)</param>
        constexpr   void    texelKernel(int x,int y,int* node,int* kern)
        {
            int     xwv =   (k_gridWidth > 1) ?
                ((((1024 + k_blockWidth / 2) / (k_blockWidth - 1)) * x * (k_gridWidth - 1) + 32) >> 6) : 0;
            int     ywv =   (k_gridHeight > 1) ?
                ((((1024 + k_blockHeight / 2) / (k_blockHeight - 1)) * y * (k_gridHeight - 1) + 32) >> 6) : 0;
            int     xFrac   =   xwv & 0xF;
            int     yFrac   =   ywv & 0xF;
            int     xInt    =   xwv >> 4;
            int     yInt    =   ywv >> 4;

            node[0] =   xInt + yInt * k_gridWidth;
            node[1] =   node[0] + 1;
            node[2] =   node[0] + k_gridWidth;
            node[3] =   node[2] + 1;

            int     prod    =   xFrac * yFrac;
            kern[3] =   (prod + 8) >> 4;
            kern[1] =   xFrac - kern[3];
            kern[2] =   yFrac - kern[3];
            kern[0] =   16 - xFrac - yFrac + kern[3];
        }

        // ------------------------------------------------------------------
        // 预处理表:每个 texel 的网格节点 / 双线性核,以及权重归一化分母
        //
        // 这三样都只与块尺寸、网格尺寸有关,与图像数据无关。单块编码要调用
        // texelKernel 共 15 次(3 次拟合各 5 次),每次约 20 条整数指令。
        // 用 constexpr 在编译期展开成常量表:既省掉运行期计算,又让编译器
        // 能把节点下标当成常量直接寻址(与原先内联展开的效果一致)。
        // 分母 den / rDen 原本每块每轮重复累加,累加的都是整数,
        // 在 double 上精确可交换,预计算不改变任何结果。
        // ------------------------------------------------------------------
        struct  TexelKernelTable
        {
            /// 每个 texel 的 4 个邻接网格节点线性下标
            int     node[k_texelCount][4];
            /// 每个 texel 的 4 个核权重(0..16,总和 16;节点越界时该核为 0)
            int     kern[k_texelCount][4];
            /// 每节点核权重之和(权重拟合的归一化分母)
            double  den[k_gridCount];
            /// 每节点核权重平方和(雅可比迭代的归一化分母)
            double  rDen[k_gridCount];
        };

        /// <summary>
        /// 编译期展开 texel 核表与归一化分母
        /// </summary>
        /// <returns>预处理表</returns>
        constexpr   TexelKernelTable    makeTexelKernelTable()
        {
            TexelKernelTable    tbl   =   {};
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
                    texelKernel(x, y, tbl.node[t], tbl.kern[t]);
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

        /// texel 核与归一化分母预处理表(编译期常量)
        constexpr   TexelKernelTable    k_texelKernelTable  =   makeTexelKernelTable();

        /// <summary>
        /// 网格权重 → 每个 texel 的实际权重(与解码端同一算术:+8 舍入后右移 4)
        /// </summary>
        /// <param name="wVal">网格权重(0..64)</param>
        /// <param name="tw">输出:每个 texel 的权重(0..64)</param>
        void    upsampleWeights(const int* wVal,int* tw)
        {
            const   TexelKernelTable&   kt  =   k_texelKernelTable;
            for (int t = 0; t < k_texelCount; ++t)
            {
                int     s   =   8;
                for (int k = 0; k < 4; ++k)
                {
                    if (kt.kern[t][k] == 0) { continue; }
                    s   +=  kt.kern[t][k] * wVal[kt.node[t][k]];
                }
                tw[t]   =   s >> 4;
            }
        }

        // ------------------------------------------------------------------
        // 编码内核表:标量 / SSE2 / AVX2 三套实现
        // 三套实现必须对同一输入给出逐字节相同的块:向量化只改变寄存粒度与
        // 并行度,所有浮点累加仍按 texel 升序、通道升序逐项进行,整数运算
        // 本身结合律成立,故结果与标量完全一致。
        // ------------------------------------------------------------------
        /// <summary>
        /// 单块编码中可向量化的热点内核
        /// </summary>
        struct  EncodeKernels
        {
            /// 整块 texel 是否完全相同(走 void-extent 常色块)
            bool    (*isSameColor)(const uint8* rgba);
            /// alpha 是否全 255(决定 CEM=8 还是 CEM=12)
            bool    (*isOpaque)(const uint8* rgba);
            /// 端点初值:块内最远点对(输出 texel 下标与距离平方)
            void    (*farthestPair)(const uint8* rgba,int chans,int& bestA,int& bestB,int& bestD);
            /// 网格权重(0..64)→ 最近量化索引
            void    (*quantizeGrid)(const int* vals,int* idx);
            /// 固定权重下的端点最小二乘细化
            void    (*refineEndpoints)(const uint8* rgba,int chans,const int* tw,
                                       double a,double b,double c,double* ep0,double* ep1);
        };

        /// <summary>
        /// 标量内核:整块是否同色
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <returns>true:所有 texel 的 RGBA 完全相同</returns>
        bool    scalarSameColor(const uint8* rgba)
        {
            for (int i = 1; i < k_texelCount; ++i)
            {
                if (std::memcmp(rgba + size_t(i) * 4, rgba, 4) != 0)    { return  false; }
            }
            return  true;
        }

        /// <summary>
        /// 标量内核:alpha 是否全 255
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <returns>true:全部不透明</returns>
        bool    scalarOpaque(const uint8* rgba)
        {
            for (int i = 0; i < k_texelCount; ++i)
            {
                if (rgba[size_t(i) * 4 + 3] != 255) { return  false; }
            }
            return  true;
        }

        /// <summary>
        /// 标量内核:块内最远点对(相等距离取下标最小者)
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <param name="chans">参与计算的通道数(3 或 4)</param>
        /// <param name="bestA">输出:端点 0 的 texel 下标</param>
        /// <param name="bestB">输出:端点 1 的 texel 下标</param>
        /// <param name="bestD">输出:距离平方</param>
        void    scalarFarthestPair(const uint8* rgba,int chans,int& bestA,int& bestB,int& bestD)
        {
            bestA   =   0;
            bestB   =   1;
            bestD   =   -1;
            for (int i = 0; i < k_texelCount; ++i)
            {
                for (int j = i + 1; j < k_texelCount; ++j)
                {
                    int     dist    =   0;
                    for (int c = 0; c < chans; ++c)
                    {
                        int     dv  =   int(rgba[size_t(i) * 4 + c]) - int(rgba[size_t(j) * 4 + c]);
                        dist    +=  dv * dv;
                    }
                    if (dist > bestD)   { bestD = dist; bestA = i; bestB = j; }
                }
            }
        }

        /// <summary>
        /// 标量内核:网格权重 → 最近量化索引(相等误差取索引最小者)
        /// </summary>
        /// <param name="vals">网格权重(0..64)</param>
        /// <param name="idx">输出:量化索引</param>
        void    scalarQuantizeGrid(const int* vals,int* idx)
        {
            const   uint8*  tbl =   k_weightUnquant[k_weightLevel];
            const   int     n   =   k_weightCount[k_weightLevel];
            for (int k = 0; k < k_gridCount; ++k)
            {
                int     best    =   0;
                int     bestErr =   1 << 20;
                for (int i = 0; i < n; ++i)
                {
                    int     e   =   int(tbl[i]) - vals[k];
                    if (e < 0)  { e = -e; }
                    if (e < bestErr)    { bestErr = e; best = i; }
                }
                idx[k]  =   best;
            }
        }

        /// <summary>
        /// 标量内核:固定权重下的端点最小二乘细化
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <param name="chans">参与拟合的通道数(3 或 4)</param>
        /// <param name="tw">每个 texel 的权重(0..64)</param>
        /// <param name="a">权重矩:Σ(64-w)²</param>
        /// <param name="b">权重矩:Σ(64-w)·w</param>
        /// <param name="c">权重矩:Σw²</param>
        /// <param name="ep0">输入/输出:端点 0</param>
        /// <param name="ep1">输入/输出:端点 1</param>
        void    scalarRefineEndpoints(const uint8* rgba,int chans,const int* tw,
                                      double a,double b,double c,double* ep0,double* ep1)
        {
            const   double  det =   a * c - b * b;
            for (int ch = 0; ch < chans; ++ch)
            {
                double  d0  =   0.0;
                double  d1  =   0.0;
                for (int t = 0; t < k_texelCount; ++t)
                {
                    const   double  w   =   double(tw[t]);
                    const   double  iw  =   64.0 - w;
                    const   double  v   =   double(rgba[t * 4 + ch]) * 64.0;
                    d0  +=  iw * v;
                    d1  +=  w * v;
                }
                if (std::fabs(det) > 1e-9)
                {
                    ep0[ch] =   (d0 * c - d1 * b) / det;
                    ep1[ch] =   (a * d1 - b * d0) / det;
                }
                ep0[ch] =   clampDouble(ep0[ch], 0.0, 255.0);
                ep1[ch] =   clampDouble(ep1[ch], 0.0, 255.0);
            }
        }

        /// <summary>
        /// 标量内核表
        /// </summary>
        /// <returns>内核表引用</returns>
        const   EncodeKernels&  kernelsScalar()
        {
            static  const   EncodeKernels   k_table =
            {
                scalarSameColor,
                scalarOpaque,
                scalarFarthestPair,
                scalarQuantizeGrid,
                scalarRefineEndpoints,
            };
            return  k_table;
        }

#if defined(FEASTC6X6_SSE2_AVAILABLE)
        // ------------------------------------------------------------------
        // SSE2 内核:一次比较整块字节 / 一次算 4 个 texel 的距离 / 一次搜索
        // 16 个量化级别 / 一次处理 2 个通道的双精度累加
        // ------------------------------------------------------------------
        /// <summary>
        /// SSE2 内核:整块是否同色
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <returns>true:所有 texel 的 RGBA 完全相同</returns>
        bool    sse2SameColor(const uint8* rgba)
        {
            const   __m128i first   =   _mm_shuffle_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(rgba)),
                                                          _MM_SHUFFLE(0, 0, 0, 0));
            for (int off = 0; off < k_texelCount * 4; off += 16)
            {
                const   __m128i cur =   _mm_loadu_si128(reinterpret_cast<const __m128i*>(rgba + off));
                const   int     eq  =   _mm_movemask_epi8(_mm_cmpeq_epi8(cur, first));
                if (eq != 0xFFFF)   { return  false; }
            }
            return  true;
        }

        /// <summary>
        /// SSE2 内核:alpha 是否全 255
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <returns>true:全部不透明</returns>
        bool    sse2Opaque(const uint8* rgba)
        {
            /// 每 4 字节取最高的 alpha 字节,与 0xFF 比较;4 个 texel 一次判定
            const   __m128i alphaMask   =   _mm_set1_epi32(-16777216);     // 0xFF000000
            for (int off = 0; off < k_texelCount * 4; off += 16)
            {
                const   __m128i cur =   _mm_loadu_si128(reinterpret_cast<const __m128i*>(rgba + off));
                const   __m128i a   =   _mm_and_si128(cur, alphaMask);
                if (_mm_movemask_epi8(_mm_cmpeq_epi32(a, alphaMask)) != 0xFFFF) { return  false; }
            }
            return  true;
        }

        /// <summary>
        /// SSE2 内核:块内最远点对(一次算 4 个 texel 的通道差平方和)
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <param name="chans">参与计算的通道数(3 或 4)</param>
        /// <param name="bestA">输出:端点 0 的 texel 下标</param>
        /// <param name="bestB">输出:端点 1 的 texel 下标</param>
        /// <param name="bestD">输出:距离平方</param>
        void    sse2FarthestPair(const uint8* rgba,int chans,int& bestA,int& bestB,int& bestD)
        {
            /// chans=3 时把 alpha 通道的差值屏蔽为 0,与标量只累加 RGB 等价
            const   __m128i zero    =   _mm_setzero_si128();
            const   __m128i mask    =   (chans >= 4) ? _mm_set1_epi16(-1)
                                                     : _mm_setr_epi16(-1, -1, -1, 0, -1, -1, -1, 0);

            int     dist[k_texelCount];
            bestA   =   0;
            bestB   =   1;
            bestD   =   -1;
            for (int i = 0; i < k_texelCount; ++i)
            {
                /// 把 texel i 的 RGBA 广播成 [r,g,b,a] × 2(16 位)
                const   __m128i pi  =   _mm_unpacklo_epi8(
                                            _mm_set1_epi32(int(*reinterpret_cast<const uint32*>(rgba + size_t(i) * 4))),
                                            zero);

                /// 每次处理 4 个 texel(16 字节)
                for (int j = 0; j < k_texelCount; j += 4)
                {
                    const   __m128i vj  =   _mm_loadu_si128(reinterpret_cast<const __m128i*>(rgba + size_t(j) * 4));
                    __m128i     lo      =   _mm_and_si128(
                                                _mm_sub_epi16(_mm_unpacklo_epi8(vj, zero), pi), mask);
                    __m128i     hi      =   _mm_and_si128(
                                                _mm_sub_epi16(_mm_unpackhi_epi8(vj, zero), pi), mask);
                    /// (r,g) 与 (b,a) 的平方和各自成对相加:每像素 2 个 int32
                    lo  =   _mm_madd_epi16(lo, lo);
                    hi  =   _mm_madd_epi16(hi, hi);
                    lo  =   _mm_add_epi32(lo, _mm_shuffle_epi32(lo, _MM_SHUFFLE(2, 3, 0, 1)));
                    hi  =   _mm_add_epi32(hi, _mm_shuffle_epi32(hi, _MM_SHUFFLE(2, 3, 0, 1)));
                    dist[j + 0] =   _mm_cvtsi128_si32(lo);
                    dist[j + 1] =   _mm_cvtsi128_si32(_mm_srli_si128(lo, 8));
                    dist[j + 2] =   _mm_cvtsi128_si32(hi);
                    dist[j + 3] =   _mm_cvtsi128_si32(_mm_srli_si128(hi, 8));
                }

                /// 逐 j 升序取严格更大值,保证与标量同样的"最小下标优先"语义
                for (int j = i + 1; j < k_texelCount; ++j)
                {
                    if (dist[j] > bestD)    { bestD = dist[j]; bestA = i; bestB = j; }
                }
            }
        }

        /// <summary>
        /// SSE2 内核:网格权重 → 最近量化索引
        /// (把"误差&lt;&lt;4 | 索引"打包成 16 位整数后取最小值,天然得到最小索引)
        /// </summary>
        /// <param name="vals">网格权重(0..64)</param>
        /// <param name="idx">输出:量化索引</param>
        void    sse2QuantizeGrid(const int* vals,int* idx)
        {
            if (k_weightCount[k_weightLevel] != 16)
            {
                scalarQuantizeGrid(vals, idx);
                return;
            }
            const   uint8*  tbl =   k_weightUnquant[k_weightLevel];
            const   __m128i lvl0    =   _mm_setr_epi16(short(tbl[0]), short(tbl[1]), short(tbl[2]), short(tbl[3]),
                                                       short(tbl[4]), short(tbl[5]), short(tbl[6]), short(tbl[7]));
            const   __m128i lvl1    =   _mm_setr_epi16(short(tbl[8]), short(tbl[9]), short(tbl[10]), short(tbl[11]),
                                                       short(tbl[12]), short(tbl[13]), short(tbl[14]), short(tbl[15]));
            const   __m128i pos0    =   _mm_setr_epi16(0, 1, 2, 3, 4, 5, 6, 7);
            const   __m128i pos1    =   _mm_setr_epi16(8, 9, 10, 11, 12, 13, 14, 15);
            const   __m128i zero    =   _mm_setzero_si128();
            for (int k = 0; k < k_gridCount; ++k)
            {
                const   __m128i v   =   _mm_set1_epi16(short(vals[k]));
                __m128i     e0      =   _mm_sub_epi16(lvl0, v);
                __m128i     e1      =   _mm_sub_epi16(lvl1, v);
                e0  =   _mm_max_epi16(e0, _mm_sub_epi16(zero, e0));
                e1  =   _mm_max_epi16(e1, _mm_sub_epi16(zero, e1));
                e0  =   _mm_or_si128(_mm_slli_epi16(e0, 4), pos0);
                e1  =   _mm_or_si128(_mm_slli_epi16(e1, 4), pos1);
                __m128i m   =   _mm_min_epi16(e0, e1);
                m   =   _mm_min_epi16(m, _mm_srli_si128(m, 8));
                m   =   _mm_min_epi16(m, _mm_srli_si128(m, 4));
                m   =   _mm_min_epi16(m, _mm_srli_si128(m, 2));
                idx[k]  =   _mm_extract_epi16(m, 0) & 0x0F;
            }
        }

        /// <summary>
        /// SSE2 内核:固定权重下的端点最小二乘细化(一次两个通道)
        /// 每个通道的累加顺序仍为 texel 升序,与标量完全一致
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <param name="chans">参与拟合的通道数(3 或 4)</param>
        /// <param name="tw">每个 texel 的权重(0..64)</param>
        /// <param name="a">权重矩:Σ(64-w)²</param>
        /// <param name="b">权重矩:Σ(64-w)·w</param>
        /// <param name="c">权重矩:Σw²</param>
        /// <param name="ep0">输入/输出:端点 0</param>
        /// <param name="ep1">输入/输出:端点 1</param>
        void    sse2RefineEndpoints(const uint8* rgba,int chans,const int* tw,
                                    double a,double b,double c,double* ep0,double* ep1)
        {
            const   double  det     =   a * c - b * b;
            const   bool    solve   =   (std::fabs(det) > 1e-9);
            const   __m128d va      =   _mm_set1_pd(a);
            const   __m128d vb      =   _mm_set1_pd(b);
            const   __m128d vc      =   _mm_set1_pd(c);
            const   __m128d vdet    =   _mm_set1_pd(det);
            const   __m128d v255    =   _mm_set1_pd(255.0);
            const   __m128d vzero   =   _mm_setzero_pd();

            for (int base = 0; base < chans; base += 2)
            {
                const   int     lanes   =   ((chans - base) >= 2) ? 2 : 1;
                __m128d d0  =   _mm_setzero_pd();
                __m128d d1  =   _mm_setzero_pd();
                for (int t = 0; t < k_texelCount; ++t)
                {
                    const   double  w   =   double(tw[t]);
                    const   double  iw  =   64.0 - w;
                    /// 只用 SSE2 指令装载:双通道时一次装两个通道,单通道时只装一个
                    const   __m128d v   =   (lanes == 2) ?
                        _mm_set_pd(double(rgba[t * 4 + base + 1]) * 64.0,
                                   double(rgba[t * 4 + base + 0]) * 64.0) :
                        _mm_set_sd(double(rgba[t * 4 + base + 0]) * 64.0);
                    d0  =   _mm_add_pd(d0, _mm_mul_pd(_mm_set1_pd(iw), v));
                    d1  =   _mm_add_pd(d1, _mm_mul_pd(_mm_set1_pd(w), v));
                }

                __m128d r0  =   _mm_set_pd(ep0[base + lanes - 1], ep0[base]);
                __m128d r1  =   _mm_set_pd(ep1[base + lanes - 1], ep1[base]);
                if (solve)
                {
                    r0  =   _mm_div_pd(_mm_sub_pd(_mm_mul_pd(d0, vc), _mm_mul_pd(d1, vb)), vdet);
                    r1  =   _mm_div_pd(_mm_sub_pd(_mm_mul_pd(va, d1), _mm_mul_pd(vb, d0)), vdet);
                }
                r0  =   _mm_max_pd(vzero, _mm_min_pd(v255, r0));
                r1  =   _mm_max_pd(vzero, _mm_min_pd(v255, r1));
                ep0[base]   =   _mm_cvtsd_f64(r0);
                ep1[base]   =   _mm_cvtsd_f64(r1);
                if (lanes == 2)
                {
                    ep0[base + 1]   =   _mm_cvtsd_f64(_mm_unpackhi_pd(r0, r0));
                    ep1[base + 1]   =   _mm_cvtsd_f64(_mm_unpackhi_pd(r1, r1));
                }
            }
        }

        /// <summary>
        /// SSE2 内核表
        /// </summary>
        /// <returns>内核表引用</returns>
        const   EncodeKernels&  kernelsSSE2()
        {
            static  const   EncodeKernels   k_table =
            {
                sse2SameColor,
                sse2Opaque,
                sse2FarthestPair,
                sse2QuantizeGrid,
                sse2RefineEndpoints,
            };
            return  k_table;
        }

        // ------------------------------------------------------------------
        // SSE2 2 块合批内核(与 AVX2 的 4 块合批同一思路,只是 xmm 上跑 2 个块)
        //
        // 单块内部的双精度累加严格串行,逐块向量化时 2 个通道只能装 2 个 texel,
        // 收益被"节点累加顺序不能变"卡死;改成一个块占一个通道后,节点下标与
        // 核权重在两个通道上完全相同,每个通道的运算序列与标量逐项一致,
        // 因此仍然逐字节相同,而并行度是满的。
        //
        // 与 AVX2 版本一样:chans=3 的块在 alpha 上取 ep0=ep1=255,端点差恒为 0,
        // alpha 对理想权重与拟合的贡献恒为 0,细化结果按通道掩码丢弃。
        // ------------------------------------------------------------------
        /// <summary>
        /// 2 块合批的中间状态(通道 = 块)
        /// </summary>
        struct  Batch2
        {
            /// [texel][通道][块通道]:原始 0..255 通道值
            double      texel[k_texelCount][4][2];
            /// [通道][块通道]:两个端点
            double      ep0[4][2];
            double      ep1[4][2];
            /// [节点][块通道]:网格反量化权重 / 量化索引
            int         wVal[k_gridCount][2];
            int         wIdx[k_gridCount][2];
            /// chans=3 的块在 alpha 通道上的掩码(细化结果需丢弃)
            long long   noAlpha[2];
        };

        /// <summary>
        /// 构建 2 块批次:把 2 个块的 RGBA8 展开成跨块通道的双精度输入
        /// </summary>
        /// <param name="b">输出:批次状态</param>
        /// <param name="rgba">2 个块的 texel(紧凑 RGBA8)</param>
        /// <param name="chans">2 个块各自的通道数(3 或 4)</param>
        /// <param name="ep0">2 个块的端点 0(按 [块通道][颜色通道] 排布)</param>
        /// <param name="ep1">2 个块的端点 1</param>
        void    buildBatch2(Batch2& b,const uint8* const* rgba,const int* chans,
                            const double* ep0,const double* ep1)
        {
            for (int t = 0; t < k_texelCount; ++t)
            {
                for (int c = 0; c < 4; ++c)
                {
                    const   size_t  off =   size_t(t) * 4 + size_t(c);
                    _mm_storeu_pd(b.texel[t][c], _mm_set_pd(double(rgba[1][off]),
                                                            double(rgba[0][off])));
                }
            }
            for (int c = 0; c < 4; ++c)
            {
                b.ep0[c][0] =   ep0[size_t(0) * 4 + size_t(c)];
                b.ep0[c][1] =   ep0[size_t(1) * 4 + size_t(c)];
                b.ep1[c][0] =   ep1[size_t(0) * 4 + size_t(c)];
                b.ep1[c][1] =   ep1[size_t(1) * 4 + size_t(c)];
            }
            for (int l = 0; l < 2; ++l)
            {
                b.noAlpha[l]    =   (chans[l] >= 4) ? 0LL : -1LL;
            }
        }

        /// <summary>
        /// 一次权重拟合:理想权重 → 网格初值 → 4 轮雅可比迭代 → 量化
        /// (每个通道的运算序列与标量逐项一致)
        /// </summary>
        /// <param name="b">输入/输出:批次状态(读 texel / ep0 / ep1,写 wIdx / wVal)</param>
        void    sse2FitOnce(Batch2& b)
        {
            const   TexelKernelTable&   kt      =   k_texelKernelTable;
            const   __m128d             zero    =   _mm_setzero_pd();
            const   __m128d             v64     =   _mm_set1_pd(64.0);

            /// 端点差与长度平方(通道升序)
            __m128d d[4];
            __m128d len2    =   zero;
            for (int c = 0; c < 4; ++c)
            {
                d[c]    =   _mm_sub_pd(_mm_loadu_pd(b.ep1[c]), _mm_loadu_pd(b.ep0[c]));
                len2    =   _mm_add_pd(len2, _mm_mul_pd(d[c], d[c]));
            }
            /// len2 足够大才求理想权重,否则取 0(与标量的分支等价)
            const   __m128d ok  =   _mm_cmpgt_pd(len2, _mm_set1_pd(1e-9));

            double  ideal[k_texelCount][2];
            double  acc[k_gridCount][2];
            for (int i = 0; i < k_gridCount; ++i)   { _mm_storeu_pd(acc[i], zero); }

            for (int t = 0; t < k_texelCount; ++t)
            {
                __m128d dot =   zero;
                for (int c = 0; c < 4; ++c)
                {
                    dot =   _mm_add_pd(dot, _mm_mul_pd(_mm_sub_pd(_mm_loadu_pd(b.texel[t][c]),
                                                                 _mm_loadu_pd(b.ep0[c])), d[c]));
                }
                /// tv = clamp(int(dot * 64 / len2 + 0.5), 0, 64)
                /// 先钳位后截断:两者都单调,且 0 / 64 都是整数,结果与标量一致
                __m128d q   =   _mm_div_pd(_mm_mul_pd(dot, v64), len2);
                q   =   _mm_max_pd(_mm_min_pd(_mm_add_pd(q, _mm_set1_pd(0.5)), v64), zero);
                q   =   _mm_and_pd(q, ok);
                const   __m128d tv  =   _mm_cvtepi32_pd(_mm_cvttpd_epi32(q));
                _mm_storeu_pd(ideal[t], tv);

                for (int k = 0; k < 4; ++k)
                {
                    if (kt.kern[t][k] == 0) { continue; }
                    const   int     n   =   kt.node[t][k];
                    _mm_storeu_pd(acc[n], _mm_add_pd(_mm_loadu_pd(acc[n]),
                                                     _mm_mul_pd(_mm_set1_pd(double(kt.kern[t][k])), tv)));
                }
            }

            double  grid[k_gridCount][2];
            for (int i = 0; i < k_gridCount; ++i)
            {
                if (kt.den[i] > 0.0)
                {
                    _mm_storeu_pd(grid[i], _mm_div_pd(_mm_loadu_pd(acc[i]), _mm_set1_pd(kt.den[i])));
                }
                else
                {
                    _mm_storeu_pd(grid[i], zero);
                }
            }

            /// 雅可比迭代:残差按核分摊,核平方和归一化
            for (int iter = 0; iter < 4; ++iter)
            {
                double  rAcc[k_gridCount][2];
                for (int i = 0; i < k_gridCount; ++i)   { _mm_storeu_pd(rAcc[i], zero); }
                for (int t = 0; t < k_texelCount; ++t)
                {
                    __m128d sum =   _mm_set1_pd(8.0);
                    for (int k = 0; k < 4; ++k)
                    {
                        if (kt.kern[t][k] == 0) { continue; }
                        sum =   _mm_add_pd(sum, _mm_mul_pd(_mm_set1_pd(double(kt.kern[t][k])),
                                                           _mm_loadu_pd(grid[kt.node[t][k]])));
                    }
                    /// sum / 16 与 sum * 0.0625 在二进制浮点上完全等价(16 是 2 的幂)
                    const   __m128d resid   =   _mm_sub_pd(_mm_loadu_pd(ideal[t]),
                                                           _mm_mul_pd(sum, _mm_set1_pd(0.0625)));
                    for (int k = 0; k < 4; ++k)
                    {
                        if (kt.kern[t][k] == 0) { continue; }
                        const   int     n   =   kt.node[t][k];
                        _mm_storeu_pd(rAcc[n], _mm_add_pd(_mm_loadu_pd(rAcc[n]),
                                                          _mm_mul_pd(_mm_set1_pd(double(kt.kern[t][k])), resid)));
                    }
                }
                for (int i = 0; i < k_gridCount; ++i)
                {
                    if (kt.rDen[i] > 0.0)
                    {
                        const   __m128d inc =   _mm_div_pd(_mm_loadu_pd(rAcc[i]), _mm_set1_pd(kt.rDen[i]));
                        const   __m128d nv  =   _mm_add_pd(_mm_loadu_pd(grid[i]), inc);
                        _mm_storeu_pd(grid[i], _mm_max_pd(_mm_min_pd(nv, v64), zero));
                    }
                }
            }

            /// 量化:逐块调用 16 路量化搜索内核
            int     qv[2][k_gridCount];
            for (int i = 0; i < k_gridCount; ++i)
            {
                const   __m128d q   =   _mm_max_pd(_mm_min_pd(_mm_add_pd(_mm_loadu_pd(grid[i]),
                                                                         _mm_set1_pd(0.5)), v64), zero);
                int     tv[4];
                _mm_storeu_si128(reinterpret_cast<__m128i*>(tv), _mm_cvttpd_epi32(q));
                qv[0][i]    =   tv[0];
                qv[1][i]    =   tv[1];
            }
            for (int l = 0; l < 2; ++l)
            {
                int     idx[k_gridCount];
                sse2QuantizeGrid(qv[l], idx);
                for (int i = 0; i < k_gridCount; ++i)
                {
                    b.wIdx[i][l]    =   idx[i];
                    b.wVal[i][l]    =   weightValueOf(idx[i]);
                }
            }
        }

        /// <summary>
        /// 一次端点细化:固定(已量化的)权重做逐通道最小二乘
        /// </summary>
        /// <param name="b">输入/输出:批次状态(读 texel / wVal,写 ep0 / ep1)</param>
        void    sse2RefineOnce(Batch2& b)
        {
            const   TexelKernelTable&   kt      =   k_texelKernelTable;
            const   __m128d             zero    =   _mm_setzero_pd();
            const   __m128d             v64     =   _mm_set1_pd(64.0);
            const   __m128d             v255    =   _mm_set1_pd(255.0);

            /// 上采样:tw = (8 + Σ kern*wVal) >> 4
            /// 和是精确整数,除以 16 在 double 上精确,截断即等价于右移 4
            double  tw[k_texelCount][2];
            for (int t = 0; t < k_texelCount; ++t)
            {
                __m128d s   =   _mm_set1_pd(8.0);
                for (int k = 0; k < 4; ++k)
                {
                    if (kt.kern[t][k] == 0) { continue; }
                    const   __m128d wv  =   _mm_cvtepi32_pd(
                                                _mm_loadl_epi64(
                                                    reinterpret_cast<const __m128i*>(b.wVal[kt.node[t][k]])));
                    s   =   _mm_add_pd(s, _mm_mul_pd(_mm_set1_pd(double(kt.kern[t][k])), wv));
                }
                _mm_storeu_pd(tw[t], _mm_cvtepi32_pd(_mm_cvttpd_epi32(_mm_mul_pd(s, _mm_set1_pd(0.0625)))));

            }

            /// 权重矩 a/b/c(每通道独立,texel 升序)
            __m128d ma  =   zero;
            __m128d mb  =   zero;
            __m128d mc  =   zero;
            for (int t = 0; t < k_texelCount; ++t)
            {
                const   __m128d w   =   _mm_loadu_pd(tw[t]);
                const   __m128d iw  =   _mm_sub_pd(v64, w);
                ma  =   _mm_add_pd(ma, _mm_mul_pd(iw, iw));
                mb  =   _mm_add_pd(mb, _mm_mul_pd(iw, w));
                mc  =   _mm_add_pd(mc, _mm_mul_pd(w, w));
            }
            const   __m128d det     =   _mm_sub_pd(_mm_mul_pd(ma, mc), _mm_mul_pd(mb, mb));
            const   __m128d solvem  =   _mm_cmpgt_pd(
                                            _mm_andnot_pd(_mm_set1_pd(-0.0), det), _mm_set1_pd(1e-9));
            const   __m128d noAlpha =   _mm_castsi128_pd(
                                            _mm_loadu_si128(reinterpret_cast<const __m128i*>(b.noAlpha)));

            for (int c = 0; c < 4; ++c)
            {
                __m128d d0  =   zero;
                __m128d d1  =   zero;
                for (int t = 0; t < k_texelCount; ++t)
                {
                    const   __m128d w   =   _mm_loadu_pd(tw[t]);
                    const   __m128d iw  =   _mm_sub_pd(v64, w);
                    /// 与标量同口径:double(rgba) * 64.0(2 的幂,精确)
                    const   __m128d v   =   _mm_mul_pd(_mm_loadu_pd(b.texel[t][c]), v64);
                    d0  =   _mm_add_pd(d0, _mm_mul_pd(iw, v));
                    d1  =   _mm_add_pd(d1, _mm_mul_pd(w, v));
                }

                const   __m128d e0  =   _mm_loadu_pd(b.ep0[c]);
                const   __m128d e1  =   _mm_loadu_pd(b.ep1[c]);
                __m128d n0  =   _mm_div_pd(_mm_sub_pd(_mm_mul_pd(d0, mc), _mm_mul_pd(d1, mb)), det);
                __m128d n1  =   _mm_div_pd(_mm_sub_pd(_mm_mul_pd(ma, d1), _mm_mul_pd(mb, d0)), det);
                /// SSE2 没有 blendv:用 and/andnot/or 按掩码选择
                n0  =   _mm_or_pd(_mm_and_pd(solvem, n0), _mm_andnot_pd(solvem, e0));
                n1  =   _mm_or_pd(_mm_and_pd(solvem, n1), _mm_andnot_pd(solvem, e1));
                n0  =   _mm_max_pd(_mm_min_pd(n0, v255), zero);
                n1  =   _mm_max_pd(_mm_min_pd(n1, v255), zero);
                if (c == 3)
                {
                    /// 不透明块(chans=3)不参与 alpha 拟合,保持原值
                    n0  =   _mm_or_pd(_mm_and_pd(noAlpha, e0), _mm_andnot_pd(noAlpha, n0));
                    n1  =   _mm_or_pd(_mm_and_pd(noAlpha, e1), _mm_andnot_pd(noAlpha, n1));
                }
                _mm_storeu_pd(b.ep0[c], n0);
                _mm_storeu_pd(b.ep1[c], n1);
            }
        }

        /// <summary>
        /// 2 块合批:两轮"权重拟合 → 端点细化"
        /// </summary>
        /// <param name="rgba">2 个块的 texel(紧凑 RGBA8)</param>
        /// <param name="chans">2 个块各自的通道数(3 或 4)</param>
        /// <param name="ep0">输入/输出:2 个块的端点 0([块通道][颜色通道])</param>
        /// <param name="ep1">输入/输出:2 个块的端点 1</param>
        /// <param name="wIdx">输出:2 个块的网格量化索引([块通道][节点])</param>
        /// <param name="wVal">输出:2 个块的网格反量化权重</param>
        void    sse2FitRefineBatch(const uint8* const* rgba,const int* chans,
                                   double* ep0,double* ep1,int* wIdx,int* wVal)
        {
            Batch2  b;
            buildBatch2(b, rgba, chans, ep0, ep1);
            for (int iter = 0; iter < 2; ++iter)
            {
                sse2FitOnce(b);
                sse2RefineOnce(b);
            }
            for (int c = 0; c < 4; ++c)
            {
                for (int l = 0; l < 2; ++l)
                {
                    ep0[size_t(l) * 4 + size_t(c)]  =   b.ep0[c][l];
                    ep1[size_t(l) * 4 + size_t(c)]  =   b.ep1[c][l];
                }
            }
            for (int i = 0; i < k_gridCount; ++i)
            {
                for (int l = 0; l < 2; ++l)
                {
                    wIdx[size_t(l) * k_gridCount + size_t(i)]   =   b.wIdx[i][l];
                    wVal[size_t(l) * k_gridCount + size_t(i)]   =   b.wVal[i][l];
                }
            }
        }

        /// <summary>
        /// 2 块合批:一次权重拟合
        /// </summary>
        /// <param name="rgba">2 个块的 texel(紧凑 RGBA8)</param>
        /// <param name="chans">2 个块各自的通道数(3 或 4)</param>
        /// <param name="ep0">2 个块的端点 0([块通道][颜色通道])</param>
        /// <param name="ep1">2 个块的端点 1</param>
        /// <param name="wIdx">输出:2 个块的网格量化索引([块通道][节点])</param>
        /// <param name="wVal">输出:2 个块的网格反量化权重</param>
        void    sse2FitBatch(const uint8* const* rgba,const int* chans,
                             const double* ep0,const double* ep1,int* wIdx,int* wVal)
        {
            Batch2  b;
            buildBatch2(b, rgba, chans, ep0, ep1);
            sse2FitOnce(b);
            for (int i = 0; i < k_gridCount; ++i)
            {
                for (int l = 0; l < 2; ++l)
                {
                    wIdx[size_t(l) * k_gridCount + size_t(i)]   =   b.wIdx[i][l];
                    wVal[size_t(l) * k_gridCount + size_t(i)]   =   b.wVal[i][l];
                }
            }
        }
#endif

#if defined(FEASTC6X6_AVX2_AVAILABLE)
        /// <summary>
        /// AVX2 内核表(实现位于本文件的 AVX2 段)
        /// </summary>
        /// <returns>内核表引用</returns>
        const   EncodeKernels&  kernelsAVX2()
        {
            static  const   EncodeKernels   k_table =
            {
                astc6x6Avx2SameColor,
                astc6x6Avx2Opaque,
                astc6x6Avx2FarthestPair,
                astc6x6Avx2QuantizeGrid,
                astc6x6Avx2RefineEndpoints,
            };
            return  k_table;
        }
#endif

        /// <summary>
        /// 由当前端点求每个 texel 的理想权重,拟合成网格权重后量化
        ///
        /// 拟合分两步:
        ///   1) 初值:按双线性核做加权平均(核和 = 16,与解码端上采样同口径)
        ///   2) 雅可比迭代:把当前重建权重与理想权重的残差按核分摊到节点,
        ///      用核平方和归一化,4 轮即可逼近最小二乘解
        /// 这样当权重网格小于块尺寸(6x6/8x8 用 4x4 网格)时,
        /// 不会因为"简单平均"而带来明显偏差
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <param name="chans">参与拟合的通道数(3 或 4)</param>
        /// <param name="ep0">端点 0</param>
        /// <param name="ep1">端点 1</param>
        /// <param name="wIdx">输出:网格量化索引</param>
        /// <param name="wVal">输出:网格反量化权重</param>
        /// <param name="kq">编码内核(提供网格权重量化)</param>
        void    fitGridWeights(const uint8* rgba,int chans,const double* ep0,const double* ep1,
                               int* wIdx,int* wVal,const EncodeKernels& kq)
        {
            const   TexelKernelTable&   kt      =   k_texelKernelTable;

            double  ideal[k_texelCount];

            double  d[4];
            double  len2    =   0.0;
            for (int c = 0; c < chans; ++c)
            {
                d[c]    =   ep1[c] - ep0[c];
                len2    +=  d[c] * d[c];
            }

            double  acc[k_gridCount];
            for (int i = 0; i < k_gridCount; ++i)   { acc[i] = 0.0; }
            for (int t = 0; t < k_texelCount; ++t)
            {
                int     tv  =   0;
                if (len2 > 1e-9)
                {
                    double  dot =   0.0;
                    const   uint8*  p   =   rgba + t * 4;
                    for (int c = 0; c < chans; ++c)
                    {
                        dot +=  (double(p[c]) - ep0[c]) * d[c];
                    }
                    tv  =   clampInt(int(dot * 64.0 / len2 + 0.5), 0, 64);
                }
                ideal[t]    =   double(tv);

                for (int k = 0; k < 4; ++k)
                {
                    if (kt.kern[t][k] == 0) { continue; }
                    acc[kt.node[t][k]]  +=  double(kt.kern[t][k]) * double(tv);
                }
            }

            double  grid[k_gridCount];
            for (int i = 0; i < k_gridCount; ++i)
            {
                grid[i] =   (kt.den[i] > 0.0) ? (acc[i] / kt.den[i]) : 0.0;
            }

            /// 雅可比迭代:残差按核分摊,核平方和归一化
            for (int iter = 0; iter < 4; ++iter)
            {
                double  rAcc[k_gridCount];
                for (int i = 0; i < k_gridCount; ++i)   { rAcc[i] = 0.0; }
                for (int t = 0; t < k_texelCount; ++t)
                {
                    double  sum =   8.0;
                    for (int k = 0; k < 4; ++k)
                    {
                        if (kt.kern[t][k] == 0) { continue; }
                        sum +=  double(kt.kern[t][k]) * grid[kt.node[t][k]];
                    }
                    const   double  resid   =   ideal[t] - sum / 16.0;
                    for (int k = 0; k < 4; ++k)
                    {
                        if (kt.kern[t][k] == 0) { continue; }
                        rAcc[kt.node[t][k]] +=  double(kt.kern[t][k]) * resid;
                    }
                }
                for (int i = 0; i < k_gridCount; ++i)
                {
                    if (kt.rDen[i] > 0.0) { grid[i] = clampDouble(grid[i] + rAcc[i] / kt.rDen[i], 0.0, 64.0); }
                }
            }

            int     qv[k_gridCount];
            for (int i = 0; i < k_gridCount; ++i)
            {
                qv[i]   =   clampInt(int(grid[i] + 0.5), 0, 64);
            }
            kq.quantizeGrid(qv, wIdx);
            for (int i = 0; i < k_gridCount; ++i)
            {
                wVal[i] =   weightValueOf(wIdx[i]);
            }
        }

        /// <summary>
        /// 固定(已量化的)权重,用最小二乘细化两个端点
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <param name="chans">参与拟合的通道数(3 或 4)</param>
        /// <param name="wVal">网格反量化权重</param>
        /// <param name="ep0">输入/输出:端点 0</param>
        /// <param name="ep1">输入/输出:端点 1</param>
        /// <param name="kq">编码内核(提供端点细化)</param>
        void    refineEndpoints(const uint8* rgba,int chans,const int* wVal,double* ep0,double* ep1,
                                const EncodeKernels& kq)
        {
            int     tw[k_texelCount];
            upsampleWeights(wVal, tw);

            double  a   =   0.0;
            double  b   =   0.0;
            double  c   =   0.0;
            for (int t = 0; t < k_texelCount; ++t)
            {
                double  w   =   double(tw[t]);
                double  iw  =   64.0 - w;
                a   +=  iw * iw;
                b   +=  iw * w;
                c   +=  w * w;
            }
            kq.refineEndpoints(rgba, chans, tw, a, b, c, ep0, ep1);
        }

        /// <summary>
        /// 写 void-extent 常色块(整块同色时无损)
        /// </summary>
        /// <param name="color">RGBA8 颜色</param>
        /// <param name="outBlock">目标块(16 字节)</param>
        void    writeConstantBlock(const uint8* color,uint8* outBlock)
        {
            uint8   tmp[16] =   { 0 };
            writeBits(tmp, 0x1FC, 9, 0);        // 块模式 bits0..8
            writeBits(tmp, 0, 1, 9);            // HDR 标志 = 0(LDR)
            writeBits(tmp, 3, 2, 10);           // 保留位 = 3
            writeBits(tmp, 0x1FFF, 13, 12);     // vxLowS
            writeBits(tmp, 0x1FFF, 13, 25);     // vxHighS
            writeBits(tmp, 0x1FFF, 13, 38);     // vxLowT
            writeBits(tmp, 0x1FFF, 13, 51);     // vxHighT
            for (int c = 0; c < 4; ++c)
            {
                int     v16 =   int(color[c]) * 257;
                tmp[8 + c * 2 + 0]  =   uint8(v16 & 0xFF);
                tmp[8 + c * 2 + 1]  =   uint8(v16 >> 8);
            }
            std::memcpy(outBlock, tmp, 16);
        }

        // ------------------------------------------------------------------
        // 单块编码分阶段实现
        //
        // 阶段 A:块级判定(同色 / CEM)+ 端点初值
        // 阶段 B:两轮"权重拟合 → 端点细化"
        // 阶段 C:端点量化与排序修正
        // 阶段 D:用量化后的端点重算一次权重
        // 阶段 E:位流组装
        //
        // 拆开的原因:AVX2 后端可以一次处理 4 个块的阶段 B / D(每个块占一个
        // 向量通道,节点与核权重在同一通道位置完全相同,不存在跨通道的数据相关),
        // 而阶段 A / C / E 依赖标量分支与位打包,按块串行更划算。
        // 标量后端仍然逐块跑完 A→E,结果与拆分前逐字节相同。
        // ------------------------------------------------------------------
        /// <summary>
        /// 单块编码的中间状态
        /// </summary>
        struct  EncodeState
        {
            /// 整块同色,直接输出常色块(此时其余字段无意义)
            bool    constant;
            /// 参与拟合的通道数(3 或 4)
            int     chans;
            /// CEM:8 = RGB direct,12 = RGBA direct
            int     cem;
            /// 端点整数个数(6 或 8)
            int     integerCount;
            /// 端点量化级别
            int     epLevel;
            /// 端点(拟合结果)
            double  ep0[4];
            double  ep1[4];
            /// 量化后的端点值 / 索引(按通道交织 r0,r1,g0,g1,...)
            int     epVal[8];
            int     epIdx[8];
            /// 网格量化索引与反量化权重
            int     wIdx[k_gridCount];
            int     wVal[k_gridCount];
        };

        /// <summary>
        /// 阶段 A:同色判定、CEM 选择、端点初值(块内最远点对)
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <param name="st">输出:块状态</param>
        /// <param name="kq">编码内核</param>
        void    prepareBlock(const uint8* rgba,EncodeState& st,const EncodeKernels& kq)
        {
            for (int c = 0; c < 4; ++c)
            {
                st.ep0[c]   =   0.0;
                st.ep1[c]   =   0.0;
            }
            st.ep0[3]   =   255.0;
            st.ep1[3]   =   255.0;
            for (int c = 0; c < 8; ++c)
            {
                st.epVal[c] =   0;
                st.epIdx[c] =   0;
            }
            for (int i = 0; i < k_gridCount; ++i)
            {
                st.wIdx[i]  =   0;
                st.wVal[i]  =   0;
            }
            st.chans    =   3;
            st.cem      =   8;
            st.integerCount =   6;
            st.epLevel  =   4;

            /// 整块同色 → 常色块
            st.constant =   kq.isSameColor(rgba);
            if (st.constant)    { return; }

            /// alpha 全 255 用 CEM=8(RGB direct + 蓝收缩),否则 CEM=12(RGBA direct)
            const   bool    alphaOpaque =   kq.isOpaque(rgba);
            st.cem      =   alphaOpaque ? 8 : 12;
            st.chans    =   alphaOpaque ? 3 : 4;

            /// 端点初值:块内最远点对
            int     bestA   =   0;
            int     bestB   =   1;
            int     bestD   =   -1;
            kq.farthestPair(rgba, st.chans, bestA, bestB, bestD);
            for (int c = 0; c < st.chans; ++c)
            {
                st.ep0[c]   =   double(rgba[size_t(bestA) * 4 + c]);
                st.ep1[c]   =   double(rgba[size_t(bestB) * 4 + c]);
            }
            /// CEM 的交换分支会把 RGB 与 alpha 拆散,因此先保证 ep0 的 RGB 和不大于 ep1
            const   int     sum0    =   int(st.ep0[0]) + int(st.ep0[1]) + int(st.ep0[2]);
            const   int     sum1    =   int(st.ep1[0]) + int(st.ep1[1]) + int(st.ep1[2]);
            if (sum0 > sum1)
            {
                for (int c = 0; c < 4; ++c)
                {
                    const   double  tv  =   st.ep0[c];
                    st.ep0[c]   =   st.ep1[c];
                    st.ep1[c]   =   tv;
                }
            }
        }

        /// <summary>
        /// 阶段 B:两轮"权重拟合 → 端点最小二乘细化"(两轮足够收敛)
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <param name="st">输入/输出:块状态</param>
        /// <param name="kq">编码内核</param>
        void    fitRefineBlock(const uint8* rgba,EncodeState& st,const EncodeKernels& kq)
        {
            for (int iter = 0; iter < 2; ++iter)
            {
                fitGridWeights(rgba, st.chans, st.ep0, st.ep1, st.wIdx, st.wVal, kq);
                refineEndpoints(rgba, st.chans, st.wVal, st.ep0, st.ep1, kq);
            }
        }

        /// <summary>
        /// 阶段 C:端点量化级别选择 + 量化 + 排序修正
        /// </summary>
        /// <param name="st">输入/输出:块状态</param>
        void    quantizeEndpoints(EncodeState& st)
        {
            /// 端点量化级别按剩余位预算自动选择(规则与解码端一致)
            st.integerCount =   (st.cem == 8) ? 6 : 8;
            const   int     colorBits   =   111 - k_weightBits;
            int             epLevel     =   4;
            for (int ql = 20; ql >= 4; --ql)
            {
                if (iseBitCount(st.integerCount, ql) <= colorBits)  { epLevel = ql; break; }
            }
            st.epLevel  =   epLevel;

            /// 端点量化 + 排序修正(交换后同步把权重取反,保持梯度方向)
            /// 注意:ASTC 的 RGB/RGBA 端点整数流按通道交织(r0,r1,g0,g1,...),
            /// 与 CEM=9/13 的 delta 排列一致,编码时必须按此顺序写入
            const   uint8*              tbl =   k_eqTable[epLevel];
            const   EndpointQuantizer&  qz  =   endpointQuantizer();
            int     quant[8]    =   { 0 };
            for (int c = 0; c < st.chans; ++c)
            {
                quant[2 * c + 0]    =   qz.index[epLevel][clampInt(int(st.ep0[c] + 0.5), 0, 255)];
                quant[2 * c + 1]    =   qz.index[epLevel][clampInt(int(st.ep1[c] + 0.5), 0, 255)];
                st.epVal[2 * c + 0] =   int(tbl[quant[2 * c + 0]]);
                st.epVal[2 * c + 1] =   int(tbl[quant[2 * c + 1]]);
            }
            const   int     sum0    =   st.epVal[0] + st.epVal[2] + st.epVal[4];
            const   int     sum1    =   st.epVal[1] + st.epVal[3] + st.epVal[5];
            if (sum0 > sum1)
            {
                /// 解码端的交换分支会把 RGB 与 alpha 拆散,故这里主动交换两个端点
                for (int c = 0; c < st.chans; ++c)
                {
                    const   int     tv  =   st.epVal[2 * c + 0];
                    st.epVal[2 * c + 0] =   st.epVal[2 * c + 1];
                    st.epVal[2 * c + 1] =   tv;
                    const   int     tq  =   quant[2 * c + 0];
                    quant[2 * c + 0]    =   quant[2 * c + 1];
                    quant[2 * c + 1]    =   tq;
                }
                /// 权重镜像:反向表第 (n-1-i) 项恰为 64 - 第 i 项,故可直接反射索引
                const   int     n   =   k_weightCount[k_weightLevel];
                for (int i = 0; i < k_gridCount; ++i)   { st.wIdx[i] = (n - 1) - st.wIdx[i]; }
            }
            for (int c = 0; c < st.integerCount; ++c)   { st.epIdx[c] = quant[c]; }
        }

        /// <summary>
        /// 阶段 D:用最终端点重算一次权重,减少端点量化带来的偏差
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <param name="st">输入/输出:块状态</param>
        /// <param name="kq">编码内核</param>
        void    fitFinalBlock(const uint8* rgba,EncodeState& st,const EncodeKernels& kq)
        {
            double  q0[4]   =   { 0, 0, 0, 255 };
            double  q1[4]   =   { 0, 0, 0, 255 };
            for (int c = 0; c < st.chans; ++c)
            {
                q0[c]   =   double(st.epVal[2 * c + 0]);
                q1[c]   =   double(st.epVal[2 * c + 1]);
            }
            fitGridWeights(rgba, st.chans, q0, q1, st.wIdx, st.wVal, kq);
        }

        /// <summary>
        /// 阶段 E:组装 16 字节块
        /// </summary>
        /// <param name="st">块状态</param>
        /// <param name="outBlock">目标块(16 字节)</param>
        void    writeBlock(const EncodeState& st,uint8* outBlock)
        {
            /// 模式/分区数/CEM/端点写在低位,权重从 bit127 反向填充
            /// 做法是先把"低 64bit 头 + 端点"写进 block,再整体按字节位反转取到
            /// bswap,此时 bswap 的 bit0 就对应 block 的 bit127,可直接从 bswap
            /// 的 bit0 起写权重位流,最后再反转回 block(与解码端读法严格互逆)
            uint8   block[16]   =   { 0 };
            writeBits(block, uint32(k_blockMode), 11, 0);
            writeBits(block, 0, 2, 11);                 // 分区数 - 1 = 0
            writeBits(block, uint32(st.cem), 4, 13);

            uint8   epIse[8];
            for (int c = 0; c < st.integerCount; ++c)   { epIse[c] = uint8(st.epIdx[c]); }
            encodeIse(st.epLevel, st.integerCount, epIse, block, 17);

            uint8   bswap[16];
            for (int i = 0; i < 16; ++i)    { bswap[i] = bitReverse8(block[15 - i]); }

            uint8   wIse[k_gridCount];
            for (int i = 0; i < k_gridCount; ++i)   { wIse[i] = uint8(st.wIdx[i]); }
            encodeIse(k_weightLevel, k_gridCount, wIse, bswap, 0);

            for (int i = 0; i < 16; ++i)    { block[15 - i] = bitReverse8(bswap[i]); }

            std::memcpy(outBlock, block, 16);
        }

        /// <summary>
        /// 单块编码(单分区 + 端点优化)
        /// </summary>
        /// <param name="rgba">源块 RGBA8</param>
        /// <param name="outBlock">目标块(16 字节)</param>
        /// <param name="kq">编码内核(标量 / SSE2 / AVX2 之一,三者结果一致)</param>
        void    encodeBlockInternal(const uint8* rgba,uint8* outBlock,const EncodeKernels& kq)
        {
            EncodeState st;
            prepareBlock(rgba, st, kq);
            if (st.constant)    { writeConstantBlock(rgba, outBlock); return; }
            fitRefineBlock(rgba, st, kq);
            quantizeEndpoints(st);
            fitFinalBlock(rgba, st, kq);
            writeBlock(st, outBlock);
        }
    }

    // ----------------------------------------------------------------------
    // 公共接口
    // ----------------------------------------------------------------------
    bool    FEAstc6x6::isValidFormat(FEFormat fmt)
    {
        return  fmt == FMT_ASTC_6x6_UNORM || fmt == FMT_ASTC_6x6_SRGB;
    }

    uint32  FEAstc6x6::blockByteOf(FEFormat fmt)
    {
        return  isValidFormat(fmt) ? BLOCK_BYTES : 0;
    }

    // ----------------------------------------------------------------------
    // 编码后端解析与整图循环
    // ----------------------------------------------------------------------
    namespace
    {
        /// <summary>
        /// 解析可用编码后端:请求的后端不可用(或未指定)时回退到最优可用实现
        /// </summary>
        /// <param name="backend">请求的后端</param>
        /// <returns>实际使用的后端(不会是 BACKEND_AUTO)</returns>
        FEAstc6x6::EBackend    resolveBackend(FEAstc6x6::EBackend backend)
        {
            if (backend == FEAstc6x6::BACKEND_AUTO || !FEAstc6x6::isBackendAvailable(backend))
            {
                return  FEAstc6x6::bestBackend();
            }
            return  backend;
        }

        /// <summary>
        /// 取指定后端的内核表(不可用时回落到标量)
        /// </summary>
        /// <param name="backend">已解析的后端</param>
        /// <returns>内核表引用</returns>
        const   EncodeKernels&  kernelsOf(FEAstc6x6::EBackend backend)
        {
            switch (backend)
            {
            case    FEAstc6x6::BACKEND_SSE2:
#if defined(FEASTC6X6_SSE2_AVAILABLE)
                return  kernelsSSE2();
#else
                break;
#endif
            case    FEAstc6x6::BACKEND_AVX2:
#if defined(FEASTC6X6_AVX2_AVAILABLE)
                if (astc6x6Avx2Supported()) { return  kernelsAVX2(); }
#endif
                break;
            default:
                break;
            }
            return  kernelsScalar();
        }

        /// <summary>
        /// 取一个块的 texel(边缘块用复制边界像素补齐到块对齐)
        /// </summary>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="height">源图高度(像素)</param>
        /// <param name="bw">块列数</param>
        /// <param name="index">块线性下标(行优先)</param>
        /// <param name="texels">输出:块 texel(紧凑 RGBA8)</param>
        void    gatherBlock(const uint8* rgba,uint32 width,uint32 height,uint32 bw,
                            uint32 index,uint8* texels)
        {
            const   uint32  bx  =   index % bw;
            const   uint32  by  =   index / bw;
            for (int y = 0; y < k_blockHeight; ++y)
            {
                int     sy  =   int(by * FEAstc6x6::BLOCK_HEIGHT + uint32(y));
                if (sy >= int(height))  { sy = int(height) - 1; }
                for (int x = 0; x < k_blockWidth; ++x)
                {
                    int     sx  =   int(bx * FEAstc6x6::BLOCK_WIDTH + uint32(x));
                    if (sx >= int(width))   { sx = int(width) - 1; }
                    std::memcpy(texels + (y * k_blockWidth + x) * 4,
                                rgba + (size_t(sy) * width + size_t(sx)) * 4, 4);
                }
            }
        }

#if defined(FEASTC6X6_SSE2_AVAILABLE) || defined(FEASTC6X6_AVX2_AVAILABLE)
        /// 合批内核签名:一次处理"通道数"个块的"权重拟合 + 端点细化"
        using   BatchFitRefineFn    =   void (*)(const uint8* const*,const int*,
                                                 double*,double*,int*,int*);
        /// 合批内核签名:一次处理"通道数"个块的权重拟合
        using   BatchFitFn          =   void (*)(const uint8* const*,const int*,
                                                 const double*,const double*,int*,int*);

        /// 单批最多块数(SSE2 2 块,AVX2 4 块)
        constexpr   uint32  k_maxBatch  =   4;

        /// <summary>
        /// 合批整图压缩:一次处理 lanes 个块(SSE2 = 2,AVX2 = 4)
        ///
        /// 单块内部的双精度累加是严格串行的(残差/权重按 texel 升序逐项累加),
        /// 逐块向量化只能让 lanes 个 texel 共用一个双精度通道,收益受限于
        /// "同一节点的累加顺序不能变"。改成"一个块占一个向量通道"后,
        /// 节点下标与核权重在所有通道上完全相同(同块尺寸、同网格),
        /// 每个通道的运算序列与标量逐项相同 → 仍然逐字节一致,而并行度是满的。
        /// </summary>
        /// <param name="kq">编码内核(块级判定与标量尾部仍用它)</param>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="height">源图高度(像素)</param>
        /// <param name="outBlocks">目标块缓冲</param>
        /// <param name="lanes">每批块数</param>
        /// <param name="fitRefine">批处理"拟合 + 细化"内核</param>
        /// <param name="fit">批处理"单次拟合"内核</param>
        void    compressImageBatched(const EncodeKernels& kq,const uint8* rgba,
                                     uint32 width,uint32 height,uint8* outBlocks,
                                     uint32 lanes,BatchFitRefineFn fitRefine,BatchFitFn fit)
        {
            const   uint32  bw      =   (width  + FEAstc6x6::BLOCK_WIDTH  - 1) / FEAstc6x6::BLOCK_WIDTH;
            const   uint32  bh      =   (height + FEAstc6x6::BLOCK_HEIGHT - 1) / FEAstc6x6::BLOCK_HEIGHT;
            const   uint32  total   =   bw * bh;

            const   uint8*  laneRgba[k_maxBatch];
            int     laneChans[k_maxBatch];
            /// 端点按 [块通道][颜色通道] 排布,便于传进合批内核
            double  ep0[k_maxBatch][4];
            double  ep1[k_maxBatch][4];
            int     wIdx[k_maxBatch][k_gridCount];
            int     wVal[k_maxBatch][k_gridCount];
            uint8   texels[k_maxBatch][k_texelCount * 4];
            EncodeState st[k_maxBatch];

            for (uint32 base = 0; base < total; base += lanes)
            {
                const   uint32  n   =   ((total - base) >= lanes) ? lanes : (total - base);

                /// 不足 lanes 块时用最后一块的数据补满通道(写回时按实际块数裁剪)
                for (uint32 l = 0; l < lanes; ++l)
                {
                    const   uint32  index   =   base + ((l < n) ? l : (n - 1));
                    gatherBlock(rgba, width, height, bw, index, texels[l]);
                    laneRgba[l] =   texels[l];
                    prepareBlock(texels[l], st[l], kq);
                    laneChans[l]    =   st[l].chans;
                    for (int c = 0; c < 4; ++c)
                    {
                        ep0[l][c]   =   st[l].ep0[c];
                        ep1[l][c]   =   st[l].ep1[c];
                    }
                }

                /// 阶段 B:两轮"权重拟合 → 端点细化"
                fitRefine(laneRgba, laneChans, &ep0[0][0], &ep1[0][0], &wIdx[0][0], &wVal[0][0]);

                /// 阶段 C:端点量化(标量分支,逐块)
                double  q0[k_maxBatch][4];
                double  q1[k_maxBatch][4];
                for (uint32 l = 0; l < lanes; ++l)
                {
                    for (int c = 0; c < k_gridCount; ++c)
                    {
                        st[l].wIdx[c]   =   wIdx[l][c];
                        st[l].wVal[c]   =   wVal[l][c];
                    }
                    for (int c = 0; c < 4; ++c)
                    {
                        st[l].ep0[c]    =   ep0[l][c];
                        st[l].ep1[c]    =   ep1[l][c];
                        q0[l][c]        =   0.0;
                        q1[l][c]        =   0.0;
                    }
                    q0[l][3]    =   255.0;
                    q1[l][3]    =   255.0;
                    if (!st[l].constant)
                    {
                        quantizeEndpoints(st[l]);
                        for (int c = 0; c < st[l].chans; ++c)
                        {
                            q0[l][c]    =   double(st[l].epVal[2 * c + 0]);
                            q1[l][c]    =   double(st[l].epVal[2 * c + 1]);
                        }
                    }
                }

                /// 阶段 D:用量化后的端点重算一次权重
                fit(laneRgba, laneChans, &q0[0][0], &q1[0][0], &wIdx[0][0], &wVal[0][0]);

                /// 阶段 E:位流组装与写回
                for (uint32 l = 0; l < n; ++l)
                {
                    uint8*  dst =   outBlocks + size_t(base + l) * FEAstc6x6::BLOCK_BYTES;
                    if (st[l].constant) { writeConstantBlock(texels[l], dst); continue; }
                    for (int c = 0; c < k_gridCount; ++c)
                    {
                        st[l].wIdx[c]   =   wIdx[l][c];
                        st[l].wVal[c]   =   wVal[l][c];
                    }
                    writeBlock(st[l], dst);
                }
            }
        }
#endif

        /// <summary>
        /// 指定内核的整图压缩实现(边缘复制补齐到块对齐)
        /// </summary>
        /// <param name="kq">编码内核</param>
        /// <param name="backend">已解析的后端(决定合批块数)</param>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素)</param>
        /// <param name="height">源图高度(像素)</param>
        /// <param name="outBlocks">目标块缓冲</param>
        void    compressImageWith(const EncodeKernels& kq,FEAstc6x6::EBackend backend,const uint8* rgba,
                                  uint32 width,uint32 height,uint8* outBlocks)
        {
#if defined(FEASTC6X6_SSE2_AVAILABLE)
            if (backend == FEAstc6x6::BACKEND_SSE2)
            {
                compressImageBatched(kq, rgba, width, height, outBlocks, 2,
                                     sse2FitRefineBatch, sse2FitBatch);
                return;
            }
#endif
#if defined(FEASTC6X6_AVX2_AVAILABLE)
            if (backend == FEAstc6x6::BACKEND_AVX2)
            {
                compressImageBatched(kq, rgba, width, height, outBlocks, 4,
                                     astc6x6Avx2FitRefineBatch, astc6x6Avx2FitBatch);
                return;
            }
#endif
            const   uint32  bw      =   (width  + FEAstc6x6::BLOCK_WIDTH  - 1) / FEAstc6x6::BLOCK_WIDTH;
            const   uint32  bh      =   (height + FEAstc6x6::BLOCK_HEIGHT - 1) / FEAstc6x6::BLOCK_HEIGHT;
            uint8   texels[k_texelCount * 4];

            for (uint32 by = 0; by < bh; ++by)
            {
                for (uint32 bx = 0; bx < bw; ++bx)
                {
                    gatherBlock(rgba, width, height, bw, by * bw + bx, texels);
                    encodeBlockInternal(texels, outBlocks + (size_t(by) * bw + bx) * FEAstc6x6::BLOCK_BYTES,
                                        kq);
                }
            }
        }
    }

    bool    FEAstc6x6::compressBlock(const uint8* rgba,uint8* outBlock)
    {
        return  compressBlock(BACKEND_AUTO, rgba, outBlock);
    }

    bool    FEAstc6x6::compressImage(const uint8* rgba,uint32 width,uint32 height,uint8* outBlocks)
    {
        return  compressImage(BACKEND_AUTO, rgba, width, height, outBlocks);
    }

    bool    FEAstc6x6::compressBlock(EBackend backend,const uint8* rgba,uint8* outBlock)
    {
        if (rgba == nullptr || outBlock == nullptr) { return  false; }
        encodeBlockInternal(rgba, outBlock, kernelsOf(resolveBackend(backend)));
        return  true;
    }

    bool    FEAstc6x6::compressImage(EBackend backend,const uint8* rgba,uint32 width,uint32 height,
                                     uint8* outBlocks)
    {
        if (rgba == nullptr || outBlocks == nullptr)    { return  false; }
        if (width == 0 || height == 0)                  { return  false; }
        const   EBackend    resolved    =   resolveBackend(backend);
        compressImageWith(kernelsOf(resolved), resolved, rgba, width, height, outBlocks);
        return  true;
    }

    bool    FEAstc6x6::compressBlockScalar(const uint8* rgba,uint8* outBlock)
    {
        return  compressBlock(BACKEND_SCALAR, rgba, outBlock);
    }

    bool    FEAstc6x6::compressImageScalar(const uint8* rgba,uint32 width,uint32 height,uint8* outBlocks)
    {
        return  compressImage(BACKEND_SCALAR, rgba, width, height, outBlocks);
    }

#if defined(FEASTC6X6_SSE2_AVAILABLE)
    bool    FEAstc6x6::compressBlockSSE2(const uint8* rgba,uint8* outBlock)
    {
        return  compressBlock(BACKEND_SSE2, rgba, outBlock);
    }

    bool    FEAstc6x6::compressImageSSE2(const uint8* rgba,uint32 width,uint32 height,uint8* outBlocks)
    {
        return  compressImage(BACKEND_SSE2, rgba, width, height, outBlocks);
    }
#endif

#if defined(FEASTC6X6_AVX2_AVAILABLE)
    bool    FEAstc6x6::compressBlockAVX2(const uint8* rgba,uint8* outBlock)
    {
        return  compressBlock(BACKEND_AVX2, rgba, outBlock);
    }

    bool    FEAstc6x6::compressImageAVX2(const uint8* rgba,uint32 width,uint32 height,uint8* outBlocks)
    {
        return  compressImage(BACKEND_AVX2, rgba, width, height, outBlocks);
    }
#endif

    bool    FEAstc6x6::isBackendAvailable(EBackend backend)
    {
        switch (backend)
        {
        case    BACKEND_AUTO:
        case    BACKEND_SCALAR:
            return  true;
        case    BACKEND_SSE2:
#if defined(FEASTC6X6_SSE2_AVAILABLE)
            return  true;
#else
            return  false;
#endif
        case    BACKEND_AVX2:
#if defined(FEASTC6X6_AVX2_AVAILABLE)
            return  astc6x6Avx2Supported();
#else
            return  false;
#endif
        default:
            return  false;
        }
    }

    FEAstc6x6::EBackend    FEAstc6x6::bestBackend()
    {
#if defined(FEASTC6X6_AVX2_AVAILABLE)
        if (astc6x6Avx2Supported()) { return  BACKEND_AVX2; }
#endif
#if defined(FEASTC6X6_SSE2_AVAILABLE)
        return  BACKEND_SSE2;
#else
        return  BACKEND_SCALAR;
#endif
    }

    const char* FEAstc6x6::backendName(EBackend backend)
    {
        switch (backend)
        {
        case    BACKEND_SCALAR: return  "Scalar";
        case    BACKEND_SSE2:   return  "SSE2";
        case    BACKEND_AVX2:   return  "AVX2";
        default:                return  "Auto";
        }
    }


    bool    FEAstc6x6::decompressBlock(const uint8* block,uint8* outRGBA)
    {
        if (block == nullptr || outRGBA == nullptr) { return  false; }

        if (!decodeBlock(block, outRGBA))
        {
            /// 非法块:统一写 error color(不透明洋红)
            for (int i = 0; i < k_texelCount; ++i)
            {
                outRGBA[size_t(i) * 4 + 0]  =   255;
                outRGBA[size_t(i) * 4 + 1]  =   0;
                outRGBA[size_t(i) * 4 + 2]  =   255;
                outRGBA[size_t(i) * 4 + 3]  =   255;
            }
        }
        return  true;
    }

    bool    FEAstc6x6::decompressImage(const uint8* blocks,uint32 width,uint32 height,uint8* outRGBA)
    {
        if (blocks == nullptr || outRGBA == nullptr)    { return  false; }
        if (width == 0 || height == 0)                  { return  false; }

        const   uint32  bw      =   (width  + BLOCK_WIDTH  - 1) / BLOCK_WIDTH;
        const   uint32  bh      =   (height + BLOCK_HEIGHT - 1) / BLOCK_HEIGHT;
        uint8   texels[k_texelCount * 4];

        for (uint32 by = 0; by < bh; ++by)
        {
            for (uint32 bx = 0; bx < bw; ++bx)
            {
                decompressBlock(blocks + (size_t(by) * bw + bx) * BLOCK_BYTES, texels);
                for (int y = 0; y < k_blockHeight; ++y)
                {
                    int     dy  =   int(by * BLOCK_HEIGHT + uint32(y));
                    if (dy >= int(height))  { continue; }
                    for (int x = 0; x < k_blockWidth; ++x)
                    {
                        int     dx  =   int(bx * BLOCK_WIDTH + uint32(x));
                        if (dx >= int(width))   { continue; }
                        std::memcpy(outRGBA + (size_t(dy) * width + size_t(dx)) * 4,
                                    texels + (y * k_blockWidth + x) * 4, 4);
                    }
                }
            }
        }
        return  true;
    }

#if defined(FEASTC6X6_AVX2_AVAILABLE)
    // AVX2 实现已并入本文件:GCC/Clang 需函数级目标特性,用 pragma 包住整段;MSVC 不校验 intrinsic 的目标特性
    #if defined(__clang__)
        #pragma clang attribute push (__attribute__((target("avx2"))), apply_to = function)
    #elif defined(__GNUC__)
        #pragma GCC push_options
        #pragma GCC target("avx2")
    #endif

    namespace
    {
        /// 每块 texel 数
        constexpr   int     k_texelCount_avx2    =   int(FEAstc6x6::BLOCK_WIDTH * FEAstc6x6::BLOCK_HEIGHT);
        /// 权重网格节点数(编码器固定 4x4 网格)
        constexpr   int     k_gridCount_avx2     =   16;
        /// 编码器权重量化级别:8 = QUANT_16(16 级)
        constexpr   int     k_weightLevel_avx2   =   8;
        /// 该级别的反量化表(与 FEAstc6x6.cpp 内的 k_weightUnquant[8] 相同)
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
    bool    astc6x6Avx2Supported()
    {
        static  const   bool    k_supported =   probeAvx2();
        return  k_supported;
    }

    /// <summary>
    /// AVX2 内核:整块 texel 是否完全相同
    /// </summary>
    /// <param name="rgba">源块 RGBA8</param>
    /// <returns>true:所有 texel 的 RGBA 完全相同</returns>
    bool    astc6x6Avx2SameColor(const uint8* rgba)
    {
        const   int     total   =   k_texelCount_avx2 * 4;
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
    bool    astc6x6Avx2Opaque(const uint8* rgba)
    {
        const   int     total       =   k_texelCount_avx2 * 4;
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
    void    astc6x6Avx2FarthestPair(const uint8* rgba,int chans,int& bestA,int& bestB,int& bestD)
    {
        const   __m128i zero128 =   _mm_setzero_si128();
        /// chans=3 时把 alpha 通道差值屏蔽为 0,等价于标量只累加 RGB
        const   __m256i mask    =   (chans >= 4) ? _mm256_set1_epi16(-1)
                                                 : _mm256_setr_epi16(-1, -1, -1, 0, -1, -1, -1, 0,
                                                                     -1, -1, -1, 0, -1, -1, -1, 0);

        int     dist[k_texelCount_avx2];
        bestA   =   0;
        bestB   =   1;
        bestD   =   -1;
        for (int i = 0; i < k_texelCount_avx2; ++i)
        {
            /// texel i 的 [r,g,b,a] 广播成 4 个 texel 的 16 位形式
            const   __m128i pi128   =   _mm_unpacklo_epi8(
                                            _mm_set1_epi32(int(*reinterpret_cast<const uint32*>(rgba + size_t(i) * 4))),
                                            zero128);
            const   __m256i pi      =   _mm256_broadcastsi128_si256(pi128);

            for (int j = 0; j < k_texelCount_avx2; j += 4)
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
            for (int j = i + 1; j < k_texelCount_avx2; ++j)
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
    void    astc6x6Avx2QuantizeGrid(const int* vals,int* idx)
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

        for (int k = 0; k < k_gridCount_avx2; ++k)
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
    void    astc6x6Avx2RefineEndpoints(const uint8* rgba,int chans,const int* tw,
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
        for (int t = 0; t < k_texelCount_avx2; ++t)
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
    // 4 块合批内核:一个块占一个双精度通道,供 FEAstc6x6.cpp 的整图压缩调用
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
        constexpr   int     k_gridWidth_avx2     =   4;
        constexpr   int     k_gridHeight_avx2    =   4;
        /// 块宽 / 块高(texel)
        constexpr   int     k_blockWidth_avx2    =   int(FEAstc6x6::BLOCK_WIDTH);
        constexpr   int     k_blockHeight_avx2   =   int(FEAstc6x6::BLOCK_HEIGHT);

        /// 每 texel 的网格节点 / 核权重 / 归一化分母(与主 TU 的预处理表同源)
        struct  BatchTable
        {
            int     node[k_texelCount_avx2][4];
            int     kern[k_texelCount_avx2][4];
            double  den[k_gridCount_avx2];
            double  rDen[k_gridCount_avx2];
        };

        /// <summary>
        /// 编译期展开合批预处理表
        /// </summary>
        /// <returns>预处理表</returns>
        constexpr   BatchTable  makeBatchTable()
        {
            BatchTable  tbl   =   {};
            for (int i = 0; i < k_gridCount_avx2; ++i)
            {
                tbl.den[i]  =   0.0;
                tbl.rDen[i] =   0.0;
            }
            for (int y = 0; y < k_blockHeight_avx2; ++y)
            {
                for (int x = 0; x < k_blockWidth_avx2; ++x)
                {
                    const   int     t   =   y * k_blockWidth_avx2 + x;
                    const   int     xwv =   ((((1024 + k_blockWidth_avx2 / 2) / (k_blockWidth_avx2 - 1)) * x
                                              * (k_gridWidth_avx2 - 1) + 32) >> 6);
                    const   int     ywv =   ((((1024 + k_blockHeight_avx2 / 2) / (k_blockHeight_avx2 - 1)) * y
                                              * (k_gridHeight_avx2 - 1) + 32) >> 6);
                    const   int     xFrac   =   xwv & 0xF;
                    const   int     yFrac   =   ywv & 0xF;
                    const   int     xInt    =   xwv >> 4;
                    const   int     yInt    =   ywv >> 4;
                    tbl.node[t][0]  =   xInt + yInt * k_gridWidth_avx2;
                    tbl.node[t][1]  =   tbl.node[t][0] + 1;
                    tbl.node[t][2]  =   tbl.node[t][0] + k_gridWidth_avx2;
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
            double      texel[k_texelCount_avx2][4][4];
            /// [通道][块通道]:两个端点
            double      ep0[4][4];
            double      ep1[4][4];
            /// [节点][块通道]:网格反量化权重 / 量化索引
            int         wVal[k_gridCount_avx2][4];
            int         wIdx[k_gridCount_avx2][4];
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
            for (int t = 0; t < k_texelCount_avx2; ++t)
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
            for (int i = 0; i < k_gridCount_avx2; ++i)
            {
                for (int l = 0; l < 4; ++l)
                {
                    wIdx[size_t(l) * k_gridCount_avx2 + size_t(i)]   =   b.wIdx[i][l];
                    wVal[size_t(l) * k_gridCount_avx2 + size_t(i)]   =   b.wVal[i][l];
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

            double  ideal[k_texelCount_avx2][4];
            double  acc[k_gridCount_avx2][4];
            for (int i = 0; i < k_gridCount_avx2; ++i)   { _mm256_storeu_pd(acc[i], zero); }

            for (int t = 0; t < k_texelCount_avx2; ++t)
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

            double  grid[k_gridCount_avx2][4];
            for (int i = 0; i < k_gridCount_avx2; ++i)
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
                double  rAcc[k_gridCount_avx2][4];
                for (int i = 0; i < k_gridCount_avx2; ++i)   { _mm256_storeu_pd(rAcc[i], zero); }
                for (int t = 0; t < k_texelCount_avx2; ++t)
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
                for (int i = 0; i < k_gridCount_avx2; ++i)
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
            int     qv[4][k_gridCount_avx2];
            for (int i = 0; i < k_gridCount_avx2; ++i)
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
                int     idx[k_gridCount_avx2];
                astc6x6Avx2QuantizeGrid(qv[l], idx);
                for (int i = 0; i < k_gridCount_avx2; ++i)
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
            double  tw[k_texelCount_avx2][4];
            for (int t = 0; t < k_texelCount_avx2; ++t)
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
            for (int t = 0; t < k_texelCount_avx2; ++t)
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
                for (int t = 0; t < k_texelCount_avx2; ++t)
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
    void    astc6x6Avx2FitRefineBatch(const uint8* const* rgba,const int* chans,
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
    void    astc6x6Avx2FitBatch(const uint8* const* rgba,const int* chans,
                                const double* ep0,const double* ep1,int* wIdx,int* wVal)
    {
        Batch4  b;
        buildBatch(b, rgba, chans, ep0, ep1);
        fitBatchOnce(b);
        storeBatchWeights(b, wIdx, wVal);
    }

    #if defined(__clang__)
        #pragma clang attribute pop
    #elif defined(__GNUC__)
        #pragma GCC pop_options
    #endif
#endif
}
