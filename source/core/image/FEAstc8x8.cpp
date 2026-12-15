// ============================================================================
// FEAstc8x8 - ASTC 8x8 块压缩/解压缩(自研实现,不依赖 libktx / astcenc)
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

#include    "FEAstc8x8.h"

#include    <cstring>
#include    <cmath>

namespace   FE
{
    namespace
    {
        // ------------------------------------------------------------------
        // 块尺寸与编码器配置(唯一与块尺寸相关的部分)
        // ------------------------------------------------------------------
        /// 块宽 / 块高(texel)
        constexpr   int     k_blockWidth    =   8;
        constexpr   int     k_blockHeight   =   8;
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
        /// 权重(0..64)量化到 k_weightLevel 的最近索引
        /// </summary>
        /// <param name="v">理想权重 0..64</param>
        /// <returns>量化索引 0..15</returns>
        int     quantizeWeightIndex(int v)
        {
            const   uint8*  tbl =   k_weightUnquant[k_weightLevel];
            const   int     n   =   k_weightCount[k_weightLevel];
            int     best    =   0;
            int     bestErr =   1 << 20;
            for (int i = 0; i < n; ++i)
            {
                int     e   =   int(tbl[i]) - v;
                if (e < 0)  { e = -e; }
                if (e < bestErr)    { bestErr = e; best = i; }
            }
            return  best;
        }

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
        void    texelKernel(int x,int y,int* node,int* kern)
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

