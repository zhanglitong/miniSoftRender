#pragma     once

#include    <cstddef>
#include    <cstdint>
#include    <cmath>

namespace   FE
{
    /// <summary>
    /// A2R10G10B10 打包的 32 位 UNORM 颜色:
    /// bit 0-9 蓝, bit 10-19 绿, bit 20-29 红, bit 30-31 为 2 位 Alpha;
    /// 各 10 位通道为无符号原始值 0~1023, 按 v/1023 归一化为 [0,1]
    /// </summary>
    struct  FEA2r10g10b10Unorm
    {
        union
        {
            struct
            {
                /// <summary>
                /// 蓝色通道(10 bit, bit 0-9), UNORM 无符号, 原始值 0~1023 按 /1023 归一化
                /// </summary>
                uint32_t _b : 10;
                /// <summary>
                /// 绿色通道(10 bit, bit 10-19), UNORM 无符号, 原始值 0~1023 按 /1023 归一化
                /// </summary>
                uint32_t _g : 10;
                /// <summary>
                /// 红色通道(10 bit, bit 20-29), UNORM 无符号, 原始值 0~1023 按 /1023 归一化
                /// </summary>
                uint32_t _r : 10;
                /// <summary>
                /// Alpha 通道(2 bit, bit 30-31), 无符号原始值 0~3
                /// </summary>
                uint32_t _a : 2;
            };
            /// <summary>
            /// 与位域共享存储的 32 位打包原始值
            /// </summary>
            uint32_t _value;
        };

        /// <summary>
        /// 由 32 位打包原始值构造
        /// </summary>
        /// <param name="value">32 位打包值, 按 A2R10G10B10 位布局解释</param>
        FEA2r10g10b10Unorm(int32_t value = 0)
        {
            _value  =   value;
        }
        /// <summary>
        /// 由归一化浮点构造: r/g/b 域 [0,1] 线性映射到 [0,1023], 不做过界钳制与四舍五入
        /// </summary>
        /// <param name="x">红色 0~+1</param>
        /// <param name="y">绿色 0~+1</param>
        /// <param name="z">蓝色 0~+1</param>
        /// <param name="w">Alpha 0~3, 默认 0</param>
        explicit FEA2r10g10b10Unorm(float x,float y,float z,float w = 0)
        {
            _r   =   uint32_t(x * 1023.0f);
            _g   =   uint32_t(y * 1023.0f);
            _b   =   uint32_t(z * 1023.0f);
            _a   =   uint32_t(w);
        }
        /// <summary>
        /// 隐式转换为 32 位打包原始值
        /// </summary>
        /// <returns>按位布局打包后的 32 位值</returns>
        operator    uint32_t() const
        {
            return  _value;
        }
        /// <summary>
        /// 隐式转换为打包原始值的可写引用
        /// </summary>
        /// <returns>打包值的引用, 可直接赋值修改</returns>
        operator    uint32_t&()
        {
            return  _value;
        }
    };

}
