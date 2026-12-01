#pragma     once
#include    "FEFlags.hpp"

namespace   FE
{
    /// <summary>
    /// 图像类型:区分一维/二维/三维图像资源,对应 Vulkan VkImageType
    /// </summary>
    enum  FEImageType :uint32_t
    {
        /// <summary>
        /// 一维图像,只有宽度维度
        /// </summary>
        IT_1D       =   0,
        /// <summary>
        /// 二维图像,最常见的纹理与渲染目标
        /// </summary>
        IT_2D       =   1,
        /// <summary>
        /// 三维图像,用于体纹理
        /// </summary>
        IT_3D       =   2,
    };
}
