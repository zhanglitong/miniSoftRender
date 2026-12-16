#pragma     once

#include    "../image/FEImage.h"

#include    "FEPBuffer.h"
#include    "FERenderPass.h"
#include    "FEGImage.h"
#include    "FEGImageView.h"

namespace   FE
{
    /// <summary>
    /// 用来重载绘制结果的画布
    /// </summary>
    class   FE_API  FEFrameBuffer :public RSObject
    {
    public:
        /// <summary>
        /// 帧缓冲创建参数
        /// </summary>
        struct  CreateInfo
        {
            RenderPassPtr   _renderPass     =   nullptr;    ///< 关联的渲染通道
            GImgView        _depth          =   nullptr;    ///< 深度附件视图
            GImgViews       _colors;                        ///< 颜色附件视图列表
            /// <summary>
            /// width  必须不能大于 pColors / pDepth : width;
            /// height 必须不能大于 pColors / pDepth : height;
            /// </summary>
            uint32_t        _width          =   0;          ///< 画布宽度
            uint32_t        _height         =   0;          ///< 画布高度
            uint32_t        _layers         =   1;          ///< 图层数
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFrameBuffer(FEContext& ctx)
            :RSObject(ctx)
        {}

        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源帧缓冲</param>
        FEFrameBuffer(const FEFrameBuffer& other)
            :RSObject(other)
        {}
        /// <summary>
        /// 获取帧缓冲创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 创建帧缓冲
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool    create(const CreateInfo& info)  =   0;
        /// <summary>
        /// 调整帧缓冲尺寸
        /// </summary>
        /// <param name="dims">新的宽高深三维尺寸</param>
        /// <returns>是否调整成功</returns>
        virtual bool    resize(const uint3& dims) = 0;
    protected:
        CreateInfo  _cInfo;     ///< 帧缓冲创建参数
    };
    /// <summary>
    /// 帧缓冲创建参数别名
    /// </summary>
    using   FBCreateInfo    =   FEFrameBuffer::CreateInfo;
    /// <summary>
    /// 帧缓冲智能指针别名
    /// </summary>
    using   FBOPtr          =   SharedPtr<FEFrameBuffer>;
    /// <summary>
    /// 帧缓冲智能指针别名
    /// </summary>
    using   FrameBuffer     =   SharedPtr<FEFrameBuffer>;
    /// <summary>
    /// 帧缓冲指针列表
    /// </summary>
    using   FrameBuffers    =   std::vector<FrameBuffer>;
}