        /// <summary>
        /// 网格权重 → 每个 texel 的实际权重(与解码端同一算术:+8 舍入后右移 4)
        /// </summary>
        /// <param name="wVal">网格权重(0..64)</param>
        /// <param name="tw">输出:每个 texel 的权重(0..64)</param>
        void    upsampleWeights(const int* wVal,int* tw)
        {
            for (int y = 0; y < k_blockHeight; ++y)
            {
                for (int x = 0; x < k_blockWidth; ++x)
                {
                    int     node[4];
                    int     kern[4];
                    texelKernel(x, y, node, kern);
                    int     s   =   8;
                    for (int k = 0; k < 4; ++k)
                    {
                        if (kern[k] == 0)   { continue; }
                        s   +=  kern[k] * wVal[node[k]];
                    }
                    tw[y * k_blockWidth + x] =   s >> 4;
                }
            }
        }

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
        void    fitGridWeights(const uint8* rgba,int chans,const double* ep0,const double* ep1,
                               int* wIdx,int* wVal)
        {
            double  ideal[k_texelCount];

            double  d[4];
            double  len2    =   0.0;
            for (int c = 0; c < chans; ++c)
            {
                d[c]    =   ep1[c] - ep0[c];
                len2    +=  d[c] * d[c];
            }

            double  acc[k_gridCount]    =   { 0.0 };
            double  den[k_gridCount]    =   { 0.0 };
            for (int y = 0; y < k_blockHeight; ++y)
            {
                for (int x = 0; x < k_blockWidth; ++x)
                {
                    int     t   =   y * k_blockWidth + x;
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

                    int     node[4];
                    int     kern[4];
                    texelKernel(x, y, node, kern);
                    for (int k = 0; k < 4; ++k)
                    {
                        if (kern[k] == 0)   { continue; }
                        acc[node[k]]    +=  double(kern[k]) * double(tv);
                        den[node[k]]    +=  double(kern[k]);
                    }
                }
            }

            double  grid[k_gridCount];
            for (int i = 0; i < k_gridCount; ++i)
            {
                grid[i] =   (den[i] > 0.0) ? (acc[i] / den[i]) : 0.0;
            }

            /// 雅可比迭代:残差按核分摊,核平方和归一化
            for (int iter = 0; iter < 4; ++iter)
            {
                double  rAcc[k_gridCount]   =   { 0.0 };
                double  rDen[k_gridCount]   =   { 0.0 };
                for (int y = 0; y < k_blockHeight; ++y)
                {
                    for (int x = 0; x < k_blockWidth; ++x)
                    {
                        int     t   =   y * k_blockWidth + x;
                        int     node[4];
                        int     kern[4];
                        texelKernel(x, y, node, kern);

                        double  sum =   8.0;
                        for (int k = 0; k < 4; ++k)
                        {
                            if (kern[k] == 0)   { continue; }
                            sum     +=  double(kern[k]) * grid[node[k]];
                        }
                        double  resid   =   ideal[t] - sum / 16.0;
                        for (int k = 0; k < 4; ++k)
                        {
                            if (kern[k] == 0)   { continue; }
                            double  kw  =   double(kern[k]);
                            rAcc[node[k]]   +=  kw * resid;
                            rDen[node[k]]   +=  kw * kw;
                        }
                    }
                }
                for (int i = 0; i < k_gridCount; ++i)
                {
                    if (rDen[i] > 0.0)  { grid[i] = clampDouble(grid[i] + rAcc[i] / rDen[i], 0.0, 64.0); }
                }
            }

            for (int i = 0; i < k_gridCount; ++i)
            {
                int     v   =   clampInt(int(grid[i] + 0.5), 0, 64);
                wIdx[i] =   quantizeWeightIndex(v);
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
        void    refineEndpoints(const uint8* rgba,int chans,const int* wVal,double* ep0,double* ep1)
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
            double  det =   a * c - b * b;

            for (int ch = 0; ch < chans; ++ch)
            {
                double  d0  =   0.0;
                double  d1  =   0.0;
                for (int t = 0; t < k_texelCount; ++t)
                {
                    double  w   =   double(tw[t]);
                    double  iw  =   64.0 - w;
                    double  v   =   double(rgba[t * 4 + ch]) * 64.0;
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

        /// <summary>
        /// 单块编码(单分区 + 端点优化)
        /// </summary>
        /// <param name="rgba">源块 8x8 RGBA8(256 字节)</param>
        /// <param name="outBlock">目标块(16 字节)</param>
        void    encodeBlockInternal(const uint8* rgba,uint8* outBlock)
        {
            /// 整块同色 → 常色块
            bool    same    =   true;
            for (int i = 1; i < k_texelCount; ++i)
            {
                if (std::memcmp(rgba + size_t(i) * 4, rgba, 4) != 0)    { same = false; break; }
            }
            if (same)   { writeConstantBlock(rgba, outBlock); return; }

            /// alpha 全 255 用 CEM=8(RGB direct + 蓝收缩),否则 CEM=12(RGBA direct)
            bool    alphaOpaque =   true;
            for (int i = 0; i < k_texelCount; ++i)
            {
                if (rgba[size_t(i) * 4 + 3] != 255) { alphaOpaque = false; break; }
            }
            const   int     cem     =   alphaOpaque ? 8 : 12;
            const   int     chans   =   alphaOpaque ? 3 : 4;

            /// 端点初值:块内最远点对(对 16 个 texel 做双重循环,开销可忽略)
            double  ep0[4]  =   { 0, 0, 0, 255 };
            double  ep1[4]  =   { 0, 0, 0, 255 };
            {
                int     bestA   =   0;
                int     bestB   =   1;
                int     bestD   =   -1;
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
                for (int c = 0; c < chans; ++c)
                {
                    ep0[c]  =   double(rgba[size_t(bestA) * 4 + c]);
                    ep1[c]  =   double(rgba[size_t(bestB) * 4 + c]);
                }
                /// CEM 的交换分支会把 RGB 与 alpha 拆散,因此先保证 ep0 的 RGB 和不大于 ep1
                int     sum0    =   int(ep0[0]) + int(ep0[1]) + int(ep0[2]);
                int     sum1    =   int(ep1[0]) + int(ep1[1]) + int(ep1[2]);
                if (sum0 > sum1)
                {
                    for (int c = 0; c < 4; ++c)
                    {
                        double  tv  =   ep0[c];
                        ep0[c]  =   ep1[c];
                        ep1[c]  =   tv;
                    }
                }
            }

            /// 迭代:权重拟合 → 端点最小二乘细化(两轮足够收敛)
            int     wIdx[k_gridCount]   =   { 0 };
            int     wVal[k_gridCount]   =   { 0 };
            for (int iter = 0; iter < 2; ++iter)
            {
                fitGridWeights(rgba, chans, ep0, ep1, wIdx, wVal);
                refineEndpoints(rgba, chans, wVal, ep0, ep1);
            }

            /// 端点量化级别按剩余位预算自动选择(规则与解码端一致)
            const   int     integerCount    =   (cem == 8) ? 6 : 8;
            const   int     colorBits       =   111 - k_weightBits;
            int     epLevel =   4;
            for (int ql = 20; ql >= 4; --ql)
            {
                if (iseBitCount(integerCount, ql) <= colorBits) { epLevel = ql; break; }
            }

            /// 端点量化 + 排序修正(交换后同步把权重取反,保持梯度方向)
            /// 注意:ASTC 的 RGB/RGBA 端点整数流按通道交织(r0,r1,g0,g1,...),
            /// 与 CEM=9/13 的 delta 排列一致,编码时必须按此顺序写入
            uint8   epIdx[8]    =   { 0 };
            int     epVal[8]    =   { 0 };
            {
                const   uint8*          tbl =   k_eqTable[epLevel];
                const   EndpointQuantizer&  qz  =   endpointQuantizer();
                int     quant[8]    =   { 0 };
                for (int c = 0; c < chans; ++c)
                {
                    quant[2 * c + 0]    =   qz.index[epLevel][clampInt(int(ep0[c] + 0.5), 0, 255)];
                    quant[2 * c + 1]    =   qz.index[epLevel][clampInt(int(ep1[c] + 0.5), 0, 255)];
                    epVal[2 * c + 0]    =   int(tbl[quant[2 * c + 0]]);
                    epVal[2 * c + 1]    =   int(tbl[quant[2 * c + 1]]);
                }
                int     sum0    =   epVal[0] + epVal[2] + epVal[4];
                int     sum1    =   epVal[1] + epVal[3] + epVal[5];
                if (sum0 > sum1)
                {
                    /// 解码端的交换分支会把 RGB 与 alpha 拆散,故这里主动交换两个端点
                    for (int c = 0; c < chans; ++c)
                    {
                        int     tv  =   epVal[2 * c + 0];
                        epVal[2 * c + 0]    =   epVal[2 * c + 1];
                        epVal[2 * c + 1]    =   tv;
                        int     tq  =   quant[2 * c + 0];
                        quant[2 * c + 0]    =   quant[2 * c + 1];
                        quant[2 * c + 1]    =   tq;
                    }
                    /// 权重镜像:反向表第 (n-1-i) 项恰为 64 - 第 i 项,故可直接反射索引
                    const   int     n   =   k_weightCount[k_weightLevel];
                    for (int i = 0; i < k_gridCount; ++i)   { wIdx[i] = (n - 1) - wIdx[i]; }
                }
                for (int c = 0; c < integerCount; ++c)  { epIdx[c] = uint8(quant[c]); }
            }

            /// 用最终端点重算一次权重,减少端点量化带来的偏差
            {
                double  q0[4]   =   { 0, 0, 0, 255 };
                double  q1[4]   =   { 0, 0, 0, 255 };
                for (int c = 0; c < chans; ++c)
                {
                    q0[c]   =   double(epVal[2 * c + 0]);
                    q1[c]   =   double(epVal[2 * c + 1]);
                }
                fitGridWeights(rgba, chans, q0, q1, wIdx, wVal);
            }

            /// 组装块:模式/分区数/CEM/端点写在低位,权重从 bit127 反向填充
            /// 做法是先把"低 64bit 头 + 端点"写进 block,再整体按字节位反转取到
            /// bswap,此时 bswap 的 bit0 就对应 block 的 bit127,可直接从 bswap
            /// 的 bit0 起写权重位流,最后再反转回 block(与解码端读法严格互逆)
            uint8   block[16]   =   { 0 };
            writeBits(block, uint32(k_blockMode), 11, 0);
            writeBits(block, 0, 2, 11);                 // 分区数 - 1 = 0
            writeBits(block, uint32(cem), 4, 13);

            uint8   epIse[8];
            for (int c = 0; c < integerCount; ++c)  { epIse[c] = epIdx[c]; }
            encodeIse(epLevel, integerCount, epIse, block, 17);

            uint8   bswap[16];
            for (int i = 0; i < 16; ++i)    { bswap[i] = bitReverse8(block[15 - i]); }

            uint8   wIse[k_gridCount];
            for (int i = 0; i < k_gridCount; ++i)   { wIse[i] = uint8(wIdx[i]); }
            encodeIse(k_weightLevel, k_gridCount, wIse, bswap, 0);

            for (int i = 0; i < 16; ++i)    { block[15 - i] = bitReverse8(bswap[i]); }

            std::memcpy(outBlock, block, 16);
        }
    }

    // ----------------------------------------------------------------------
    // 公共接口
    // ----------------------------------------------------------------------
    bool    FEAstc8x8::isValidFormat(FEFormat fmt)
    {
        return  fmt == FMT_ASTC_8x8_UNORM || fmt == FMT_ASTC_8x8_SRGB;
    }

    uint32  FEAstc8x8::blockByteOf(FEFormat fmt)
    {
        return  isValidFormat(fmt) ? BLOCK_BYTES : 0;
    }

    bool    FEAstc8x8::compressBlock(const uint8* rgba,uint8* outBlock)
    {
        if (rgba == nullptr || outBlock == nullptr) { return  false; }
        encodeBlockInternal(rgba, outBlock);
        return  true;
    }

    bool    FEAstc8x8::compressImage(const uint8* rgba,uint32 width,uint32 height,uint8* outBlocks)
    {
        if (rgba == nullptr || outBlocks == nullptr)    { return  false; }
        if (width == 0 || height == 0)                  { return  false; }

        const   uint32  bw      =   (width  + BLOCK_WIDTH  - 1) / BLOCK_WIDTH;
        const   uint32  bh      =   (height + BLOCK_HEIGHT - 1) / BLOCK_HEIGHT;
        uint8   texels[k_texelCount * 4];

        for (uint32 by = 0; by < bh; ++by)
        {
            for (uint32 bx = 0; bx < bw; ++bx)
            {
                for (int y = 0; y < k_blockHeight; ++y)
                {
                    int     sy  =   int(by * BLOCK_HEIGHT + uint32(y));
                    if (sy >= int(height))  { sy = int(height) - 1; }
                    for (int x = 0; x < k_blockWidth; ++x)
                    {
                        int     sx  =   int(bx * BLOCK_WIDTH + uint32(x));
                        if (sx >= int(width))   { sx = int(width) - 1; }
                        std::memcpy(texels + (y * k_blockWidth + x) * 4,
                                    rgba + (size_t(sy) * width + size_t(sx)) * 4, 4);
                    }
                }
                encodeBlockInternal(texels, outBlocks + (size_t(by) * bw + bx) * BLOCK_BYTES);
            }
        }
        return  true;
    }

    bool    FEAstc8x8::decompressBlock(const uint8* block,uint8* outRGBA)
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

    bool    FEAstc8x8::decompressImage(const uint8* blocks,uint32 width,uint32 height,uint8* outRGBA)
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
}
