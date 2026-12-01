#pragma     once

#include    "../FEFormat.hpp"
#include    "RSObject.h"
namespace   FE
{
    /// <summary>
    /// 渲染通道抽象基类,描述一次渲染的附件格式与采样配置
    /// </summary>
    class   FE_API  FERenderPass :public RSObject
    {
    public:
        /// <summary>
        /// 渲染通道创建参数
        /// </summary>
        struct  CreateInfo
        {
            FEFormat    _colorFmt   =   FMT_R8G8B8A8_UNORM;     ///< 颜色附件格式
            FEFormat    _depthFmt   =   FMT_D32_S8_UNORM;       ///< 深度附件格式
            /// <summary>
            /// 是否包含 color attachment（OIT Geometry Pass 等无输出场景可置 false）
            /// </summary>
            bool        _withColor  =   true;
            /// <summary>
            /// 是否包含 depth/stencil attachment
            /// </summary>
            bool        _withDepth  =   true;
            /// <summary>
            /// 附件采样数(MSAA),需与管线 _sampleCount 一致
            /// </summary>
            uint        _samples    =   1;
        };
    protected:
        CreateInfo  _cInfo;     ///< 渲染通道创建参数
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FERenderPass(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源渲染通道</param>
        FERenderPass(const FERenderPass& other)
            :RSObject(other)
        {}
        /// <summary>
        /// 获取渲染通道创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 创建渲染通道
        /// </summary>
        /// <param name="cInfo">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool    create(const CreateInfo& cInfo) =   0;
    };
    /// <summary>
    /// 渲染通道智能指针别名
    /// </summary>
    using   RenderPass      =   SharedPtr<FERenderPass>;
    /// <summary>
    /// 渲染通道智能指针别名
    /// </summary>
    using   RenderPassPtr   =   SharedPtr<FERenderPass>;
}
