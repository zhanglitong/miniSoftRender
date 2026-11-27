#pragma     once


#include    "FEMath.hpp"
#include    <glm/gtc/packing.hpp>

namespace   FE
{
    /// <summary>
    /// 由平移、缩放和旋转四元数构造 4x4 变换矩阵
    /// </summary>
    /// <typeparam name="T">浮点分量类型(float/double)</typeparam>
    /// <param name="position">平移分量</param>
    /// <param name="scale">缩放分量</param>
    /// <param name="orientation">旋转四元数</param>
    /// <returns>组合后的 4x4 变换矩阵</returns>
    template< typename T>
    tmat4<T>    makeTransform(tvec3<T> const & position, tvec3<T> const& scale, const tquat<T>& orientation)
    {
        tmat3<T> rot3   =   glm::mat3_cast(orientation);

        return  tmat4<T>(   scale.x * rot3[0][0], scale.x * rot3[0][1], scale.x * rot3[0][2], 0,
                            scale.y * rot3[1][0], scale.y * rot3[1][1], scale.y * rot3[1][2], 0,
                            scale.z * rot3[2][0], scale.z * rot3[2][1], scale.z * rot3[2][2], 0,
                            position.x, position.y, position.z, 1);
    }

    /// <summary>
    /// 把 4x4 变换矩阵分解为平移、缩放和旋转四元数(缩放可为负,用于镜像)
    /// </summary>
    /// <typeparam name="T">浮点分量类型(float/double)</typeparam>
    /// <param name="mat">待分解的 4x4 变换矩阵(会被归一化修改)</param>
    /// <param name="pos">输出:平移分量</param>
    /// <param name="scale">输出:缩放分量</param>
    /// <param name="quat">输出:旋转四元数</param>
    template<typename T>
    void        decompose(tmat4<T> mat, tvec3<T> &pos, tvec3<T> &scale, tquat<T> &quat)
    {
        T*  pData   =   (T*)&mat;
        pos.x       =   pData[12];
        pos.y       =   pData[13];
        pos.z       =   pData[14];
        //
        T   sx      =   FE::length(tvec3<T>(pData[0], pData[1], pData[2]));
        T   sy      =   FE::length(tvec3<T>(pData[4], pData[5], pData[6]));
        T   sz      =   FE::length(tvec3<T>(pData[8], pData[9], pData[10]));
        if (FE::determinant(mat) < 0)
        {
            sx  =   -sx;
        }
        scale   =   tvec3<T>(sx, sy, sz);
        T   invSX   =   T(1.0f) / sx;
        T   invSY   =   T(1.0f) / sy;
        T   invSZ   =   T(1.0f) / sz;
        pData[0]    *=  invSX;
        pData[1]    *=  invSX;
        pData[2]    *=  invSX;
        pData[4]    *=  invSY;
        pData[5]    *=  invSY;
        pData[6]    *=  invSY;
        pData[8]    *=  invSZ;
        pData[9]    *=  invSZ;
        pData[10]   *=  invSZ;
        T   m11     =   pData[0]; T m12 = pData[4]; T m13 = pData[8];
        T   m21     =   pData[1]; T m22 = pData[5]; T m23 = pData[9];
        T   m31     =   pData[2]; T m32 = pData[6]; T m33 = pData[10];
        T   trace   =   m11 + m22 + m33;
        T   s;
        T   m32_m23   =   m32 - m23;
        T   m13_m31   =   m13 - m31;
        T   m21_m12   =   m21 - m12;
        T   m12_m21   =   m12 + m21;
        T   m13Am31   =   m13 + m31;
        T   m23Am32   =   m23 + m32;
        if (trace > 0)
        {
            s       =   T(0.5f) / sqrt(trace + T(1.0f));
            quat.w  =   T(0.25f) / s;
            quat.x  =   T(m32_m23) * s;
            quat.y  =   T(m13_m31) * s;
            quat.z  =   T(m21_m12) * s;
        }
        else if (m11 > m22 && m11 > m33)
        {
            s       =   T(2.0f) * sqrt(T(1.0f) + m11 - m22 - m33);
            quat.w  =   T(m32_m23) / s;
            quat.x  =   T(0.25f) * s;
            quat.y  =   T(m12_m21) / s;
            quat.z  =   T(m13Am31) / s;
        }
        else if (m22 > m33)
        {
            s       =   T(2.0f) * sqrt(T(1.0f) + m22 - m11 - m33);
            quat.w  =   T(m13_m31) / s;
            quat.x  =   T(m12_m21) / s;
            quat.y  =   T(0.25f) * s;
            quat.z  =   T(m23Am32) / s;
        }
        else
        {
            s       =   T(2.0f) * (T)sqrt(T(1.0f) + m33 - m11 - m22);
            quat.w  =   T(m21_m12) / s;
            quat.x  =   T(m13Am31) / s;
            quat.y  =   T(m23Am32) / s;
            quat.z  =   T(0.25f) * s;
        }
    }

