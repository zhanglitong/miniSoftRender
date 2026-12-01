#pragma     once
#include    "FEFlags.hpp"

namespace   FE
{
    /// <summary>
    /// 图像用途标志位:描述图像资源允许的访问方式,可按位 OR 组合成 ImageUsageBits
    /// </summary>
    enum    FEImageUsageBit
    {
        /// <summary>
        /// 可作为传输(拷贝)的源
        /// </summary>
        USAGE_TRANSFER_SRC                  =   0x00000001,
        /// <summary>
        /// 可作为传输(拷贝)的目的地
        /// </summary>
        USAGE_TRANSFER_DST                  =   0x00000002,
        /// <summary>
        /// 可被采样器读取(纹理采样)
        /// </summary>
        USAGE_SAMPLED                       =   0x00000004,
        /// <summary>
        /// 可作为存储图像(着色器中读写)
        /// </summary>
        USAGE_STORAGE                       =   0x00000008,
        /// <summary>
        /// 可作为颜色附件(渲染目标)
        /// </summary>
        USAGE_COLOR_ATTACHMENT              =   0x00000010,
        /// <summary>
        /// 可作为深度/模板附件
        /// </summary>
        USAGE_DEPTH_STENCIL_ATTACHMENT      =   0x00000020,
        /// <summary>
        /// 仅作为临时附件,渲染结束后内容可丢弃
        /// </summary>
        USAGE_TRANSIENT_ATTACHMENT          =   0x00000040,
        /// <summary>
        /// 可在同一渲染通道内作为输入附件读取
        /// </summary>
        USAGE_INPUT_ATTACHMENT              =   0x00000080,
        /// <summary>
        /// 视频解码的输出目标
        /// </summary>
        USAGE_VIDEO_DECODE_DST              =   0x00000400,
        /// <summary>
        /// 视频解码的输入源
        /// </summary>
        USAGE_VIDEO_DECODE_SRC              =   0x00000800,
        /// <summary>
        /// 视频解码的参考帧缓冲(DPB)
        /// </summary>
        USAGE_VIDEO_DECODE_DPB              =   0x00001000,
        /// <summary>
        /// 可作为片元密度图
        /// </summary>
        USAGE_FRAGMENT_DENSITY_MAP          =   0x00000200,
        /// <summary>
        /// 允许主机直接进行传输访问
        /// </summary>
        USAGE_HOST_TRANSFER                 =   0x00400000,
        /// <summary>
        /// 允许附件反馈环路(同一图像既作输入又作颜色附件)
        /// </summary>
        USAGE_ATTACHMENT_FEEDBACK_LOOP      =   0x00080000,
        /// <summary>
        /// QCOM 采样权重图
        /// </summary>
        USAGE_SAMPLE_WEIGHT_QCOM            =   0x00100000,
        /// <summary>
        /// QCOM 块匹配图
        /// </summary>
        USAGE_SAMPLE_BLOCK_MATCH_QCOM       =   0x00200000,
    };

    /// <summary>
    /// 图像用途标志集合:由 FEImageUsageBit 组合而成的位标志类型
    /// </summary>
    using   ImageUsageBits  =   FEFlags<FEImageUsageBit, uint32_t>;

}
