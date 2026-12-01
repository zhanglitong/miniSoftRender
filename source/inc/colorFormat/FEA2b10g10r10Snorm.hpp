#pragma     once

#include    <algorithm>
#include    <cstddef>
#include    <cstdint>
#include    <cmath>

namespace   FE
{

    /// <summary>
    /// A2B10G10R10 打包的 32 位 SNORM 颜色:
    /// bit 0-9 红, bit 10-19 绿, bit 20-29 蓝, bit 30-31 为 2 位 Alpha;
    /// 各 10 位通道为有符号原始值 -512~511, 按 v/511 归一化为 [-1,1]
    /// </summary>
    struct  FEA2b10g10r10Snorm
    {
        union
        {
            struct
            {
                /// <summary>
                /// 红色通道(10 bit, bit 0-9), SNORM 有符号, 原始值 -512~511 按 /511 归一化
                /// </summary>
                int32_t _r : 10;
                /// <summary>
                /// 绿色通道(10 bit, bit 10-19), SNORM 有符号, 原始值 -512~511 按 /511 归一化
                /// </summary>
                int32_t _g : 10;
                /// <summary>
                /// 蓝色通道(10 bit, bit 20-29), SNORM 有符号, 原始值 -512~511 按 /511 归一化
                /// </summary>
                int32_t _b : 10;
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
        /// <param name="value">32 位打包值, 按 A2B10G10R10 位布局解释</param>
        FEA2b10g10r10Snorm(int32_t value = 0)
        {
            _value  = value;
        }
        /// <summary>
        /// 由归一化浮点构造: r/g/b 域 [-1,1] 线性映射到 [-511,511], 与 red()*oneOver511F 解码互逆
        /// </summary>
        /// <param name="x">-1~+1</param>
        /// <param name="y">-1~+1</param>
        /// <param name="z">-1~+1</param>
        /// <param name="w">-2 ~ 1</param>
        explicit FEA2b10g10r10Snorm(float x,float y,float z,float w)
        {
            _r   =   int(std::lround((std::min)((std::max)(x,-1.0f),1.0f) * 511.0f));
            _g   =   int(std::lround((std::min)((std::max)(y,-1.0f),1.0f) * 511.0f));
            _b   =   int(std::lround((std::min)((std::max)(z,-1.0f),1.0f) * 511.0f));
            _a   =   int(std::lround((std::min)((std::max)(w,-2.0f),1.0f)));
        }
        /// <summary>
        /// 由有符号整数分量构造, 直接写入位域, 超出位宽的高位被截断
        /// </summary>
        /// <param name="r">-512~511</param>
        /// <param name="g">-512~511</param>
        /// <param name="b">-512~511</param>
        /// <param name="a">0,1,2,3</param>
        explicit FEA2b10g10r10Snorm(int r,int g,int b,int a)
        {
            _r   =   r;
            _g   =   g;
            _b   =   b;
            _a   =   a;
        }
        /// <summary>
        /// 获取红色通道有符号原始值
        /// </summary>
        /// <returns>红色 -512~511</returns>
        int     red()   const   {   return  _r; }
        /// <summary>
        /// 获取绿色通道有符号原始值
        /// </summary>
        /// <returns>绿色 -512~511</returns>
        int     green() const   {   return  _g; }
        /// <summary>
        /// 获取蓝色通道有符号原始值
        /// </summary>
        /// <returns>蓝色 -512~511</returns>
        int     blue()  const   {   return  _b; }
        /// <summary>
        /// 获取 Alpha 通道有符号原始值
        /// </summary>
        /// <returns>Alpha -2~1</returns>
        int     alpha() const   {   return  _a; }

        /// <summary>
        /// 隐式转换为 32 位打包原始值
        /// </summary>
        /// <returns>按位布局打包后的 32 位值</returns>
        operator    int32_t() const
        {
            return  _value;
        }
    };

}
