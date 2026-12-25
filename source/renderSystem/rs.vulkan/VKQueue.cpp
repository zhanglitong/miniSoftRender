
#include    "VKQueue.h"
#include    "VKDevice.h"

namespace   FE
{
    VKQueue::~VKQueue()
    {
    }
    bool    VKQueue::submit(uint cnt,const FEQueue::SubmitInfo* pInfo)
    {
        if (!isValid() || cnt == 0 || pInfo == nullptr)
            return  false;
       
        VkCommandBuffer vkCmds[4]   =    {};
        uint            cmdCnt      =    pInfo ? 1:0;
        if (pInfo && pInfo->_frame->_cmd)
        {
            vkCmds[0]    =    (VkCommandBuffer)pInfo->_frame->_cmd->native();
        }
        VkFence         nativeFence =   (pInfo && pInfo->_frame && pInfo->_frame->_fenceWait) ? (VkFence)pInfo->_frame->_fenceWait->native() : nullptr;
        VkSemaphore     waitSem[4]  =   {};
        VkSemaphore     signSem[4]  =   {};
        VkPipelineStageFlags    waitStages[4]   =   {};
        uint64          waitValues[4]           =   {};
        uint64          signalValues[4]         =   {};
        /// 截图回读等旁路提交可能已等待过 acquire 信号量(FEFrame::_acquireConsumed),
        /// 二进制信号量不可重复等待,此时主渲染提交跳过该等待
        const   bool    acquireConsumed =   (pInfo && pInfo->_frame && pInfo->_frame->_acquireConsumed);
        uint            waitCnt     =  (pInfo && pInfo->_frame && pInfo->_frame->_semPresentComplete && !acquireConsumed) ? 1:0;
        uint            signCnt     =  (pInfo && pInfo->_frame && pInfo->_frame->_semRenderComplete)  ? 1:0;

        if(waitCnt != 0)
        {
            waitSem[0]      =   (VkSemaphore)pInfo->_frame->_semPresentComplete->native();
            waitStages[0]   =   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        }
        if(signCnt)
        {
            signSem[0]    =    (VkSemaphore)pInfo->_frame->_semRenderComplete->native();
        }

        auto&   vkDevice    =   (VKDevice&)_ctx.device();
        auto    device      =   vkDevice.logicalDevice();

        /// 渲染提交等待本帧上传批次:GPU 侧同步,CPU 不阻塞。
        /// 上传批次已先提交到图形队列,这里等待其 timeline 值即可保证
        /// copy 与布局切换先于任何采样发生。
        VKUploader* uploader    =   vkDevice.uploader();
        const uint64    uploadValue =   (uploader != nullptr) ? uploader->committed() : 0;
        const VkSemaphore uploadSem =   (uploader != nullptr) ? uploader->timeline() : VK_NULL_HANDLE;
        if (uploadValue != 0 && uploadSem != VK_NULL_HANDLE && waitCnt < 4)
        {
            waitSem[waitCnt]    =   uploadSem;
            waitStages[waitCnt] =   VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT;
            waitValues[waitCnt] =   uploadValue;
            ++waitCnt;
        }

        VkTimelineSemaphoreSubmitInfo   timelineInfo    =   {};
        timelineInfo.sType      =   VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
        if (uploadValue != 0 && uploadSem != VK_NULL_HANDLE)
        {
            /// 出现 timeline 信号量时必须提供与 wait/signal 数量一致的数值数组,
            /// 二进制信号量的数值会被忽略
            timelineInfo.waitSemaphoreValueCount    =   waitCnt;
            timelineInfo.pWaitSemaphoreValues       =   waitValues;
            timelineInfo.signalSemaphoreValueCount  =   signCnt;
            timelineInfo.pSignalSemaphoreValues     =   signCnt != 0 ? signalValues : nullptr;
        }

        VkSubmitInfo            submitInfo      =    {};
        submitInfo.sType                =    VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.pNext                =    (uploadValue != 0 && uploadSem != VK_NULL_HANDLE) ? &timelineInfo : nullptr;
        submitInfo.pWaitDstStageMask    =    waitStages;
        submitInfo.pCommandBuffers      =    vkCmds;
        submitInfo.commandBufferCount   =    cmdCnt;

        submitInfo.pWaitSemaphores      =    waitSem;
        submitInfo.waitSemaphoreCount   =    waitCnt;
        submitInfo.pSignalSemaphores    =    signSem;
        submitInfo.signalSemaphoreCount =    signCnt;

        VkResult    result;
        {
            /// 同一 VkQueue 的提交必须外部同步(工作线程也会提交上传批次)
            std::lock_guard<std::mutex> lock(vkDevice.submitMutex());
            result  =   vkQueueSubmit(_native, 1, &submitInfo, nativeFence);
        }
        if (result == VK_SUCCESS && nativeFence != nullptr)
        {
            vkWaitForFences(device, 1, &nativeFence, VK_TRUE, UINT64_MAX);
        }

        return  result == VK_SUCCESS;
    }
}
