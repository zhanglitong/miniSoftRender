#pragma     once

#include    "../../inc/graphic/FESwapchain.h"

namespace   FE
{
    /// <summary>
    /// 离屏交换链:无窗口/无头渲染时替代窗口交换链。
    /// 只持有一个颜色目标与一帧,acquireNextFrame 直接返回该帧,
    /// queuePresent 不做任何呈现,像素通过 FEDevice::readbackImage 回读。
    /// </summary>
    class   FEOffscreenSwapchain   :public FESwapchain
    {
    public:
        FEOffscreenSwapchain(FEContext& ctx)
            :FESwapchain(ctx)
        {}
        FEOffscreenSwapchain(const FEOffscreenSwapchain& other)
            :FESwapchain(other)
        {
            _color      =   other._color;
            _view       =   other._view;
            _frame      =   other._frame;
            _colorFormat=   other._colorFormat;
        }
        virtual ~FEOffscreenSwapchain()
        {}
    public:
        virtual Frame       acquireNextFrame(uint64 timeout)    override;
        virtual bool        create(const CreateInfo& info)      override;
        virtual bool        queuePresent(const PresentInfo& pInfo)    override;
        virtual FEFormat    colorFormat() const     override;
        virtual GImage      colorImage() const      override;
    protected:
        /// <summary>
        /// 离屏颜色目标(color attachment + transfer src + sampled)
        /// </summary>
        GImage      _color  =   nullptr;
        GImgView    _view   =   nullptr;
        Frame       _frame  =   nullptr;
        /// <summary>
        /// 颜色目标格式:由后端决定(Vulkan 为 sRGB,其余为 UNORM)
        /// </summary>
        FEFormat    _colorFormat    =   FMT_R8G8B8A8_UNORM;
    };
}
