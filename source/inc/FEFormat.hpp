#pragma     once
#include    <string>
#include    "FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// _UNORM      无符号整数 归一化：将整数映射到 [ 0.0, 1.0] 范围的浮点数      顶点颜色、法线贴图
    /// _SNORM      有符号整数 归一化：将整数映射到 [-1.0, 1.0] 范围的浮点数      切线空间向量、法线贴图
    /// _USCALED    无符号整数 缩放：  将整数原值转换为浮点数（无范围限制）	      自定义顶点属性，如需要原始值的数据
    /// _SSCALED    有符号整数 缩放：  将整数原值转换为浮点数（基本无范围限制）	  传输需精确计算或范围不限于[-1,1]的数据
    /// _UINT       无符号整数 无转换：数据作为无符号整数传递                     骨骼索引、自定义标识符
    /// _SINT       有符号整数 无转换：数据作为有符号整数传递                     同理，需整型计算的属性
    /// </summary>
    enum    FEFormat : uint16_t
    {
        /// <summary>
        /// 无效格式占位,表示未指定格式
        /// </summary>
        FMT_NONE            =   0,
        /// <summary>
        /// 单通道 8bit 无符号归一化,映射到 [0,1]
        /// </summary>
        FMT_R8_UNORM            ,
        /// <summary>
        /// 单通道 8bit 有符号归一化,映射到 [-1,1]
        /// </summary>
        FMT_R8_SNORM            ,
        /// <summary>
        /// 单通道 8bit 无符号缩放,整数原值转浮点
        /// </summary>
        FMT_R8_USCALED          ,
        /// <summary>
        /// 单通道 8bit 有符号缩放,整数原值转浮点
        /// </summary>
        FMT_R8_SSCALED          ,
        /// <summary>
        /// 单通道 8bit 无符号整数,不做数值转换
        /// </summary>
        FMT_R8_UINT             ,
        /// <summary>
        /// 单通道 8bit 有符号整数,不做数值转换
        /// </summary>
        FMT_R8_SINT             ,
        /// <summary>
        /// 双通道各 4bit 无符号归一化,打包为 8bit
        /// </summary>
        FMT_R4G4_UNORM          ,

        /// <summary>
        /// 双通道 8bit 无符号归一化
        /// </summary>
        FMT_R8G8_UNORM          ,
        /// <summary>
        /// 双通道 8bit 有符号归一化
        /// </summary>
        FMT_R8G8_SNORM          ,
        /// <summary>
        /// 双通道 8bit 无符号缩放
        /// </summary>
        FMT_R8G8_USCALED        ,
        /// <summary>
        /// 双通道 8bit 有符号缩放
        /// </summary>
        FMT_R8G8_SSCALED        ,
        /// <summary>
        /// 双通道 8bit 无符号整数
        /// </summary>
        FMT_R8G8_UINT           ,
        /// <summary>
        /// 双通道 8bit 有符号整数
        /// </summary>
        FMT_R8G8_SINT           ,

        /// <summary>
        /// 四通道各 4bit 无符号归一化,16bit 打包(RGBA 顺序)
        /// </summary>
        FMT_R4G4B4A4_UNORM      ,
        /// <summary>
        /// 四通道各 4bit 无符号归一化,16bit 打包(BGRA 顺序)
        /// </summary>
        FMT_B4G4R4A4_UNORM      ,
        /// <summary>
        /// RGB 5/6/5 无符号归一化,16bit 无 alpha
        /// </summary>
        FMT_R5G6B5_UNORM        ,
        /// <summary>
        /// BGR 5/6/5 无符号归一化,16bit 无 alpha
        /// </summary>
        FMT_B5G6R5_UNORM        ,
        /// <summary>
        /// RGBA 5/5/5/1 无符号归一化,16bit 打包
        /// </summary>
        FMT_R5G5B5A1_UNORM      ,
        /// <summary>
        /// BGRA 5/5/5/1 无符号归一化,16bit 打包
        /// </summary>
        FMT_B5G5R5A1_UNORM      ,
        /// <summary>
        /// ARGB 1/5/5/5 无符号归一化,16bit 打包
        /// </summary>
        FMT_A1R5G5B5_UNORM      ,

        /// <summary>
        /// 三通道 8bit 无符号归一化
        /// </summary>
        FMT_R8G8B8_UNORM        ,
        /// <summary>
        /// 三通道 8bit 有符号归一化
        /// </summary>
        FMT_R8G8B8_SNORM        ,
        /// <summary>
        /// 三通道 8bit 无符号缩放
        /// </summary>
        FMT_R8G8B8_USCALED      ,
        /// <summary>
        /// 三通道 8bit 有符号缩放
        /// </summary>
        FMT_R8G8B8_SSCALED      ,
        /// <summary>
        /// 三通道 8bit 无符号整数
        /// </summary>
        FMT_R8G8B8_UINT         ,
        /// <summary>
        /// 三通道 8bit 有符号整数
        /// </summary>
        FMT_R8G8B8_SINT         ,

        /// <summary>
        /// 四通道 8bit 无符号归一化(RGBA 顺序)
        /// </summary>
        FMT_R8G8B8A8_UNORM      ,
        /// <summary>
        /// 四通道 8bit 有符号归一化(RGBA 顺序)
        /// </summary>
        FMT_R8G8B8A8_SNORM      ,
        /// <summary>
        /// 四通道 8bit 无符号缩放(RGBA 顺序)
        /// </summary>
        FMT_R8G8B8A8_USCALED    ,
        /// <summary>
        /// 四通道 8bit 有符号缩放(RGBA 顺序)
        /// </summary>
        FMT_R8G8B8A8_SSCALED    ,
        /// <summary>
        /// 四通道 8bit 无符号整数(RGBA 顺序)
        /// </summary>
        FMT_R8G8B8A8_UINT       ,
        /// <summary>
        /// 四通道 8bit 有符号整数(RGBA 顺序)
        /// </summary>
        FMT_R8G8B8A8_SINT       ,

        /// <summary>
        /// 四通道 8bit 无符号归一化(BGRA 顺序)
        /// </summary>
        FMT_B8G8R8A8_UNORM      ,
        /// <summary>
        /// 四通道 8bit 有符号归一化(BGRA 顺序)
        /// </summary>
        FMT_B8G8R8A8_SNORM      ,
        /// <summary>
        /// 四通道 8bit 无符号缩放(BGRA 顺序)
        /// </summary>
        FMT_B8G8R8A8_USCALED    ,
        /// <summary>
        /// 四通道 8bit 有符号缩放(BGRA 顺序)
        /// </summary>
        FMT_B8G8R8A8_SSCALED    ,
        /// <summary>
        /// 四通道 8bit 无符号整数(BGRA 顺序)
        /// </summary>
        FMT_B8G8R8A8_UINT       ,
        /// <summary>
        /// 四通道 8bit 有符号整数(BGRA 顺序)
        /// </summary>
        FMT_B8G8R8A8_SINT       ,

        /// <summary>
        /// 单 word 打包 A2B10G10R10 无符号归一化
        /// </summary>
        FMT_A2B10G10R10_UNORM   ,
        /// <summary>
        /// 单 word 打包 A2B10G10R10 有符号归一化
        /// </summary>
        FMT_A2B10G10R10_SNORM   ,
        /// <summary>
        /// 单 word 打包 A2B10G10R10 无符号缩放
        /// </summary>
        FMT_A2B10G10R10_USCALED ,
        /// <summary>
        /// 单 word 打包 A2B10G10R10 有符号缩放
        /// </summary>
        FMT_A2B10G10R10_SSCALED ,
        /// <summary>
        /// 单 word 打包 A2B10G10R10 无符号整数
        /// </summary>
        FMT_A2B10G10R10_UINT    ,
        /// <summary>
        /// 单 word 打包 A2B10G10R10 有符号整数
        /// </summary>
        FMT_A2B10G10R10_SINT    ,

        /// <summary>
        /// 单通道 16bit 无符号归一化
        /// </summary>
        FMT_R16_UNORM           ,
        /// <summary>
        /// 单通道 16bit 有符号归一化
        /// </summary>
        FMT_R16_SNORM           ,
        /// <summary>
        /// 单通道 16bit 无符号缩放
        /// </summary>
        FMT_R16_USCALED         ,
        /// <summary>
        /// 单通道 16bit 有符号缩放
        /// </summary>
        FMT_R16_SSCALED         ,
        /// <summary>
        /// 单通道 16bit 无符号整数
        /// </summary>
        FMT_R16_UINT            ,
        /// <summary>
        /// 单通道 16bit 有符号整数
        /// </summary>
        FMT_R16_SINT            ,

        /// <summary>
        /// 双通道 16bit 无符号归一化
        /// </summary>
        FMT_R16G16_UNORM        ,
        /// <summary>
        /// 双通道 16bit 有符号归一化
        /// </summary>
        FMT_R16G16_SNORM        ,
        /// <summary>
        /// 双通道 16bit 无符号缩放
        /// </summary>
        FMT_R16G16_USCALED      ,
        /// <summary>
        /// 双通道 16bit 有符号缩放
        /// </summary>
        FMT_R16G16_SSCALED      ,
        /// <summary>
        /// 双通道 16bit 无符号整数
        /// </summary>
        FMT_R16G16_UINT         ,
        /// <summary>
        /// 双通道 16bit 有符号整数
        /// </summary>
        FMT_R16G16_SINT         ,

        /// <summary>
        /// 三通道 16bit 无符号归一化
        /// </summary>
        FMT_R16G16B16_UNORM     ,
        /// <summary>
        /// 三通道 16bit 有符号归一化
        /// </summary>
        FMT_R16G16B16_SNORM     ,
        /// <summary>
        /// 三通道 16bit 无符号缩放
        /// </summary>
        FMT_R16G16B16_USCALED   ,
        /// <summary>
        /// 三通道 16bit 有符号缩放
        /// </summary>
        FMT_R16G16B16_SSCALED   ,
        /// <summary>
        /// 三通道 16bit 无符号整数
        /// </summary>
        FMT_R16G16B16_UINT      ,
        /// <summary>
        /// 三通道 16bit 有符号整数
        /// </summary>
        FMT_R16G16B16_SINT      ,

        /// <summary>
        /// 四通道 16bit 无符号归一化
        /// </summary>
        FMT_R16G16B16A16_UNORM  ,
        /// <summary>
        /// 四通道 16bit 有符号归一化
        /// </summary>
        FMT_R16G16B16A16_SNORM  ,
        /// <summary>
        /// 四通道 16bit 无符号缩放
        /// </summary>
        FMT_R16G16B16A16_USCALED,
        /// <summary>
        /// 四通道 16bit 有符号缩放
        /// </summary>
        FMT_R16G16B16A16_SSCALED,
        /// <summary>
        /// 四通道 16bit 无符号整数
        /// </summary>
        FMT_R16G16B16A16_UINT   ,
        /// <summary>
        /// 四通道 16bit 有符号整数
        /// </summary>
        FMT_R16G16B16A16_SINT   ,

        /// <summary>
        /// 单通道 32bit 无符号整数
        /// </summary>
        FMT_R32_UINT            ,
        /// <summary>
        /// 单通道 32bit 有符号整数
        /// </summary>
        FMT_R32_SINT            ,

        /// <summary>
        /// 双通道 32bit 无符号整数
        /// </summary>
        FMT_R32G32_UINT         ,
        /// <summary>
        /// 双通道 32bit 有符号整数
        /// </summary>
        FMT_R32G32_SINT         ,

        /// <summary>
        /// 三通道 32bit 无符号整数
        /// </summary>
        FMT_R32G32B32_UINT      ,
        /// <summary>
        /// 三通道 32bit 有符号整数
        /// </summary>
        FMT_R32G32B32_SINT      ,

        /// <summary>
        /// 四通道 32bit 无符号整数
        /// </summary>
        FMT_R32G32B32A32_UINT   ,
        /// <summary>
        /// 四通道 32bit 有符号整数
        /// </summary>
        FMT_R32G32B32A32_SINT   ,

        /// <summary>
        /// 单通道半精度浮点(float16)
        /// </summary>
        FMT_R16_FLOAT           ,
        /// <summary>
        /// 双通道半精度浮点
        /// </summary>
        FMT_R16G16_FLOAT        ,
        /// <summary>
        /// 三通道半精度浮点
        /// </summary>
        FMT_R16G16B16_FLOAT     ,
        /// <summary>
        /// 四通道半精度浮点
        /// </summary>
        FMT_R16G16B16A16_FLOAT  ,

        /// <summary>
        /// 单通道 32bit 浮点
        /// </summary>
        FMT_R32_FLOAT           ,
        /// <summary>
        /// 双通道 32bit 浮点
        /// </summary>
        FMT_R32G32_FLOAT        ,
        /// <summary>
        /// 三通道 32bit 浮点
        /// </summary>
        FMT_R32G32B32_FLOAT     ,
        /// <summary>
        /// 四通道 32bit 浮点
        /// </summary>
        FMT_R32G32B32A32_FLOAT  ,

        /// <summary>
        /// 16bit 深度,无符号归一化
        /// </summary>
        FMT_D16_UNORM           ,
        /// <summary>
        /// 32bit 深度,无符号归一化
        /// </summary>
        FMT_D32_UNORM           ,
        /// <summary>
        /// 32bit 深度 + 8bit 模板,无符号归一化
        /// </summary>
        FMT_D32_S8_UNORM        ,

        /// =====================================================================
        /// 块压缩纹理格式(4x4 块,数据为整块字节,无逐像素访问语义)
        /// 主要来源于 KTX/KTX2 容器透传:加载/保存时块数据原样拷贝,
        /// 解码由 GPU 采样硬件完成,CPU 侧不做块解码
        /// BC 系列只支持桌面端;ETC2/EAC 面向移动端;ASTC 全平台
        /// =====================================================================
        /// <summary>
        /// 4x4 块压缩 RGB(无 alpha),无符号归一化
        /// </summary>
        FMT_BC1_RGB_UNORM       ,
        /// <summary>
        /// 4x4 块压缩 RGB(无 alpha),sRGB 编码
        /// </summary>
        FMT_BC1_RGB_SRGB        ,
        /// <summary>
        /// 4x4 块压缩 RGBA(1bit alpha),无符号归一化
        /// </summary>
        FMT_BC1_RGBA_UNORM      ,
        /// <summary>
        /// 4x4 块压缩 RGBA(1bit alpha),sRGB 编码
        /// </summary>
        FMT_BC1_RGBA_SRGB       ,
        /// <summary>
        /// 4x4 块压缩 RGBA(显式 4bit alpha),无符号归一化
        /// </summary>
        FMT_BC2_UNORM           ,
        /// <summary>
        /// 4x4 块压缩 RGBA(显式 4bit alpha),sRGB 编码
        /// </summary>
        FMT_BC2_SRGB            ,
        /// <summary>
        /// 4x4 块压缩 RGBA(插值 alpha),无符号归一化
        /// </summary>
        FMT_BC3_UNORM           ,
        /// <summary>
        /// 4x4 块压缩 RGBA(插值 alpha),sRGB 编码
        /// </summary>
        FMT_BC3_SRGB            ,
        /// <summary>
        /// 4x4 块压缩单通道,无符号归一化(灰度)
        /// </summary>
        FMT_BC4_UNORM           ,
        /// <summary>
        /// 4x4 块压缩单通道,有符号归一化(灰度)
        /// </summary>
        FMT_BC4_SNORM           ,
        /// <summary>
        /// 4x4 块压缩双通道,无符号归一化(法线)
        /// </summary>
        FMT_BC5_UNORM           ,
        /// <summary>
        /// 4x4 块压缩双通道,有符号归一化(法线)
        /// </summary>
        FMT_BC5_SNORM           ,
        /// <summary>
        /// 4x4 块压缩 HDR 三通道,无符号浮点
        /// </summary>
        FMT_BC6H_UFLOAT         ,
        /// <summary>
        /// 4x4 块压缩 HDR 三通道,有符号浮点
        /// </summary>
        FMT_BC6H_SFLOAT         ,
        /// <summary>
        /// 4x4 块压缩高质量 RGBA,无符号归一化
        /// </summary>
        FMT_BC7_UNORM           ,
        /// <summary>
        /// 4x4 块压缩高质量 RGBA,sRGB 编码
        /// </summary>
        FMT_BC7_SRGB            ,

        /// <summary>
        /// 4x4 块压缩 RGB(ETC2),无符号归一化
        /// </summary>
        FMT_ETC2_R8G8B8_UNORM   ,
        /// <summary>
        /// 4x4 块压缩 RGB(ETC2),sRGB 编码
        /// </summary>
        FMT_ETC2_R8G8B8_SRGB    ,
        /// <summary>
        /// 4x4 块压缩 RGBA(ETC2),无符号归一化
        /// </summary>
        FMT_ETC2_R8G8B8A8_UNORM ,
        /// <summary>
        /// 4x4 块压缩 RGBA(ETC2),sRGB 编码
        /// </summary>
        FMT_ETC2_R8G8B8A8_SRGB  ,
        /// <summary>
        /// 4x4 块压缩单通道(EAC),无符号归一化
        /// </summary>
        FMT_EAC_R11_UNORM       ,
        /// <summary>
        /// 4x4 块压缩单通道(EAC),有符号归一化
        /// </summary>
        FMT_EAC_R11_SNORM       ,
        /// <summary>
        /// 4x4 块压缩双通道(EAC),无符号归一化
        /// </summary>
        FMT_EAC_R11G11_UNORM    ,
        /// <summary>
        /// 4x4 块压缩双通道(EAC),有符号归一化
        /// </summary>
        FMT_EAC_R11G11_SNORM    ,

        /// <summary>
        /// 4x4 块压缩(ASTC),无符号归一化
        /// </summary>
        FMT_ASTC_4x4_UNORM      ,
        /// <summary>
        /// 4x4 块压缩(ASTC),sRGB 编码
        /// </summary>
        FMT_ASTC_4x4_SRGB       ,
        /// <summary>
        /// 6x6 块压缩(ASTC),无符号归一化
        /// </summary>
        FMT_ASTC_6x6_UNORM      ,
        /// <summary>
        /// 6x6 块压缩(ASTC),sRGB 编码
        /// </summary>
        FMT_ASTC_6x6_SRGB       ,
        /// <summary>
        /// 8x8 块压缩(ASTC),无符号归一化
        /// </summary>
        FMT_ASTC_8x8_UNORM      ,
        /// <summary>
        /// 8x8 块压缩(ASTC),sRGB 编码
        /// </summary>
        FMT_ASTC_8x8_SRGB       ,

        /// =====================================================================
        /// 未压缩 sRGB 格式(交换链/颜色附件)
        /// 存储值按 sRGB 曲线编码:作为附件写入时硬件把着色器输出的线性值编码为
        /// sRGB,作为纹理采样时硬件把 sRGB 值解码为线性。与对应的 _UNORM 同尺寸。
        /// 追加在末尾以免改变既有枚举数值(材质/场景文件序列化依赖数值稳定)
        /// =====================================================================
        /// <summary>
        /// 四通道 8bit sRGB 编码(RGBA 顺序)
        /// </summary>
        FMT_R8G8B8A8_SRGB       ,
        /// <summary>
        /// 四通道 8bit sRGB 编码(BGRA 顺序)
        /// </summary>
        FMT_B8G8R8A8_SRGB       ,
        /// <summary>
        /// 枚举数量上限,非真实格式
        /// </summary>
        FMT_MAX                 ,
    };

}
