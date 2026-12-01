#pragma     once

#include    <cstddef>
#include    <cstdint>
#include    <cmath>

namespace   FE
{
    /// <summary>
    /// B5G5R5A1 打包的 16 位 UNORM 颜色:
    /// bit 0 为 1 位 Alpha, bit 1-5 蓝, bit 6-10 绿, bit 11-15 红;
    /// 各 5 位通道原始值 0~31 按 v/31 归一化为 [0,1]
    /// </summary>
    struct  FEB5g5r5a1Unorm
    {
        union
        {
            struct
            {
                /// <summary>
                /// Alpha 通道(1 bit, bit 0), 0 全透明 / 1 不透明
                /// </summary>
                uint16_t    _a : 1;
                /// <summary>
                /// 红色通道(5 bit, bit 1-5), 原始值 0~31 按 /31 归一化
                /// </summary>
                uint16_t    _r : 5;
                /// <summary>
                /// 绿色通道(5 bit, bit 6-10), 原始值 0~31 按 /31 归一化
                /// </summary>
                uint16_t    _g : 5;
                /// <summary>
                /// 蓝色通道(5 bit, bit 11-15), 原始值 0~31 按 /31 归一化
                /// </summary>
                uint16_t    _b : 5;
            };
            /// <summary>
            /// 与位域共享存储的 16 位打包原始值
            /// </summary>
            uint16_t        _value;
        };

        /// <summary>
        /// 由 16 位打包原始值构造
        /// </summary>
        /// <param name="value">16 位打包值, 按 B5G5R5A1 位布局解释</param>
        FEB5g5r5a1Unorm(uint16_t value = 0)
        {
            _value  =   value;

        }
        /// <summary>
        /// 由 8 位通道分量构造, 直接写入位域, 超出位宽的高位被截断
        /// </summary>
        /// <param name="r">红色分量(取低 5 位)</param>
        /// <param name="g">绿色分量(取低 5 位)</param>
        /// <param name="b">蓝色分量(取低 5 位)</param>
        /// <param name="a">Alpha 分量(取低 1 位)</param>
        explicit FEB5g5r5a1Unorm(uint8_t r,uint8_t g,uint8_t b,uint8_t a)
        {
            _r  =   r;
            _g  =   g;
            _b  =   b;
            _a  =   a;
        }
        /// <summary>
        /// 设置红色通道原始值
        /// </summary>
        /// <param name="r">红色 0~31, 超出位宽的高位被截断</param>
        /// <returns>this, 支持链式调用</returns>
        auto&       setRed(uint8_t r)
        {
            _r  =   r;
            return  *this;
        }
        /// <summary>
        /// 设置绿色通道原始值
        /// </summary>
        /// <param name="g">绿色 0~31, 超出位宽的高位被截断</param>
        /// <returns>this, 支持链式调用</returns>
        auto&       setGreen(uint8_t g)
        {
            _g  =   g;
            return  *this;
        }
        /// <summary>
        /// 设置蓝色通道原始值
        /// </summary>
        /// <param name="b">蓝色 0~31, 超出位宽的高位被截断</param>
        /// <returns>this, 支持链式调用</returns>
        auto&       setBlue(uint8_t b)
        {
            _b  =   b;
            return  *this;
        }
        /// <summary>
        /// 设置 Alpha 通道原始值
        /// </summary>
        /// <param name="a">Alpha 0 或 1, 取最低位</param>
        /// <returns>this, 支持链式调用</returns>
        auto&       setAlpha(uint8_t a)
        {
            _a  =   a;
            return  *this;
        }
        /// <summary>
        /// 获取红色通道原始值
        /// </summary>
        /// <returns>红色 0~31</returns>
        uint8_t     red() const
        {
            return  (uint8_t)_r;
        }
        /// <summary>
        /// 获取绿色通道原始值
        /// </summary>
        /// <returns>绿色 0~31</returns>
        uint8_t     green() const
        {
            return  (uint8_t)_g;
        }
        /// <summary>
        /// 获取蓝色通道原始值
        /// </summary>
        /// <returns>蓝色 0~31</returns>
        uint8_t     blue() const
        {
            return  (uint8_t)_b;
        }
        /// <summary>
        /// 获取 Alpha 通道原始值
        /// </summary>
        /// <returns>Alpha 0 或 1</returns>
        uint8_t     alpha() const
        {
            return  (uint8_t)_a;
        }
        /// <summary>
        /// 隐式转换为 16 位打包原始值
        /// </summary>
        /// <returns>按位布局打包后的 16 位值</returns>
        operator    uint16_t() const
        {
            return  _value;
        }
        /// <summary>
        /// 隐式转换为打包原始值的可写引用
        /// </summary>
        /// <returns>打包值的引用, 可直接赋值修改</returns>
        operator    uint16_t&()
        {
            return  _value;
        }

    };

}
