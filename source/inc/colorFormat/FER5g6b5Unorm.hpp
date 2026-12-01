#pragma     once

#include    <cstddef>
#include    <cstdint>
#include    <cmath>

namespace   FE
{
    /// <summary>
    /// R5G6B5 打包的 16 位 UNORM 颜色(无 Alpha, 等价 Alpha=1):
    /// bit 0-4 蓝, bit 5-10 绿, bit 11-15 红;
    /// 5 位通道按 v/31、6 位通道按 v/63 归一化为 [0,1]
    /// </summary>
    struct   FER5g6b5Unorm
    {
    public:
        /// <summary>
        /// 由 8 位通道分量构造, 直接写入位域, 超出位宽的高位被截断
        /// </summary>
        /// <param name="r">红色分量(取低 5 位)</param>
        /// <param name="g">绿色分量(取低 6 位)</param>
        /// <param name="b">蓝色分量(取低 5 位)</param>
        FER5g6b5Unorm(uint8_t r,uint8_t g,uint8_t b)
        {
            _r  =   r;
            _g  =   g;
            _b  =   b;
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
        /// <param name="g">绿色 0~63, 超出位宽的高位被截断</param>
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
        /// <returns>绿色 0~63</returns>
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
    protected:
        union
        {
            /// <summary>
            /// 16 位打包原始值, 与位域共享存储
            /// </summary>
            uint16_t    _value;
            struct
            {
                /// <summary>
                /// 蓝色通道(5 bit, bit 0-4), 原始值 0~31 按 /31 归一化
                /// </summary>
                uint16_t    _b:5;
                /// <summary>
                /// 绿色通道(6 bit, bit 5-10), 原始值 0~63 按 /63 归一化
                /// </summary>
                uint16_t    _g:6;
                /// <summary>
                /// 红色通道(5 bit, bit 11-15), 原始值 0~31 按 /31 归一化
                /// </summary>
                uint16_t    _r:5;
            };
        };
    };

}
