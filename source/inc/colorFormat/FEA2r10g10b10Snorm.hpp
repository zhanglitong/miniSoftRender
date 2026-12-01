#pragma     once

#include    <cstddef>
#include    <cstdint>
#include    <cmath>

namespace   FE
{
    /// <summary>
    /// A2R10G10B10 打包的 32 位 SNORM 颜色:
    /// bit 0-9 蓝, bit 10-19 绿, bit 20-29 红, bit 30-31 为 2 位 Alpha;
    /// 各 10 位通道为有符号原始值 -511~511, 按 v/511 归一化为 [-1,1]
    /// </summary>
    struct  FEA2r10g10b10Snorm
    {
        union
        {
            struct
            {
                /// <summary>
                /// 蓝色通道(10 bit, bit 0-9), SNORM 有符号, 原始值 -511~511 按 /511 归一化
                /// </summary>
                int32_t _b : 10;
                /// <summary>
                /// 绿色通道(10 bit, bit 10-19), SNORM 有符号, 原始值 -511~511 按 /511 归一化
                /// </summary>
                int32_t _g : 10;
                /// <summary>
                /// 红色通道(10 bit, bit 20-29), SNORM 有符号, 原始值 -511~511 按 /511 归一化
                /// </summary>
                int32_t _r : 10;
                /// <summary>
                /// Alpha 通道(2 bit, bit 30-31), 有符号原始值 -2~1
                /// </summary>
                int32_t _a : 2;
            };
            /// <summary>
            /// 与位域共享存储的 32 位打包原始值
            /// </summary>
            int32_t _value;
        };

        /// <summary>
        /// 由 32 位打包原始值构造
        /// </summary>
        /// <param name="value">32 位打包值, 按 A2R10G10B10 位布局解释</param>
        FEA2r10g10b10Snorm(int32_t value = 0)
        {
            _value  =   value;
        }
        /// <summary>
        /// 由归一化浮点构造: r/g/b 域 [-1,1] 线性映射到 [-511,511], 不做过界钳制与四舍五入
        /// </summary>
        /// <param name="x">红色 -1~+1</param>
        /// <param name="y">绿色 -1~+1</param>
        /// <param name="z">蓝色 -1~+1</param>
        /// <param name="w">Alpha -2~1, 默认 0</param>
        explicit FEA2r10g10b10Snorm(float x,float y,float z,float w = 0)
        {
            _r   =   int(x * 511.0f);
            _g   =   int(y * 511.0f);
            _b   =   int(z * 511.0f);
            _a   =   int(w);
        }
        /// <summary>
        /// 隐式转换为 32 位打包原始值
        /// </summary>
        /// <returns>按位布局打包后的 32 位值</returns>
        operator    int32_t() const
        {
            return  _value;
        }
        /// <summary>
        /// 隐式转换为打包原始值的可写引用
        /// </summary>
        /// <returns>打包值的引用, 可直接赋值修改</returns>
        operator    int32_t&()
        {
            return  _value;
        }
    };

}
