#pragma     once

#include    "RSObject.h"
#include    "FEGImage.h"
#include    "FEGImageView.h"
#include    "FEFence.h"
#include    "FESemaphore.h"
#include    "FEQueue.h"
#include    "FEFrame.h"

namespace   FE
{
    /// <summary>
    /// 交换链抽象基类,管理窗口/离屏渲染的帧获取与呈现
    /// </summary>
    class   FE_API  FESwapchain :public RSObject
    {
    public:
        /// <summary>
        /// 交换链创建参数
        /// </summary>
        struct  CreateInfo
        {
            void*   _appInst            =   nullptr;    ///< 应用实例句柄
            void*   _window             =   nullptr;    ///< 窗口句柄
            uint    _width              =   0;          ///< 宽
            uint    _height             =   0;          ///< 高
            uint    _queueFamilyIndex   =   0;          ///< 呈现队列家族索引
        };
        /// <summary>
        /// 呈现参数
        /// </summary>
        struct  PresentInfo
        {
            Queue       _queue;         ///< 用于呈现的队列
            Frame       _frame;         ///< 待呈现的帧数据
        };
        CreateInfo  _cInfo;             ///< 交换链创建参数
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FESwapchain(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源交换链</param>
        FESwapchain(const FESwapchain& other)
            :RSObject(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual~FESwapchain()
        {
        }
        /// <summary>
        /// 获取交换链创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const auto&     cInfo() const
        {
            return  _cInfo;
        }
    public:
        /// <summary>
        /// 获取下一帧
        /// </summary>
        /// <param name="timeout">超时时间(纳秒)</param>
        /// <returns>帧数据,失败时为空</returns>
        virtual Frame       acquireNextFrame(uint64 timeout)    =   0;
        /// <summary>
        /// 创建交换链
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool        create(const CreateInfo& info)      =   0;
        /// <summary>
        /// 呈现当前帧
        /// </summary>
        /// <param name="pInfo">呈现参数</param>
        /// <returns>是否呈现成功</returns>
        virtual bool        queuePresent(const PresentInfo& pInfo)    =   0;
        /// <summary>
        /// 获取交换链颜色格式
        /// </summary>
        /// <returns>颜色格式</returns>
        virtual FEFormat    colorFormat() const     =   0;
        /// <summary>
        /// 离屏渲染目标:无头(离屏)交换链返回色附件图像,窗口交换链返回 nullptr
        /// </summary>
        /// <returns>颜色附件图像,窗口交换链返回空</returns>
        virtual GImage      colorImage() const      {   return  nullptr;    }
    };


    /// <summary>
    /// 交换链智能指针别名
    /// </summary>
    using   Swapchain =   SharedPtr<FESwapchain>;
}
