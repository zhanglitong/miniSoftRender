#pragma     once
#include    <string>
#include    "FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// 图像布局:数值与 VkImageLayout 对齐,描述图像在图形管线中的访问方式,
    /// 决定渲染/拷贝/采样前后的屏障转换目标
    /// </summary>
    enum    FEImageLayout:uint32_t
    {
        /// <summary>
        /// 未定义布局,内容不可用;首次使用或丢弃原内容前使用
        /// </summary>
        IL_UNDEFINED                                    =   0,
        /// <summary>
        /// 通用布局,支持任意访问,但性能不是最优
        /// </summary>
        IL_GENERAL                                      =   1,
        /// <summary>
        /// 颜色附件最优布局,作为渲染目标的颜色写入
        /// </summary>
        IL_COLOR_ATTACHMENT_OPTIMAL                     =   2,
        /// <summary>
        /// 深度/模板附件最优布局,渲染时写入深度与模板
        /// </summary>
        IL_DEPTH_STENCIL_ATTACHMENT_OPTIMAL             =   3,
        /// <summary>
        /// 深度/模板只读最优布局,同时作为附件与着色器输入读取
        /// </summary>
        IL_DEPTH_STENCIL_READ_ONLY_OPTIMAL              =   4,
        /// <summary>
        /// 着色器只读最优布局,纹理采样时使用
        /// </summary>
        IL_SHADER_READ_ONLY_OPTIMAL                     =   5,
        /// <summary>
        /// 传输源最优布局,作为拷贝/上传的读取方
        /// </summary>
        IL_TRANSFER_SRC_OPTIMAL                         =   6,
        /// <summary>
        /// 传输目标最优布局,作为拷贝/上传的写入方
        /// </summary>
        IL_TRANSFER_DST_OPTIMAL                         =   7,
        /// <summary>
        /// 预初始化布局,内容由窗口系统等外部保证有效
        /// </summary>
        IL_PREINITIALIZED                               =   8,
        /// <summary>
        /// 深度只读、模板可写附件布局
        /// </summary>
        IL_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL   =   1000117000,
        /// <summary>
        /// 深度可写、模板只读附件布局
        /// </summary>
        IL_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL   =   1000117001,
        /// <summary>
        /// 仅深度附件最优布局
        /// </summary>
        IL_DEPTH_ATTACHMENT_OPTIMAL                     =   1000241000,
        /// <summary>
        /// 深度只读最优布局(仅深度)
        /// </summary>
        IL_DEPTH_READ_ONLY_OPTIMAL                      =   1000241001,
        /// <summary>
        /// 仅模板附件最优布局
        /// </summary>
        IL_STENCIL_ATTACHMENT_OPTIMAL                   =   1000241002,
        /// <summary>
        /// 模板只读最优布局(仅模板)
        /// </summary>
        IL_STENCIL_READ_ONLY_OPTIMAL                    =   1000241003,
        /// <summary>
        /// 只读最优布局,深度与模板均只读
        /// </summary>
        IL_READ_ONLY_OPTIMAL                            =   1000314000,
        /// <summary>
        /// 附件最优布局,可读写
        /// </summary>
        IL_ATTACHMENT_OPTIMAL                           =   1000314001,
        /// <summary>
        /// 呈现源布局,交换链图像交给呈现引擎前的布局
        /// </summary>
        IL_PRESENT_SRC                                  =   1000001002,
        /// <summary>
        /// 视频解码输出目标布局
        /// </summary>
        IL_VIDEO_DECODE_DST                             =   1000024000,
        /// <summary>
        /// 视频解码源布局
        /// </summary>
        IL_VIDEO_DECODE_SRC                             =   1000024001,
        /// <summary>
        /// 视频解码参考帧缓冲(DPB)布局
        /// </summary>
        IL_VIDEO_DECODE_DPB                             =   1000024002,
        /// <summary>
        /// 共享呈现布局,支持跨队列/跨进程共享呈现
        /// </summary>
        IL_SHARED_PRESENT                               =   1000111000,
        /// <summary>
        /// 片元密度图只读最优布局
        /// </summary>
        IL_FRAGMENT_DENSITY_MAP_OPTIMAL                 =   1000218000,
        /// <summary>
        /// 片元着色率附件最优布局
        /// </summary>
        IL_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL     =   1000164003,
    };
}
