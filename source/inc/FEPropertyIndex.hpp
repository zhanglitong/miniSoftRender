#pragma     once

#include    "FEDefine.h"
#include    "FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// 节点属性索引:标识可被动画 track 驱动的属性类别,数值仅作枚举标识
    /// </summary>
    enum    PropertyIndex
    {
        /// <summary>
        /// 位置属性,数据类型是real(double)
        /// </summary>
        PROP_TRANSFORM_X,
        /// <summary>
        /// 位置 Y 分量,数据类型是 real
        /// </summary>
        PROP_TRANSFORM_Y,
        /// <summary>
        /// 位置 Z 分量,数据类型是 real
        /// </summary>
        PROP_TRANSFORM_Z,
        /// <summary>
        /// 位置 XYZ 整体,数据类型是 real3
        /// </summary>
        PROP_TRANSFORM_XYZ,
        /// <summary>
        /// 缩放属性,数据类型是float
        /// </summary>
        PROP_SCALE_X,
        /// <summary>
        /// 缩放 Y 分量,数据类型是 float
        /// </summary>
        PROP_SCALE_Y,
        /// <summary>
        /// 缩放 Z 分量,数据类型是 float
        /// </summary>
        PROP_SCALE_Z,
        /// <summary>
        /// 缩放 XYZ 整体,数据类型是 float3
        /// </summary>
        PROP_SCALE_XYZ,
        /// <summary>
        /// 欧拉角属性,数据类型是float, 单位角度
        /// </summary>
        PROP_ROTATE_X,
        /// <summary>
        /// 欧拉角 Y 分量,单位角度
        /// </summary>
        PROP_ROTATE_Y,
        /// <summary>
        /// 欧拉角 Z 分量,单位角度
        /// </summary>
        PROP_ROTATE_Z,
        /// <summary>
        /// 欧拉角 XYZ 整体,单位角度
        /// </summary>
        PROP_ROTATE_XYZ,
        /// <summary>
        /// 旋转属性,数据类型是 quatf
        /// </summary>
        PROP_QUAT,
        /// <summary>
        /// 颜色属性,数据类型是 float3
        /// </summary>
        PROP_COLOR_RGB,
        /// <summary>
        /// 透明属性,数据类型是 float
        /// </summary>
        PROP_COLOR_ALPHA,
        /// <summary>
        /// 可见性属性,数据类型是 uint8
        /// </summary>
        PROP_VISIBLE,
        /// <summary>
        /// 材质环境光属性,float3
        /// </summary>
        PROP_MAT_DIFFUSE,
        /// <summary>
        /// global xyz
        /// </summary>
        PROP_G_TRANSFORM_XYZ,
        /// <summary>
        /// 旋转轴心(父空间),数据类型是 real3;
        /// 回放时据采样旋转重建位置,使节点绕该轴心走圆弧而不是按位置键插值走弦线
        /// </summary>
        PROP_ROTATION_CENTER,
    };

    /// <summary>
    /// 节点属性 bit 标志:每个 bit 表示需要创建对应的属性 track,可按位 OR 组合
    /// </summary>
    enum    NodeProperyBit
    {
        /// <summary>
        /// 有该标记则创建 PROP_TRANSFORM_X 属性track
        /// </summary>
        NP_TRANSFORM_X      =   (1<<0),
        /// <summary>
        /// 创建位置 Y 属性 track
        /// </summary>
        NP_TRANSFORM_Y      =   (1<<1),
        /// <summary>
        /// 创建位置 Z 属性 track
        /// </summary>
        NP_TRANSFORM_Z      =   (1<<2),
        /// <summary>
        /// 创建位置 XYZ 属性 track
        /// </summary>
        NP_TRANSFORM_XYZ    =   (1<<3),

        /// <summary>
        /// 创建缩放 X 属性 track
        /// </summary>
        NP_SCALE_X          =   (1<<4),
        /// <summary>
        /// 创建缩放 Y 属性 track
        /// </summary>
        NP_SCALE_Y          =   (1<<5),
        /// <summary>
        /// 创建缩放 Z 属性 track
        /// </summary>
        NP_SCALE_Z          =   (1<<6),
        /// <summary>
        /// 创建缩放 XYZ 属性 track
        /// </summary>
        NP_SCALE_XYZ        =   (1<<7),
        /// <summary>
        /// 欧拉角属性,数据类型是float, 单位角度
        /// </summary>
        NP_ROTATE_X         =   (1<<8),
        /// <summary>
        /// 创建欧拉角 Y 属性 track
        /// </summary>
        NP_ROTATE_Y         =   (1<<9),
        /// <summary>
        /// 创建欧拉角 Z 属性 track
        /// </summary>
        NP_ROTATE_Z         =   (1<<10),
        /// <summary>
        /// 创建欧拉角 XYZ 属性 track
        /// </summary>
        NP_ROTATE_XYZ       =   (1<<11),
        /// <summary>
        /// 创建四元数旋转属性 track
        /// </summary>
        NP_QUAT             =   (1<<12),
        /// <summary>
        /// 创建颜色 RGB 属性 track
        /// </summary>
        NP_COLOR_RGB        =   (1<<13),
        /// <summary>
        /// 创建颜色 Alpha 属性 track
        /// </summary>
        NP_COLOR_ALPHA      =   (1<<14),
        /// <summary>
        /// 创建可见性属性 track
        /// </summary>
        NP_VISIBLE          =   (1<<15),
        /// <summary>
        /// 默认组合:位置/缩放/欧拉角均以 XYZ 整体形式创建
        /// </summary>
        NP_Default          =   NP_TRANSFORM_XYZ | NP_SCALE_XYZ | NP_ROTATE_XYZ
    };

    using   NodeProperyBits     =   FEFlags<NodeProperyBit,uint32>;
    /// <summary>
    /// 关键帧值
    /// </summary>
    using   KFValue =   std::variant<std::monostate,uint8,float,float2,float3,float4,quatf,real,real2,real3,real4,quatr,uint8x4
                                    ,int,int2,int3,int4,uint,uint2,uint3,uint4>;

    /// <summary>
    /// 关键帧值逐类型相加:算术类型取公共类型,容器类型按元素类型转换,类型不兼容时返回 monostate
    /// </summary>
    /// <param name="x">左操作数关键帧值</param>
    /// <param name="y">右操作数关键帧值</param>
    /// <returns>相加后的关键帧值,无法运算时为 monostate</returns>
    inline  KFValue operator+(const KFValue& x, const KFValue& y)
    {
        return std::visit([](auto&& a, auto&& b) -> KFValue
        {
            using   T   =   std::decay_t<decltype(a)>;
            using   U   =   std::decay_t<decltype(b)>;
            if constexpr (std::is_same_v<T, std::monostate> || std::is_same_v<U, std::monostate>)
                return std::monostate{};
            else if constexpr (std::is_arithmetic_v<T> && std::is_arithmetic_v<U>)
            {
                using   Common  =   std::common_type_t<T, U>;
                return  KFValue{Common(a + b)};
            }
            else if constexpr (!std::is_arithmetic_v<T> && std::is_arithmetic_v<U>)
                return KFValue{a + static_cast<typename T::value_type>(b)};
            else if constexpr (std::is_arithmetic_v<T> && !std::is_arithmetic_v<U>)
                return KFValue{static_cast<typename U::value_type>(a) + b};
            else if constexpr (std::is_same_v<U,T>)
                return KFValue{a + b};
            else
                return std::monostate{};
        }, x, y);
    }

    /// <summary>
    /// 关键帧值逐类型相减:算术类型取公共类型,容器类型按元素类型转换,类型不兼容时返回 monostate
    /// </summary>
    /// <param name="x">左操作数关键帧值</param>
    /// <param name="y">右操作数关键帧值</param>
    /// <returns>相减后的关键帧值,无法运算时为 monostate</returns>
    inline  KFValue operator-(const KFValue& x, const KFValue& y)
    {
        return std::visit([](auto&& a, auto&& b) -> KFValue
        {
            using   T   =   std::decay_t<decltype(a)>;
            using   U   =   std::decay_t<decltype(b)>;
            if constexpr (std::is_same_v<T, std::monostate> || std::is_same_v<U, std::monostate>)
                return std::monostate{};
            else if constexpr (std::is_arithmetic_v<T> && std::is_arithmetic_v<U>)
            {
                using   Common  =   std::common_type_t<T, U>;
                return  KFValue{Common(a - b)};
            }
            else if constexpr (!std::is_arithmetic_v<T> && std::is_arithmetic_v<U>)
                return KFValue{a - static_cast<typename T::value_type>(b)};
            else if constexpr (std::is_arithmetic_v<T> && !std::is_arithmetic_v<U>)
                return KFValue{static_cast<typename U::value_type>(a) - b};
            else if constexpr (std::is_same_v<U,T>)
                return KFValue{a - b};
            else
                return std::monostate{};
        }, x, y);
    }

    /// <summary>
    /// 关键帧值逐类型相乘:算术类型取公共类型,容器类型按元素类型转换,类型不兼容时返回 monostate
    /// </summary>
    /// <param name="x">左操作数关键帧值</param>
    /// <param name="y">右操作数关键帧值</param>
    /// <returns>相乘后的关键帧值,无法运算时为 monostate</returns>
    inline  KFValue operator*(const KFValue& x, const KFValue& y)
    {
        return std::visit([](auto&& a, auto&& b) -> KFValue
        {
            using   T   =   std::decay_t<decltype(a)>;
            using   U   =   std::decay_t<decltype(b)>;
            if constexpr (std::is_same_v<T, std::monostate> || std::is_same_v<U, std::monostate>)
                return std::monostate{};
            else if constexpr (std::is_arithmetic_v<T> && std::is_arithmetic_v<U>)
            {
                using   Common  =   std::common_type_t<T, U>;
                return  KFValue{Common(a * b)};
            }
            else if constexpr (!std::is_arithmetic_v<T> && std::is_arithmetic_v<U>)
                return KFValue{a * static_cast<typename T::value_type>(b)};
            else if constexpr (std::is_arithmetic_v<T> && !std::is_arithmetic_v<U>)
                return KFValue{static_cast<typename U::value_type>(a) * b};
            else if constexpr (std::is_same_v<U,T>)
                return KFValue{a * b};
            else
                return std::monostate{};
        }, x, y);
    }
    /// <summary>
    /// 关键帧值与标量相乘:标量广播到容器各分量,算术类型取公共类型
    /// </summary>
    /// <typeparam name="TValue">标量类型,须为算术类型</typeparam>
    /// <param name="x">关键帧值</param>
    /// <param name="y">标量乘数</param>
    /// <returns>相乘后的关键帧值,无法运算时为 monostate</returns>
    template<typename TValue, typename = std::enable_if_t<std::is_arithmetic_v<TValue>>>
    inline  KFValue operator*(const KFValue& x, const TValue& y)
    {
        return std::visit([&](auto&& a) -> KFValue
        {
            using   T   =   std::decay_t<decltype(a)>;
            if constexpr (std::is_same_v<T, std::monostate>)
                return std::monostate{};
            else if constexpr (std::is_arithmetic_v<T>)
            {
                using   Common  =   std::common_type_t<T, TValue>;
                return  KFValue{Common(a * y)};
            }
            else if constexpr (std::is_same_v<TValue,T>)
                return KFValue{a * y};
            else if constexpr (!std::is_arithmetic_v<T>)
                return KFValue{a * static_cast<typename T::value_type>(y)};
            else
                return std::monostate{};
        }, x);
    }
    /// <summary>
    /// 标量与关键帧值相乘(交换写法):标量广播到容器各分量,算术类型取公共类型
    /// </summary>
    /// <typeparam name="TValue">标量类型,须为算术类型</typeparam>
    /// <param name="y">标量乘数</param>
    /// <param name="x">关键帧值</param>
    /// <returns>相乘后的关键帧值,无法运算时为 monostate</returns>
    template<typename TValue, typename = std::enable_if_t<std::is_arithmetic_v<TValue>>>
    inline  KFValue operator*(const TValue& y,const KFValue& x)
    {
        return std::visit([&](auto&& a) -> KFValue
        {
            using   T   =   std::decay_t<decltype(a)>;
            if constexpr (std::is_same_v<T, std::monostate>)
                return std::monostate{};
            else if constexpr (std::is_arithmetic_v<T>)
            {
                using   Common  =   std::common_type_t<T, TValue>;
                return  KFValue{Common(a * y)};
            }
            else if constexpr (std::is_same_v<TValue,T>)
                return KFValue{a * y};
            else if constexpr (!std::is_arithmetic_v<T>)
                return KFValue{a * static_cast<typename T::value_type>(y)};
            else
                return std::monostate{};
        }, x);
    }

    /// <summary>
    /// 关键帧值逐类型相除:算术类型取公共类型,容器类型直接相除,类型不兼容时返回 monostate
    /// </summary>
    /// <param name="x">被除数关键帧值</param>
    /// <param name="y">除数关键帧值</param>
    /// <returns>相除后的关键帧值,无法运算时为 monostate</returns>
    inline  KFValue operator/(const KFValue& x, const KFValue& y)
    {
        return std::visit([](auto&& a, auto&& b) -> KFValue
        {
            using   T   =   std::decay_t<decltype(a)>;
            using   U   =   std::decay_t<decltype(b)>;
            if constexpr (std::is_same_v<T, std::monostate> || std::is_same_v<U, std::monostate>)
                return std::monostate{};
            else if constexpr (std::is_arithmetic_v<T> && std::is_arithmetic_v<U>)
            {
                using   Common  =   std::common_type_t<T, U>;
                return  KFValue{Common(a / b)};
            }
            else
                return KFValue{a / b};
        }, x, y);
    }
}


