#pragma     once

#include    <cstddef>
#include    <cstdint>
#include    <cmath>

namespace   FE
{

    /// <summary>
    /// A2B10G10R10 打包的 32 位 UNORM 颜色:
    /// bit 0-9 红, bit 10-19 绿, bit 20-29 蓝, bit 30-31 为 2 位 Alpha;
    /// 各 10 位通道为无符号原始值 0~1023, 按 v/1023 归一化为 [0,1]
    /// </summary>
    struct  FEA2b10g10r10Unorm
    {
        union
        {
            struct
            {
                /// <summary>
                /// 红色通道(10 bit, bit 0-9), UNORM 无符号, 原始值 0~1023 按 /1023 归一化
                /// </summary>
                uint32_t _r : 10;
                /// <summary>
                /// 绿色通道(10 bit, bit 10-19), UNORM 无符号, 原始值 0~1023 按 /1023 归一化
                /// </summary>
                uint32_t _g : 10;
                /// <summary>
                /// 蓝色通道(10 bit, bit 20-29), UNORM 无符号, 原始值 0~1023 按 /1023 归一化
                /// </summary>
                uint32_t _b : 10;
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
        /// <param name="value">32 位打包值, 按 A2B10G10R10 位布局解释</param>
        FEA2b10g10r10Unorm(uint32_t value = 0)
        {
            _value  = value;
        }
        /// <summary>
        /// 由归一化浮点构造: r/g/b 域 [0,1] 线性映射到 [0,1023], 不做四舍五入与过界钳制
        /// </summary>
        /// <param name="x">0~+1</param>
        /// <param name="y">0~+1</param>
        /// <param name="z">0~+1</param>
        /// <param name="w">0~3</param>
        explicit FEA2b10g10r10Unorm(float x,float y,float z,float w)
        {
            _r   =   uint32_t(x * 1023.0f);
            _g   =   uint32_t(y * 1023.0f);
            _b   =   uint32_t(z * 1023.0f);
            _a   =   uint32_t(w);
        }

        /// <summary>
        /// 由无符号整数分量构造, 直接写入位域, 超出位宽的高位被截断
        /// </summary>
        /// <param name="r">0~1023</param>
        /// <param name="g">0~1023</param>
        /// <param name="b">0~1023</param>
        /// <param name="a">0,1,2,3</param>
        explicit FEA2b10g10r10Unorm(uint32_t r,uint32_t g,uint32_t b,uint32_t a)
        {
            _r   =   r;
            _g   =   g;
            _b   =   b;
            _a   =   a;
        }
        /// <summary>
        /// 获取红色通道无符号原始值
        /// </summary>
        /// <returns>红色 0~1023</returns>
        uint32_t    red()   const   {   return  _r; }
        /// <summary>
        /// 获取绿色通道无符号原始值
        /// </summary>
        /// <returns>绿色 0~1023</returns>
        uint32_t    green() const   {   return  _g; }
        /// <summary>
        /// 获取蓝色通道无符号原始值
        /// </summary>
        /// <returns>蓝色 0~1023</returns>
        uint32_t    blue()  const   {   return  _b; }
        /// <summary>
        /// 获取 Alpha 通道无符号原始值
        /// </summary>
        /// <returns>Alpha 0~3</returns>
        uint32_t    alpha() const   {   return  _a; }
        /// <summary>
        /// 隐式转换为 32 位打包原始值
        /// </summary>
        /// <returns>按位布局打包后的 32 位值</returns>
        operator    uint32_t() const
        {
            return  _value;
        }
    };

}
