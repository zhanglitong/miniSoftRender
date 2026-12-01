#pragma     once

#include    <cstddef>
#include    <cstdint>
#include    <cmath>

namespace   FE
{
    /// <summary>
    /// R4G4 打包的 8 位 UNORM 双通道颜色(仅红绿, 无蓝与 Alpha):
    /// bit 0-3 红, bit 4-7 绿;
    /// 各 4 位通道原始值 0~15 按 v/15 归一化为 [0,1]
    /// </summary>
    struct   FER4g4Unorm
    {
    public:
        /// <summary>
        /// 由 8 位通道分量构造, 直接写入位域, 超出位宽的高位被截断
        /// </summary>
        /// <param name="r">红色分量(取低 4 位)</param>
        /// <param name="g">绿色分量(取低 4 位)</param>
        FER4g4Unorm(uint8_t r,uint8_t g)
        {
            _r  =   r;
            _g  =   g;
        }
        /// <summary>
        /// 隐式转换为 8 位打包原始值
        /// </summary>
        /// <returns>按位布局打包后的 8 位值</returns>
        operator    uint8_t() const
        {
            return  _value;
        }
        /// <summary>
        /// 隐式转换为打包原始值的可写引用
        /// </summary>
        /// <returns>打包值的引用, 可直接赋值修改</returns>
        operator    uint8_t&()
        {
            return  _value;
        }
        /// <summary>
        /// 设置红色通道原始值
        /// </summary>
        /// <param name="r">红色 0~15, 超出位宽的高位被截断</param>
        /// <returns>this, 支持链式调用</returns>
        auto&       setR(uint8_t r)
        {
            _r  =   r;
            return  *this;
        }
        /// <summary>
        /// 设置绿色通道原始值
        /// </summary>
        /// <param name="g">绿色 0~15, 超出位宽的高位被截断</param>
        /// <returns>this, 支持链式调用</returns>
        auto&       setG(uint8_t g)
        {
            _g  =   g;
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
    protected:
        union
        {
            /// <summary>
            /// 8 位打包原始值, 与位域共享存储
            /// </summary>
            uint8_t    _value;
            struct
            {
                /// <summary>
                /// 红色通道(4 bit, bit 0-3), 原始值 0~15 按 /15 归一化
                /// </summary>
                uint8_t _r : 4;
                /// <summary>
                /// 绿色通道(4 bit, bit 4-7), 原始值 0~15 按 /15 归一化
                /// </summary>
                uint8_t _g : 4;
            };
        };
    };

}
