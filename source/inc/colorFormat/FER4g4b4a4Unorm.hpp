#pragma     once

#include    <cstddef>
#include    <cstdint>
#include    <cmath>

namespace   FE
{
    /// <summary>
    /// R4G4B4A4 打包的 16 位 UNORM 颜色:
    /// bit 0-3 Alpha, bit 4-7 蓝, bit 8-11 绿, bit 12-15 红;
    /// 各 4 位通道原始值 0~15 按 v/15 归一化为 [0,1]
    /// </summary>
    struct   FER4g4b4a4Unorm
    {
    public:
        /// <summary>
        /// 由 8 位通道分量构造, 直接写入位域, 超出位宽的高位被截断
        /// </summary>
        /// <param name="r">红色分量(取低 4 位)</param>
        /// <param name="g">绿色分量(取低 4 位)</param>
        /// <param name="b">蓝色分量(取低 4 位)</param>
        /// <param name="a">Alpha 分量(取低 4 位)</param>
        FER4g4b4a4Unorm(uint8_t r,uint8_t g,uint8_t b,uint8_t a)
        {
            _r  =   r;
            _g  =   g;
            _b  =   b;
            _a  =   a;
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
        /// <param name="r">红色 0~15, 超出位宽的高位被截断</param>
        /// <returns>this, 支持链式调用</returns>
        auto&       setRed(uint8_t r)
        {
            _r  =   r;
            return  *this;
        }
        /// <summary>
        /// 设置绿色通道原始值
        /// </summary>
        /// <param name="g">绿色 0~15, 超出位宽的高位被截断</param>
        /// <returns>this, 支持链式调用</returns>
        auto&       setGreen(uint8_t g)
        {
            _g  =   g;
            return  *this;
        }
        /// <summary>
        /// 设置蓝色通道原始值
        /// </summary>
        /// <param name="b">蓝色 0~15, 超出位宽的高位被截断</param>
        /// <returns>this, 支持链式调用</returns>
        auto&       setBlue(uint8_t b)
        {
            _b  =   b;
            return  *this;
        }
        /// <summary>
        /// 设置 Alpha 通道原始值
        /// </summary>
        /// <param name="a">Alpha 0~15, 超出位宽的高位被截断</param>
        /// <returns>this, 支持链式调用</returns>
        auto&       setAlpha(uint8_t a)
        {
            _a  =   a;
            return  *this;
        }
        /// <summary>
        /// 获取红色通道原始值
        /// </summary>
        /// <returns>红色 0~15</returns>
        uint8_t     red() const
        {
            return  (uint8_t)_r;
        }
        /// <summary>
        /// 获取绿色通道原始值
        /// </summary>
        /// <returns>绿色 0~15</returns>
        uint8_t     green() const
        {
            return  (uint8_t)_g;
        }
        /// <summary>
        /// 获取蓝色通道原始值
        /// </summary>
        /// <returns>蓝色 0~15</returns>
        uint8_t     blue() const
        {
            return  (uint8_t)_b;
        }
        /// <summary>
        /// 获取 Alpha 通道原始值
        /// </summary>
        /// <returns>Alpha 0~15</returns>
        uint8_t     alpha() const
        {
            return  (uint8_t)_a;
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
                /// Alpha 通道(4 bit, bit 0-3), 原始值 0~15 按 /15 归一化
                /// </summary>
                uint16_t _a : 4;
                /// <summary>
                /// 蓝色通道(4 bit, bit 4-7), 原始值 0~15 按 /15 归一化
                /// </summary>
                uint16_t _b : 4;
                /// <summary>
                /// 绿色通道(4 bit, bit 8-11), 原始值 0~15 按 /15 归一化
                /// </summary>
                uint16_t _g : 4;
                /// <summary>
                /// 红色通道(4 bit, bit 12-15), 原始值 0~15 按 /15 归一化
                /// </summary>
                uint16_t _r : 4;
            };
        };
    };

}
