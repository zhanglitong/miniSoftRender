#pragma     once
#include    <string>
#include    "FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// 图像/缓冲视图的宽高层面标志位:描述一个视图包含哪些方面,
    /// 按位 OR 组合,保持与 Vulkan VkImageAspectFlagBits 取值一致
    /// </summary>
    enum    FEAspect
    {
        /// <summary>
        /// 颜色数据
        /// </summary>
        ASPECT_COLOR_BIT                =   0x00000001,
        /// <summary>
        /// 深度数据
        /// </summary>
        ASPECT_DEPTH_BIT                =   0x00000002,
        /// <summary>
        /// 模板数据
        /// </summary>
        ASPECT_STENCIL_BIT              =   0x00000004,
        /// <summary>
        /// 元数据(用于片外元数据平面)
        /// </summary>
        ASPECT_METADATA_BIT             =   0x00000008,
        /// <summary>
        /// 多平面图像的平面 0
        /// </summary>
        ASPECT_PLANE_0_BIT              =   0x00000010,
        /// <summary>
        /// 多平面图像的平面 1
        /// </summary>
        ASPECT_PLANE_1_BIT              =   0x00000020,
        /// <summary>
        /// 多平面图像的平面 2
        /// </summary>
        ASPECT_PLANE_2_BIT              =   0x00000040,
        /// <summary>
        /// 不包含任何方面
        /// </summary>
        ASPECT_NONE                     =   0,
        /// <summary>
        /// 内存平面 0(EXT 扩展)
        /// </summary>
        ASPECT_MEMORY_PLANE_0_BIT_EXT   =   0x00000080,
        /// <summary>
        /// 内存平面 1(EXT 扩展)
        /// </summary>
        ASPECT_MEMORY_PLANE_1_BIT_EXT   =   0x00000100,
        /// <summary>
        /// 内存平面 2(EXT 扩展)
        /// </summary>
        ASPECT_MEMORY_PLANE_2_BIT_EXT   =   0x00000200,
        /// <summary>
        /// 内存平面 3(EXT 扩展)
        /// </summary>
        ASPECT_MEMORY_PLANE_3_BIT_EXT   =   0x00000400,
        /// <summary>
        /// 平面 0 的 KHR 别名,取值同 ASPECT_PLANE_0_BIT
        /// </summary>
        ASPECT_PLANE_0_BIT_KHR          =   ASPECT_PLANE_0_BIT,
        /// <summary>
        /// 平面 1 的 KHR 别名,取值同 ASPECT_PLANE_1_BIT
        /// </summary>
        ASPECT_PLANE_1_BIT_KHR          =   ASPECT_PLANE_1_BIT,
        /// <summary>
        /// 平面 2 的 KHR 别名,取值同 ASPECT_PLANE_2_BIT
        /// </summary>
        ASPECT_PLANE_2_BIT_KHR          =   ASPECT_PLANE_2_BIT,
    };

}
