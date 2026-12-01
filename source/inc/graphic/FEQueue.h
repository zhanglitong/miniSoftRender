#pragma     once

#include    "FEPipeline.h"
#include    "FEFence.h"
#include    "FECmdBuffer.h"
#include    "FESemaphore.h"
#include    "FEFrame.h"

namespace   FE
{
    /// <summary>
    /// 命令队列抽象基类,负责提交命令缓冲
    /// </summary>
    class   FE_API  FEQueue :public RSObject
    {
    public:
        /// <summary>
        /// 队列创建参数
        /// </summary>
        struct  CreateInfo
        {};
        /// <summary>
        /// 提交参数
        /// </summary>
        struct  SubmitInfo
        {
            Frame       _frame;             ///< 待提交的帧数据
            uint        _mask   =   0;      ///< 提交阶段掩码
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEQueue(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源队列</param>
        FEQueue(const FEQueue& other)
            :RSObject(other)
        {}
        /// <summary>
        /// 提交命令
        /// </summary>
        /// <param name="cnt">提交数量</param>
        /// <param name="pInfo">提交参数数组</param>
        /// <returns>是否提交成功</returns>
        virtual bool    submit(uint cnt,const SubmitInfo* pInfo) =   0;
    };
    /// <summary>
    /// 队列创建参数别名
    /// </summary>
    using   QCreateInfo =   FEQueue::CreateInfo;
    /// <summary>
    /// 队列智能指针别名
    /// </summary>
    using   Queue       =   SharedPtr<FEQueue>;
    /// <summary>
    /// 队列智能指针别名
    /// </summary>
    using   QueuePtr    =   SharedPtr<FEQueue>;
}
