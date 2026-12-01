#pragma     once

#include    "RSObject.h"
#include    "FEGImageView.h"
#include    "FEFence.h"
#include    "FESemaphore.h"
#include    "FECmdBuffer.h"

namespace   FE
{
    class   FEDevice;
    using   Device  =   SharedPtr<FEDevice>;

    /// <summary>
    /// 单帧渲染数据,持有命令缓冲、同步对象与当前交换链图像索引
    /// </summary>
    class   FE_API  FEFrame :public FEObject
    {
    public:
        friend  class   FECmdBuffer;
        friend  class   FEQueue;
        friend  class   VKQueue;
        friend  class   VKSwapchain;
        friend  class   FEScene;
        friend  class   FEOffscreenSwapchain;
        friend  class   WGQueue;
        friend  class   WGSwapchain;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFrame(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源帧数据</param>
        FEFrame(const FEFrame& other)
            :FEObject(other)
        {}
        /// <summary>
        /// 等待并重置帧围栏,准备复用该帧
        /// </summary>
        inline  void    reset()
        {
            if (_fenceWait)
            {
                _fenceWait->wait(UINT64_MAX);
                _fenceWait->reset();
            }
        }
    public:
        CMDPtr      _cmd;                   ///< 命令缓冲
    protected:
        Fence       _fenceWait;             ///< 帧等待围栏
        Semaphore   _semRenderComplete;     ///< 渲染完成信号量
        Semaphore   _semPresentComplete;    ///< 呈现完成信号量
        GImgView    _imageViewer;           ///< 当前帧图像视图
        uint32_t    _imageIdx   =   MaxUint32;  ///< 当前交换链图像索引

    };


    using   Frame   =   SharedPtr<FEFrame>;
    using   Frames  =   std::vector<Frame>;
}
