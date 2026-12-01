#pragma     once

#include    <cstddef>
#include    <cstdint>
#include    <cmath>

namespace   FE
{
    /// <summary>
    /// R9G9B9A5 打包的 32 位 UNORM 颜色:
    /// bit 0-4 Alpha, bit 5-13 蓝, bit 14-22 绿, bit 23-31 红;
    /// 9 位通道原始值 0~511 按 v/511 归一化, 5 位 Alpha 按 v/31 归一化
    /// </summary>
    struct  FER9g9b9a5Unorm
    {
        union
        {
            struct
            {
                /// <summary>
                /// Alpha 通道(5 bit, bit 0-4), 原始值 0~31 按 /31 归一化
                /// </summary>
                uint32_t    _a : 5;
                /// <summary>
                /// 蓝色通道(9 bit, bit 5-13), 原始值 0~511 按 /511 归一化
                /// </summary>
                uint32_t    _b : 9;
                /// <summary>
                /// 绿色通道(9 bit, bit 14-22), 原始值 0~511 按 /511 归一化
                /// </summary>
                uint32_t    _g : 9;
                /// <summary>
                /// 红色通道(9 bit, bit 23-31), 原始值 0~511 按 /511 归一化
                /// </summary>
                uint32_t    _r : 9;
            } ;
            /// <summary>
            /// 与位域共享存储的 32 位打包原始值
            /// </summary>
            uint32_t        _value;
        };


        /// <summary>
        /// 由 32 位打包原始值构造
        /// </summary>
        /// <param name="value">32 位打包值, 按 R9G9B9A5 位布局解释</param>
        FER9g9b9a5Unorm(uint32_t value = 0)
        {
            _value = value;

        }
        /// <summary>
        /// 由整数通道分量构造, 直接写入位域, 超出位宽的高位被截断
        /// </summary>
        /// <param name="x">红色 0~511</param>
        /// <param name="y">绿色 0~511</param>
        /// <param name="z">蓝色 0~511</param>
        /// <param name="w">Alpha 0~31</param>
        explicit FER9g9b9a5Unorm(uint32_t x,uint32_t y,uint32_t z,uint32_t w)
        {
            _r   =   x;
            _g   =   y;
            _b   =   z;
            _a   =   w;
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