    /// <summary>
    /// 向上对齐，例如 alignUp(3,4),返回 4;
    /// </summary>
    /// <typeparam name="T">整数类型</typeparam>
    /// <param name="n">待对齐的数值</param>
    /// <param name="alignment">对齐值4,8,16,32...(须为 2 的幂)</param>
    /// <returns>不小于 n 且为 alignment 整数倍的最小值</returns>
    template<typename T>
    constexpr   T   alignUp(T n, T alignment)
    {
        return (n + alignment - 1) & ~(alignment - 1);
    }

    /// <summary>
    /// 把 float4 的 x/y/z/w 量化为 8 位无符号定点并打包成一个 32 位整数(UNORM4x8)
    /// </summary>
    /// <param name="v">待打包的浮点向量(各分量期望在 [0,1])</param>
    /// <returns>打包后的 32 位整数</returns>
    inline  uint    packUnorm4x8(const float4& v)
    {
        return  glm::packUnorm4x8(v);
    }
    /// <summary>
    /// 把 float4 的 x/y/z/w 量化为 8 位有符号定点并打包成一个 32 位整数(SNORM4x8)
    /// </summary>
    /// <param name="v">待打包的浮点向量(各分量期望在 [-1,1])</param>
    /// <returns>打包后的 32 位整数</returns>
    inline  uint    packSnorm4x8(const float4& v)
    {
        return  glm::packSnorm4x8(v);
    }

    /// <summary>
    /// 把 float2 的 x/y 量化为 16 位无符号定点并打包成一个 32 位整数(UNORM2x16)
    /// </summary>
    /// <param name="v">待打包的浮点向量(各分量期望在 [0,1])</param>
    /// <returns>打包后的 32 位整数</returns>
    inline  uint    packUnorm2x16(const float2& v)
    {
        return  glm::packUnorm2x16(v);
    }
    /// <summary>
    /// 把 float2 的 x/y 量化为 16 位有符号定点并打包成一个 32 位整数(SNORM2x16)
    /// </summary>
    /// <param name="v">待打包的浮点向量(各分量期望在 [-1,1])</param>
    /// <returns>打包后的 32 位整数</returns>
    inline  uint    packSnorm2x16(const float2& v)
    {
        return  glm::packSnorm2x16(v);
    }

    /// <summary>
    /// packed A2B10G10R10:x/y/z → 10bit,w → 2bit(布局 R=bit0-9,G=bit10-19,B=bit20-29,A=bit30-31)
    /// </summary>
    inline  uint    packUnorm3x10_1x2(const float4& v)
    {
        return  glm::packUnorm3x10_1x2(v);
    }
    /// <summary>
    /// packed A2B10G10R10:有符号定点版本,x/y/z 为 10bit,w 为 2bit
    /// </summary>
    /// <param name="v">待打包的浮点向量(分量期望在 [-1,1])</param>
    /// <returns>打包后的 32 位整数</returns>
    inline  uint    packSnorm3x10_1x2(const float4& v)
    {
        return  glm::packSnorm3x10_1x2(v);
    }
    /// <summary>
    /// packed A2B10G10R10:无符号整数版本,x/y/z 为 10bit,w 为 2bit
    /// </summary>
    /// <param name="v">待打包的无符号整数向量</param>
    /// <returns>打包后的 32 位整数</returns>
    inline  uint    packU3x10_1x2(const glm::uvec4& v)
    {
        return  glm::packU3x10_1x2(v);
    }
    /// <summary>
    /// packed A2B10G10R10:有符号整数版本,x/y/z 为 10bit,w 为 2bit
    /// </summary>
    /// <param name="v">待打包的有符号整数向量</param>
    /// <returns>打包后的 32 位整数</returns>
    inline  uint    packI3x10_1x2(const glm::ivec4& v)
    {
        return  glm::packI3x10_1x2(v);
    }

    /// <summary>
    /// 把 UNORM4x8 打包值解包为 float4
    /// </summary>
    /// <param name="value">32 位打包值</param>
    /// <returns>解出的浮点向量</returns>
    inline  float4    unpackUnorm4x8(uint value)
    {
        return  glm::unpackUnorm4x8(value);
    }
    /// <summary>
    /// 把 SNORM4x8 打包值解包为 float4
    /// </summary>
    /// <param name="value">32 位打包值</param>
    /// <returns>解出的浮点向量</returns>
    inline  float4    unpackSnorm4x8(uint value)
    {
        return  glm::unpackSnorm4x8(value);
    }
    /// <summary>
    /// 把 UNORM2x16 打包值解包为 float2
    /// </summary>
    /// <param name="value">32 位打包值</param>
    /// <returns>解出的浮点向量</returns>
    inline  float2    unpackUnorm2x16(uint value)
    {
        return  glm::unpackUnorm2x16(value);
    }
    /// <summary>
    /// 把 SNORM2x16 打包值解包为 float2
    /// </summary>
    /// <param name="value">32 位打包值</param>
    /// <returns>解出的浮点向量</returns>
    inline  float2    unpackSnorm2x16(uint value)
    {
        return  glm::unpackSnorm2x16(value);
    }

}

