

#include    "VKCmdBuffer.h"
#include    <mutex>
#include    "VKDevice.h"
#include    "VKCmdPool.h"
#include    "VKGPUBuffer.h"
#include    "VKTexture.h"
#include    "VKQueue.h"
#include    "VKDebugUtils.h"

#define DEFAULT_FENCE_TIMEOUT 100000000000

namespace   FE
{
    VKCmdBuffer::~VKCmdBuffer()
    {
        if (_native != nullptr)
        {
            auto&   vkDevice    =   (VKDevice&)_ctx.device();
            auto    device      =   vkDevice.logicalDevice();
            std::lock_guard<std::mutex> lock(vkDevice.cmdPoolMutex());
            vkFreeCommandBuffers(device, (VkCommandPool)_cInfo._pool->native(), 1, &_native);
        }
    }
    FEResult    VKCmdBuffer::reset() 
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        else
            vkResetCommandBuffer(_native, 0);
        _boundPipeline  =   nullptr;
        _hasRenderRect  =   false;
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::begin(bool oneTimeSubmit) 
    {
        if (!isValid())
            return  FEResult::ER_FAILED;

        VkCommandBufferBeginInfo cmdBufInfo =   {};
        cmdBufInfo.sType    =   VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        cmdBufInfo.flags    =   oneTimeSubmit ? VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT : 0;

        auto    result  =   vkBeginCommandBuffer(_native, &cmdBufInfo);
        return  (result == VK_SUCCESS) ? FEResult::ER_SUCCESS : FEResult::ER_FAILED;
    }

    FEResult    VKCmdBuffer::beginDebugLabel(const char* name,const float4& color)
    {
        if (!isValid() || name == nullptr)
            return  FEResult::ER_FAILED;
        VKDebugUtils::cmdBeginLabel(_native, String(name), color);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::endDebugLabel()
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        VKDebugUtils::cmdEndLabel(_native);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::insertDebugMarker(const char* name,const float4& color)
    {
        if (!isValid() || name == nullptr)
            return  FEResult::ER_FAILED;
        VKDebugUtils::cmdInsertLabel(_native, String(name), color);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::setViewport(uint first,uint cnt,const Viewport* vps) 
    {
        if (!isValid() || cnt == 0 || vps == nullptr || cnt > 8)
            return  FEResult::ER_FAILED;
        if (!hasDynamic(VIEWPORT))
            return  FEResult::ER_FAILED;

        VkViewport  viewports[8]    =   {};
        VkViewport  viewport{};

        #ifdef  INVERT_VIEWPORT
            for (uint i = first; i < first + cnt; ++i)
            {
                viewports[i].x          =   vps[i].x;
                viewports[i].y          =   vps[i].height - vps[i].y;
                viewports[i].width      =   vps[i].width;
                viewports[i].height     =   -vps[i].height;
                viewports[i].minDepth   =   vps[i].minDepth;
                viewports[i].maxDepth   =   vps[i].maxDepth;
            }
        #else
            for (uint i = first; i < first + cnt; ++i)
            {
                viewports[i].x          =   vps[i].x;
                viewports[i].y          =   vps[i].y;
                viewports[i].width      =   vps[i].width;
                viewports[i].height     =   vps[i].height;
                viewports[i].minDepth   =   vps[i].minDepth;
                viewports[i].maxDepth   =   vps[i].maxDepth;
            }
        #endif
        vkCmdSetViewport(_native, first, cnt, viewports);

        return  FEResult::ER_SUCCESS;

    }
    FEResult    VKCmdBuffer::setScissor(uint first,uint cnt,const RectU32* rects) 
    {
        if (!isValid() || cnt == 0 || rects == nullptr || cnt > 8)
            return  FEResult::ER_FAILED;
        if (!hasDynamic(SCISSOR))
            return  FEResult::ER_FAILED;

        VkRect2D  scissor[8]    =   {};
        for (uint i = first; i < first + cnt; ++i)
        {
            scissor[i].offset.x          =   rects[i].left();
            scissor[i].offset.y          =   rects[i].top();
            scissor[i].extent.width      =   rects[i].width();
            scissor[i].extent.height     =   rects[i].height();
        }
        vkCmdSetScissor(_native, first, cnt, scissor);

        return  FEResult::ER_SUCCESS;
    }
    FEResult    VKCmdBuffer::setLineWidth(float width) 
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        if (!hasDynamic(LINE_WIDTH))
            return  FEResult::ER_FAILED;
        vkCmdSetLineWidth(_native,width);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::setDepthTest(bool bEnabled)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        if (!hasDynamic(DEPTH_TEST_ENABLE))
            return  FEResult::ER_FAILED;
        vkCmdSetDepthTestEnable(_native,bEnabled ? VK_TRUE : VK_FALSE);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::setDepthWrite(bool bEnabled)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        if (!hasDynamic(DEPTH_WRITE_ENABLE))
            return  FEResult::ER_FAILED;
        vkCmdSetDepthWriteEnable(_native,bEnabled ? VK_TRUE : VK_FALSE);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::setDepthCompare(int compare)
    {
        if (!isValid() || compare < 0 || compare > 7)
            return  FEResult::ER_FAILED;
        if (!hasDynamic(DEPTH_COMPARE_OP))
            return  FEResult::ER_FAILED;
        vkCmdSetDepthCompareOp(_native,VkCompareOp(compare));
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::setDepthBias(bool bEnabled,float constant,float slope,float clamp)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        if (!hasDynamic(DEPTH_BIAS) || !hasDynamic(DEPTH_BIAS_ENABLE))
            return  FEResult::ER_FAILED;
        vkCmdSetDepthBiasEnable(_native,bEnabled ? VK_TRUE : VK_FALSE);
        vkCmdSetDepthBias(_native,constant,clamp,slope);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::setDepthBounds(bool bEnabled,float minDepth,float maxDepth)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        if (!hasDynamic(DEPTH_BOUNDS) || !hasDynamic(DEPTH_BOUNDS_TEST_ENABLE))
            return  FEResult::ER_FAILED;
        vkCmdSetDepthBoundsTestEnable(_native,bEnabled ? VK_TRUE : VK_FALSE);
        vkCmdSetDepthBounds(_native,minDepth,maxDepth);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::setStencil(const FEStencilState& state)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        if (!hasDynamic(STENCIL_COMPARE_MASK) || !hasDynamic(STENCIL_WRITE_MASK) || !hasDynamic(STENCIL_REFERENCE))
            return  FEResult::ER_FAILED;
        /// 模板运算与比较函数是管线静态状态,这里只下发三个动态量
        vkCmdSetStencilCompareMask(_native,VK_STENCIL_FACE_FRONT_AND_BACK,state._readMask);
        vkCmdSetStencilWriteMask(_native,VK_STENCIL_FACE_FRONT_AND_BACK,state._writeMask);
        vkCmdSetStencilReference(_native,VK_STENCIL_FACE_FRONT_AND_BACK,state._reference);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::setBlendConstants(const float4& constants)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        if (!hasDynamic(BLEND_CONSTANTS))
            return  FEResult::ER_FAILED;
        const   float   values[4]   =   {constants[0],constants[1],constants[2],constants[3]};
        vkCmdSetBlendConstants(_native,values);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::setFrontFace(int face)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        if (!hasDynamic(FRONT_FACE))
            return  FEResult::ER_FAILED;
        vkCmdSetFrontFace(_native,(face == FEFF_CLOCKWISE)
                                ? VK_FRONT_FACE_CLOCKWISE
                                : VK_FRONT_FACE_COUNTER_CLOCKWISE);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::setFillMode(int mode)
    {
        if (!isValid() || !hasDynamic(POLYGON_MODE))
            return  FEResult::ER_FAILED;
        /// extended dynamic state3 入口需要运行时获取函数地址,避免链接依赖
        static  PFN_vkCmdSetPolygonModeEXT   fnSetMode   =   nullptr;
        if (fnSetMode == nullptr)
        {
            auto&   vkDevice    =   (VKDevice&)_ctx.device();
            fnSetMode   =   (PFN_vkCmdSetPolygonModeEXT)vkGetDeviceProcAddr(vkDevice.logicalDevice(),"vkCmdSetPolygonModeEXT");
        }
        if (fnSetMode == nullptr)
            return  FEResult::ER_FAILED;
        VkPolygonMode   polygonMode =   VK_POLYGON_MODE_FILL;
        switch (mode)
        {
        case FEFM_LINE:
            polygonMode =   VK_POLYGON_MODE_LINE;
            break;
        case FEFM_POINT:
            polygonMode =   VK_POLYGON_MODE_POINT;
            break;
        default:
            break;
        }
        fnSetMode(_native,polygonMode);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::beginRenderPass(BeginInfo& info)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;

        VkClearValue    clearValues[2]  =   {};
      

        clearValues[0].color        = { info._clearColor[0],info._clearColor[1],info._clearColor[2],info._clearColor[3]};
        clearValues[1].depthStencil = { info._clearDepth, info._clearStencil };

        VkRenderPassBeginInfo renderPassBeginInfo{};
        renderPassBeginInfo.sType                       =   VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        renderPassBeginInfo.pNext                       =   nullptr;
        renderPassBeginInfo.renderPass                  =   (info._renderPass != nullptr) ? (VkRenderPass)(info._renderPass->native()) : nullptr;
        renderPassBeginInfo.renderArea.offset.x         =   info._rect.left();
        renderPassBeginInfo.renderArea.offset.y         =   info._rect.top();
        renderPassBeginInfo.renderArea.extent.width     =   info._rect.width();
        renderPassBeginInfo.renderArea.extent.height    =   info._rect.height();
        renderPassBeginInfo.clearValueCount             =   2;
        renderPassBeginInfo.pClearValues                =   clearValues;
        renderPassBeginInfo.framebuffer                 =   (info._frameBuffer != nullptr) ? (VkFramebuffer)(info._frameBuffer->native()) : nullptr;;

        /// vkCmdBeginRenderPass(_native, &renderPassBeginInfo,VK_SUBPASS_CONTENTS_INLINE);

        return  FEResult::ER_SUCCESS;

    }

    FEResult    VKCmdBuffer::setCullMode(CullMode mode)
    {
        if (!isValid() || !hasDynamic(CULL_MODE))
            return  FEResult::ER_FAILED;
        switch (mode)
        {
        case CullMode::CM_NULL:
            vkCmdSetCullMode(_native,VK_CULL_MODE_NONE);
            break;
        case CullMode::CM_FRONT:
            vkCmdSetCullMode(_native,VK_CULL_MODE_FRONT_BIT);
            break;
        case CullMode::CM_BACK:
            vkCmdSetCullMode(_native,VK_CULL_MODE_BACK_BIT);
            break;
        case CullMode::CM_FRONT_AND_BACK:
            vkCmdSetCullMode(_native,VK_CULL_MODE_FRONT_AND_BACK);
            break;
        default:
            break;
        }
        return  FEResult::ER_SUCCESS;
    }
    
    FEResult    VKCmdBuffer::beginRender(const RenderInfo& rs)
    {
        _renderRect     =   rs._rect;
        _hasRenderRect  =   true;
        constexpr   size_t  nMax    =   32;
        RectU32     rect            =   rs._rect;
        VkImageView cViews[nMax]    =   {};
        VkImageView rViews[nMax]    =   {};
        size_t      nCnt            =   (std::min<size_t>)(nMax,rs._colors.size());

        const bool  skipColor       =   rs._colorCount == 0 || rs._colors.empty();
        const bool  skipDepth       =   rs._depth == nullptr;

        for (size_t i = 0; i < nCnt; i++)
        {
            cViews[i]   =   (VkImageView)rs._colors[i]->native();
            if (i < rs._resolveColors.size() && rs._resolveColors[i])
                rViews[i]   =   (VkImageView)rs._resolveColors[i]->native();
        }
        VkImageView dView       =   skipDepth ? nullptr : (VkImageView)rs._depth->native();

        /// 无 color attachment 时跳过 color 相关 barrier
        if (!skipColor)
        {
            for (size_t i = 0; i < nCnt; i++)
            {
                auto    colorImage =   rs._colors[i]->cInfo()._image;
                if (colorImage && colorImage->cInfo()._layout != IL_COLOR_ATTACHMENT_OPTIMAL)
                {
                    auto    cImage  =   (VkImage)(colorImage->native());
                    /// 覆盖图像完整的 mip/层范围:反射探针把 cubemap 的某一面
                    /// 作为 color attachment,若只切 layer 0 会导致其余面布局不一致
                    const auto& ci  =   colorImage->cInfo();
                    insertImageMemoryBarrier(
                        _native,
                        cImage,
                        0,
                        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                        system2Native(colorImage->cInfo()._layout),
                        system2Native(IL_COLOR_ATTACHMENT_OPTIMAL),
                        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                        VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, 0,
                                                 ci._mips > 0 ? ci._mips : 1, 0,
                                                 ci._layer > 0 ? ci._layer : 1 });
                    colorImage->setLayout(IL_COLOR_ATTACHMENT_OPTIMAL);
                }
                /// 多采样解析目标同样需要转入 COLOR_ATTACHMENT_OPTIMAL
                if (rViews[i])
                {
                    auto    resolveImage =  rs._resolveColors[i]->cInfo()._image;
                    if (resolveImage && resolveImage->cInfo()._layout != IL_COLOR_ATTACHMENT_OPTIMAL)
                    {
                        auto    cImage  =   (VkImage)(resolveImage->native());
                        insertImageMemoryBarrier(
                            _native,
                            cImage,
                            0,
                            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                            system2Native(resolveImage->cInfo()._layout),
                            system2Native(IL_COLOR_ATTACHMENT_OPTIMAL),
                            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                            VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 });
                        resolveImage->setLayout(IL_COLOR_ATTACHMENT_OPTIMAL);
                    }
                }
            }
        }
        
        if (!skipDepth && rs._depth)
        {
            auto    depthImage  =   rs._depth->cInfo()._image;
            if (depthImage &&  depthImage->cInfo()._layout != IL_DEPTH_STENCIL_ATTACHMENT_OPTIMAL)
            {
                auto    dImage  =   (VkImage)(depthImage->native());
                const auto& ci  =   depthImage->cInfo();
                insertImageMemoryBarrier(
                    _native,
                    dImage,
                    0,
                    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                    system2Native(ci._layout),
                    system2Native(IL_DEPTH_STENCIL_ATTACHMENT_OPTIMAL),
                    VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                    VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                    VkImageSubresourceRange{ VkImageAspectFlags((ci._format == FMT_D32_S8_UNORM)
                                                 ? (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)
                                                 : VK_IMAGE_ASPECT_DEPTH_BIT),
                                             0,
                                             ci._mips > 0 ? ci._mips : 1, 0,
                                             ci._layer > 0 ? ci._layer : 1 });
                depthImage->setLayout(IL_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            }
        }

        VkRenderingAttachmentInfoKHR cAttachments[nMax] =   {};
        for (size_t i = 0; i < nCnt; i++)
        {
            cAttachments[i].sType               =   VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR;
            cAttachments[i].imageView           =   cViews[i];
            cAttachments[i].imageLayout         =   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            cAttachments[i].loadOp              =   rs._loadColor ? VK_ATTACHMENT_LOAD_OP_LOAD
                                                              : VK_ATTACHMENT_LOAD_OP_CLEAR;
            cAttachments[i].storeOp             =   VK_ATTACHMENT_STORE_OP_STORE;
            cAttachments[i].clearValue.color    =   
            {
                rs._clearColor.r,
                rs._clearColor.g,
                rs._clearColor.b,
                rs._clearColor.a
            };
            /// 多采样解析:渲染结束时把 MSAA attachment 平均解析到单采样目标
            if (rViews[i])
            {
                cAttachments[i].resolveMode         =   VK_RESOLVE_MODE_AVERAGE_BIT;
                cAttachments[i].resolveImageView    =   rViews[i];
                cAttachments[i].resolveImageLayout  =   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            }
        }
			
        VkRenderingAttachmentInfoKHR dsAttachment   =   {};
        if (!skipDepth)
        {
            dsAttachment.sType                      =   VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR;
            dsAttachment.imageView                  =   dView;
            dsAttachment.imageLayout                =   VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            dsAttachment.loadOp                     =   rs._loadDepth ? VK_ATTACHMENT_LOAD_OP_LOAD
                                                                      : VK_ATTACHMENT_LOAD_OP_CLEAR;
            dsAttachment.storeOp                    =   VK_ATTACHMENT_STORE_OP_STORE;
            dsAttachment.clearValue.depthStencil    =   {1.0f,  0};
        }

        VkRenderingInfoKHR  rInfo   =   {};
        {
            rInfo.sType                 =   VK_STRUCTURE_TYPE_RENDERING_INFO_KHR;
            rInfo.renderArea            =   {(int)rect.left(), (int)rect.top(), rect.width(), rect.height() };
            rInfo.layerCount            =   1;
            rInfo.colorAttachmentCount  =   skipColor ? 0 : (uint32_t)nCnt;
            rInfo.pColorAttachments     =   skipColor ? nullptr : cAttachments;
            rInfo.pDepthAttachment      =   skipDepth ? nullptr : &dsAttachment;
            rInfo.pStencilAttachment    =   (skipDepth || rs._stencilFormat == FMT_NONE)
                                            ? nullptr : &dsAttachment;
        };

        vkCmdBeginRendering(_native, &rInfo);

        return  FEResult::ER_SUCCESS;   
    }

    FEResult    VKCmdBuffer::endRender(const RenderInfo& rs)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        else
            vkCmdEndRendering(_native);

        if (rs._colorCount == 0 || rs._colors.empty())
        {
            /// 深度-only 趟(阴影/深度预趟):深度图若需被采样,
            /// 结束后必须转入 SHADER_READ_ONLY,否则后续趟采样布局非法
            if (rs._depth != nullptr)
            {
                auto    depthImage  =   rs._depth->cInfo()._image;
                if (depthImage != nullptr
                    &&  depthImage->cInfo()._usage.hasFlag(USAGE_SAMPLED)
                    &&  depthImage->cInfo()._layout != IL_SHADER_READ_ONLY_OPTIMAL)
                {
                    auto    dImage  =   (VkImage)(depthImage->native());
                    const auto& ci  =   depthImage->cInfo();
                    /// 与 beginRender 的深度 barrier 保持同一 aspect 掩码:
                    /// D32S8 同时含深度/模板,只转深度会让模板切面布局失配
                    const   VkImageAspectFlags  depthAspect =   (ci._format == FMT_D32_S8_UNORM)
                                                            ?   (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)
                                                            :   VK_IMAGE_ASPECT_DEPTH_BIT;
                    insertImageMemoryBarrier(
                        _native,
                        dImage,
                        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                        VK_ACCESS_SHADER_READ_BIT,
                        system2Native(ci._layout),
                        system2Native(IL_SHADER_READ_ONLY_OPTIMAL),
                        VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                        VkImageSubresourceRange{ depthAspect, 0,
                                                 ci._mips > 0 ? ci._mips : 1, 0,
                                                 ci._layer > 0 ? ci._layer : 1 });
                    depthImage->setLayout(IL_SHADER_READ_ONLY_OPTIMAL);
                }
            }
            return  FEResult::ER_SUCCESS;
        }

        /// 布局转换
        constexpr   size_t  nMax    =   32;
        size_t      nCnt            =   (std::min<size_t>)(nMax,rs._colors.size());

        for (size_t i = 0; i < nCnt; i++)
        {
            /// 有解析目标时,呈现/采样的对象是解析后的单采样图像
            const bool  hasResolve  =   (i < rs._resolveColors.size() && rs._resolveColors[i]);
            auto        colorImage  =   hasResolve ? rs._resolveColors[i]->cInfo()._image
                                                   : rs._colors[i]->cInfo()._image;
            /// 离屏渲染目标(color attachment + sampled,如 transmission 场景纹理)
            /// 渲染结束后转入 SHADER_READ_ONLY 供后续趟采样;
            /// swapchain 图像(包装 cInfo 无 COLOR_ATTACHMENT 标志)转 PRESENT
            const bool  sampled =   colorImage
                                    && colorImage->cInfo()._usage.hasFlag(USAGE_SAMPLED)
                                    && colorImage->cInfo()._usage.hasFlag(USAGE_COLOR_ATTACHMENT);
            const auto  dstLayout   =   sampled ? IL_SHADER_READ_ONLY_OPTIMAL : IL_PRESENT_SRC;
            if (colorImage && colorImage->cInfo()._layout != dstLayout)
            {
                auto    cImage  =   (VkImage)(colorImage->native());
                const auto& ci  =   colorImage->cInfo();
                insertImageMemoryBarrier(
                    _native,
                    cImage,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    sampled ? VK_ACCESS_SHADER_READ_BIT : VK_ACCESS_MEMORY_READ_BIT,
                    system2Native(colorImage->cInfo()._layout),
                    system2Native(dstLayout),
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    sampled ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
                            : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, 0,
                                             ci._mips > 0 ? ci._mips : 1, 0,
                                             ci._layer > 0 ? ci._layer : 1 });
                colorImage->setLayout(dstLayout);
            }
        }
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::endRenderPass()
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        else
            vkCmdEndRenderPass(_native);
        return  FEResult::ER_SUCCESS;
    }
    bool    VKCmdBuffer::hasDynamic(DynamicState state) const
    {
        return  _boundPipeline != nullptr && _boundPipeline->supportsDynamic(state);
    }
    void    VKCmdBuffer::applyRenderRect()
    {
        if (_boundPipeline == nullptr || !_hasRenderRect)
            return;
        if (_boundPipeline->supportsDynamic(VIEWPORT))
        {
            VkViewport  vp  =   {};
            vp.x        =   float(_renderRect.left());
            #ifdef  INVERT_VIEWPORT
            /// Vulkan 视口原点在左下,与 setViewport 保持一致的负高度翻转;
            /// 否则自动下发视口的管线(如倾斜摄影)画面上下颠倒
            vp.y        =   float(_renderRect.top() + _renderRect.height());
            vp.height   =   -float(_renderRect.height());
            #else
            vp.y        =   float(_renderRect.top());
            vp.height   =   float(_renderRect.height());
            #endif
            vp.width    =   float(_renderRect.width());
            vp.minDepth =   0.0f;
            vp.maxDepth =   1.0f;
            vkCmdSetViewport(_native,0,1,&vp);
        }
        if (_boundPipeline->supportsDynamic(SCISSOR))
        {
            VkRect2D    sc      =   {};
            sc.offset.x         =   int32_t(_renderRect.left());
            sc.offset.y         =   int32_t(_renderRect.top());
            sc.extent.width     =   _renderRect.width();
            sc.extent.height    =   _renderRect.height();
            vkCmdSetScissor(_native,0,1,&sc);
        }
    }
    FEResult    VKCmdBuffer::bindPipeline(Pipeline pl) 
    {
        if (!isValid() || pl == nullptr || pl->native() == nullptr)
            return  FEResult::ER_FAILED;
        switch(pl->type())
        {
        case PL_GRAPIC:
            vkCmdBindPipeline(_native, VK_PIPELINE_BIND_POINT_GRAPHICS,         (VkPipeline)pl->native());
            _boundPipeline  =   pl;
            applyRenderRect();
            break;
        case PL_COMPUTE:
            vkCmdBindPipeline(_native, VK_PIPELINE_BIND_POINT_COMPUTE,          (VkPipeline)pl->native());
            _boundPipeline  =   nullptr;
            break;
        case PL_RAY_TRACING:
            vkCmdBindPipeline(_native, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR,  (VkPipeline)pl->native());
            _boundPipeline  =   nullptr;
            break;
        default:
            return  FEResult::ER_FAILED;
        }

        return  FEResult::ER_SUCCESS;
    }
    FEResult    VKCmdBuffer::bindDescriptors(const DSetBind& info) 
    {
        using   VkDescriptorSets    =   std::vector<VkDescriptorSet>;
        if (!isValid() || info.dSets.empty())
            return  FEResult::ER_FAILED;

        VkDescriptorSets    dynamicDset;
        VkDescriptorSet     dSets[8]    =   {};
        VkDescriptorSet*    pDsets      =   dSets;
        uint                dSetCount   =   (uint)info.dSets.size();
        if (info.dSets.size() > 8)
        {
            dynamicDset.resize(info.dSets.size());
            for (uint i = info.firstSet; i < info.firstSet + dSetCount; ++i)
            {
                dynamicDset[i]  =   (VkDescriptorSet)info.dSets[i]->native();
            }
            pDsets  =   dynamicDset.data();
        }
        else
        {
            for (uint i = 0; i < dSetCount; ++i)
            {
                dSets[i]        =   (VkDescriptorSet)info.dSets[i]->native();
            }
        }
       
        vkCmdBindDescriptorSets(      _native
                                    , system2Native(info.plBindPoint)
                                    , (VkPipelineLayout)info.plLayout 
                                    , info.firstSet
                                    , dSetCount
                                    , pDsets
                                    , info.offsetCount
                                    , info.offsets);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::bindVBO(uint first,uint cnt,const VBOs& vbos,const uint64s& offsets)
    {
        using   VkBuffers   =   std::vector<VkBuffer>;

        if (!isValid() || cnt == 0 || vbos.empty())
            return  FEResult::ER_FAILED;
        VkBuffer        buffers[16] =   {};
        VkDeviceSize    offset[16]  =   {};

        for (uint i = 0; i < vbos.size(); ++i)
        {
            buffers[i]  =   (VkBuffer)vbos[i]->native();
            offset[i]   =   offsets.empty() ? 0: offsets[i];
        }
        vkCmdBindVertexBuffers(_native,first,cnt,buffers,offset);

        return  FEResult::ER_SUCCESS;  
    }

    FEResult    VKCmdBuffer::bindVBO(uint first,const VBO& vbo,uint64  offset)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        VkBuffer        buffers[1]  =   {(VkBuffer)vbo->native()};
        VkDeviceSize    offsets[1]  =   {offset};
        vkCmdBindVertexBuffers(_native,first,1,buffers,offsets);

        return  FEResult::ER_SUCCESS;  
    }

    FEResult    VKCmdBuffer::bindIBO(IBO ibo,uint64 offset,FEIndexType type)
    {
       
        if (!isValid() || ibo == nullptr && ibo->native() != nullptr)
            return  FEResult::ER_FAILED;
        VkBuffer        buffer      =   (VkBuffer)ibo->native();
        VkDeviceSize    vkOffset    =   offset;
        
        vkCmdBindIndexBuffer(_native,buffer,vkOffset,system2Native(type));

        return  FEResult::ER_SUCCESS;  
    }

    bool        VKCmdBuffer::create(const FECmdBuffer::CreateInfo& cInf) 
    {
        if (isValid())
            return    true;
        _cInfo              =   cInf;
        auto&   vkDevice    =   (VKDevice&)_ctx.device();
        auto    device      =   vkDevice.logicalDevice();

        VkCommandBufferAllocateInfo cmdInfo {};
        cmdInfo.sType               =    VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cmdInfo.commandPool         =    (VkCommandPool)cInf._pool->native();
        cmdInfo.level               =    VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cmdInfo.commandBufferCount  =    1;
        {
            /// 同一 VkCommandPool 的分配必须串行(加载线程也在创建命令缓冲)
            auto&   vkDev   =   (VKDevice&)_ctx.device();
            std::lock_guard<std::mutex> lock(vkDev.cmdPoolMutex());
            VK_CHECK_RESULT(vkAllocateCommandBuffers(device, &cmdInfo, &_native));
        }
        return    _native != nullptr;
    }
    FEResult    VKCmdBuffer::pushConstants   (FEPipeline* pl,uint32_t shaderBits,uint32_t offset,uint32_t size,const void* data)
    {
        vkCmdPushConstants(_native,(VkPipelineLayout)pl->nativeLayout(),shaderBits,offset,size,data);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::pushTexture(FEPipeline* pl,uint16_t set,uint16_t binding,TexPtr ptr)
    {
        if (_native == nullptr || pl == nullptr || ptr == nullptr)
            return  FEResult::ER_FAILED;
        VKDevice&   vkDevice    =   (VKDevice&)_ctx.device();
        if (!vkDevice.pushDescriptorSupported() || pl->nativeLayout() == nullptr)
            return  FEResult::ER_FAILED;
        VKTexture*  texture =   dynamic_cast<VKTexture*>(ptr.get());
        if (texture == nullptr || texture->sampler() == nullptr)
            return  FEResult::ER_FAILED;

        VkDescriptorImageInfo   imageInfo   =   {};
        imageInfo.sampler       =   texture->sampler();
        imageInfo.imageView     =   (VkImageView)texture->native();
        imageInfo.imageLayout   =   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        VkWriteDescriptorSet    wds =   {};
        wds.sType           =   VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        wds.dstBinding      =   binding;
        wds.descriptorCount =   1;
        wds.descriptorType  =   VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        wds.pImageInfo      =   &imageInfo;

        vkDevice.pushDescriptorCmd()(_native
                                 ,VK_PIPELINE_BIND_POINT_GRAPHICS
                                 ,(VkPipelineLayout)pl->nativeLayout()
                                 ,set,1,&wds);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::pushBuffer(FEPipeline* pl,uint16_t set,uint16_t binding,BufferPtr ptr)
    {
        if (_native == nullptr || pl == nullptr || ptr == nullptr)
            return  FEResult::ER_FAILED;
        VKDevice&   vkDevice    =   (VKDevice&)_ctx.device();
        if (!vkDevice.pushDescriptorSupported() || pl->nativeLayout() == nullptr)
            return  FEResult::ER_FAILED;
        FEGPUBuffer*    buffer  =   dynamic_cast<FEGPUBuffer*>(ptr.get());
        if (buffer == nullptr)
            return  FEResult::ER_FAILED;

        VkDescriptorBufferInfo  bufferInfo  =   {};
        bufferInfo.buffer   =   (VkBuffer)buffer->native();
        bufferInfo.offset   =   0;
        bufferInfo.range    =   ~0ULL;

        VkWriteDescriptorSet    wds =   {};
        wds.sType           =   VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        wds.dstBinding      =   binding;
        wds.descriptorCount =   1;
        wds.descriptorType  =   VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        wds.pBufferInfo     =   &bufferInfo;

        vkDevice.pushDescriptorCmd()(_native
                                 ,VK_PIPELINE_BIND_POINT_GRAPHICS
                                 ,(VkPipelineLayout)pl->nativeLayout()
                                 ,set,1,&wds);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::pushDescriptor(FEPipeline* pl,uint16_t set,uint16_t binding,DSet ptr)
    {
        if (ptr == nullptr)
            return  FEResult::ER_FAILED;
        /// 兼容入口:直接转发绑定表,避免 push 路径依赖描述符集对象
        return  pushBindings(pl,set,binding,ptr->cInfo()._binds);
    }

    FEResult    VKCmdBuffer::pushBindings(FEPipeline* pl,uint16_t set,uint16_t binding,const Bindings& binds)
    {
        if (_native == nullptr || pl == nullptr)
            return  FEResult::ER_FAILED;
        VKDevice&   vkDevice    =   (VKDevice&)_ctx.device();
        if (!vkDevice.pushDescriptorSupported() || pl->nativeLayout() == nullptr)
            return  FEResult::ER_FAILED;

        /// 一次性把整个 set(或指定 binding)推送:描述符不落池,绘制前直接可见。
        /// 仅支持单元素绑定(数组绑定需按 dstArrayElement 分次推送,当前引擎未使用)。
        /// 分两步:先收集全部 image/buffer 描述符,再生成 write,
        /// 避免 vector 扩容导致 pImageInfo/pBufferInfo 悬垂。
        struct  PushEntry
        {
            uint32_t            binding =   0;
            VkDescriptorType    type    =   VK_DESCRIPTOR_TYPE_MAX_ENUM;
            size_t              start   =   0;
            uint32_t            count   =   0;
            bool                image   =   true;
        };
        std::vector<VkDescriptorImageInfo>  images;
        std::vector<VkDescriptorBufferInfo> buffers;
        std::vector<PushEntry>              entries;
        for (auto& bind : binds)
        {
            if (binding != 0xFFFF && binding != bind._binding)
                continue;
            if (bind._objects.empty())
                continue;
            switch (bind._type)
            {
            case DT_UNIFORM_BUFFER:
            case DT_STORAGE_BUFFER:
            case DT_STORAGE_BUFFER_READ:
                {
                    const size_t    start   =   buffers.size();
                    for (size_t i = 0; i < bind._objects.size(); ++i)
                    {
                        FEGPUBuffer*    buffer  =   dynamic_cast<FEGPUBuffer*>(const_cast<FEObject*>(bind._objects[i].get()));
                        if (buffer == nullptr)
                            continue;
                        VkDescriptorBufferInfo  info    =   {};
                        info.buffer =   (VkBuffer)buffer->native();
                        info.offset =   (i < bind._offsets.size()) ? bind._offsets[i] : 0;
                        info.range  =   (i < bind._ranges.size())  ? bind._ranges[i]  : ~0ULL;
                        buffers.push_back(info);
                    }
                    if (buffers.size() == start)
                        continue;
                    PushEntry   entry;
                    entry.binding   =   bind._binding;
                    entry.type      =   bind._type == DT_UNIFORM_BUFFER
                                        ?   VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                        :   VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                    entry.start     =   start;
                    entry.count     =   uint32_t(buffers.size() - start);
                    entry.image     =   false;
                    entries.push_back(entry);
                }
                break;
            case DT_COMBINED_IMAGE_SAMPLER:
            case DT_SAMPLED_IMAGE:
            case DT_SAMPLER:
                {
                    const size_t    start   =   images.size();
                    for (size_t i = 0; i < bind._objects.size(); ++i)
                    {
                        VKTexture*  texture =   dynamic_cast<VKTexture*>(const_cast<FEObject*>(bind._objects[i].get()));
                        if (texture == nullptr || texture->sampler() == nullptr)
                            continue;
                        VkDescriptorImageInfo   info    =   {};
                        info.sampler    =   bind._type == DT_SAMPLED_IMAGE ? nullptr : texture->sampler();
                        info.imageView  =   bind._type == DT_SAMPLER ? nullptr : (VkImageView)texture->native();
                        info.imageLayout=   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                        images.push_back(info);
                    }
                    if (images.size() == start)
                        continue;
                    PushEntry   entry;
                    entry.binding   =   bind._binding;
                    entry.type      =   bind._type == DT_COMBINED_IMAGE_SAMPLER
                                        ?   VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER
                                        :   (bind._type == DT_SAMPLED_IMAGE
                                            ?   VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                            :   VK_DESCRIPTOR_TYPE_SAMPLER);
                    entry.start     =   start;
                    entry.count     =   uint32_t(images.size() - start);
                    entries.push_back(entry);
                }
                break;
            default:
                break;
            }
        }
        if (entries.empty())
            return  FEResult::ER_FAILED;

        std::vector<VkWriteDescriptorSet>   wdss;
        wdss.reserve(entries.size());
        for (auto& entry : entries)
        {
            VkWriteDescriptorSet    wds =   {};
            wds.sType           =   VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            wds.dstBinding      =   entry.binding;
            wds.descriptorCount =   entry.count;
            wds.descriptorType  =   entry.type;
            if (entry.image)
                wds.pImageInfo  =   images.data() + entry.start;
            else
                wds.pBufferInfo =   buffers.data() + entry.start;
            wdss.push_back(wds);
        }

        vkDevice.pushDescriptorCmd()(_native
                                 ,VK_PIPELINE_BIND_POINT_GRAPHICS
                                 ,(VkPipelineLayout)pl->nativeLayout()
                                 ,set,uint32_t(wdss.size()),wdss.data());
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::copyBuffer(GPUBuffer srcBuf,GPUBuffer dstBuf,uint64 length,uint64 srcOff,uint64 dstOff) 
    {
        if (   !isValid() 
            || srcBuf  == nullptr 
            || dstBuf  == nullptr 
            || length  == 0)
            return  FEResult::ER_FAILED;

        VKGPUBuffer* pDst   =   dynamic_cast<VKGPUBuffer*>(dstBuf.get());
        if (pDst == nullptr)
            return  FEResult::ER_FAILED;
        
        VkBufferCopy    copy;
        copy.dstOffset  =   dstOff;
        copy.srcOffset  =   srcOff;
        copy.size       =   length;
        vkCmdCopyBuffer(_native,(VkBuffer)srcBuf->native(),(VkBuffer)dstBuf->native(),1,&copy);

        VkBufferMemoryBarrier barrier = {};
        barrier.sType           =   VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        barrier.srcAccessMask   =   VK_ACCESS_TRANSFER_WRITE_BIT;   /// 等待写入完成
        barrier.dstAccessMask   =   VK_ACCESS_TRANSFER_READ_BIT;    /// 允许后续读取
        barrier.buffer          =   (VkBuffer)dstBuf->native();
        barrier.offset          =   dstOff;
        barrier.size            =   length;
        ///
        /// 注意：如果是在同一个Queue家族，src/dstQueueFamilyIndex 设为 VK_QUEUE_FAMILY_IGNORED
        /// 避免没有拷贝完，就被读取使用
        vkCmdPipelineBarrier(_native,
            VK_PIPELINE_STAGE_TRANSFER_BIT,   // 源阶段：传输写入
            VK_PIPELINE_STAGE_TRANSFER_BIT,   // 目标阶段：传输读取
            0,
            0, 
            nullptr,
            1, 
            &barrier,
            0, 
            nullptr);

        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::copyBuffer(GPUBuffer srcBuf,GPUBuffer dstBuf,const BufferCopys& ranges)
    {
        if (   !isValid() 
            || srcBuf  == nullptr 
            || dstBuf  == nullptr )
            return  FEResult::ER_FAILED;

        VkBufferCopy    copy;
        copy.dstOffset  =   0;
        copy.srcOffset  =   0;
        copy.size       =   (std::min)(srcBuf->cInfo()._length,dstBuf->cInfo()._length);

        if (ranges.empty())
            vkCmdCopyBuffer(_native,(VkBuffer)srcBuf->native(),(VkBuffer)dstBuf->native(),1,&copy);
        else
            vkCmdCopyBuffer(_native,(VkBuffer)srcBuf->native(),(VkBuffer)dstBuf->native(),(uint32)ranges.size(),(VkBufferCopy*)ranges.data());

        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::copyImage(GImage src,GImage dst,const ImageCopys& regions)
    {
        if (   !isValid()
            || src     == nullptr
            || dst     == nullptr
            || regions.empty())
            return  FEResult::ER_FAILED;
        VkImage srcImage    =   (VkImage)src->native();
        VkImage dstImage    =   (VkImage)dst->native();
        if (srcImage == nullptr || dstImage == nullptr)
            return  FEResult::ER_FAILED;

        const auto& srcInfo =   src->cInfo();
        const auto& dstInfo =   dst->cInfo();
        /// 逐区域拷贝要求源/目标像素格式一致(不做格式转换)
        if (srcInfo._format != dstInfo._format)
            return  FEResult::ER_FAILED;

        /// 源: 当前布局 -> TRANSFER_SRC(未知来源状态下用 ALL_COMMANDS 保证可见性)
        const   VkImageLayout   srcOld  =   system2Native(srcInfo._layout);
        if (srcOld != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
        {
            insertImageMemoryBarrier(
                _native, srcImage,
                VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                VK_ACCESS_TRANSFER_READ_BIT,
                srcOld, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, 0, srcInfo._mips, 0, srcInfo._layer });
        }
        /// 目标: 当前布局 -> TRANSFER_DST
        const   VkImageLayout   dstOld  =   system2Native(dstInfo._layout);
        if (dstOld != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
        {
            insertImageMemoryBarrier(
                _native, dstImage,
                VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                VK_ACCESS_TRANSFER_WRITE_BIT,
                dstOld, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, 0, dstInfo._mips, 0, dstInfo._layer });
        }

        std::vector<VkImageCopy>    copies;
        copies.reserve(regions.size());
        for (auto& region : regions)
        {
            VkImageCopy copy                =   {};
            copy.srcSubresource.aspectMask  =   VK_IMAGE_ASPECT_COLOR_BIT;
            copy.srcSubresource.mipLevel    =   region._srcMip;
            copy.srcSubresource.baseArrayLayer  =   region._srcLayer;
            copy.srcSubresource.layerCount  =   1;
            copy.dstSubresource.aspectMask  =   VK_IMAGE_ASPECT_COLOR_BIT;
            copy.dstSubresource.mipLevel    =   region._dstMip;
            copy.dstSubresource.baseArrayLayer  =   region._dstLayer;
            copy.dstSubresource.layerCount  =   1;
            copy.srcOffset                  =   { (int32_t)region._offset.x
                                                , (int32_t)region._offset.y
                                                , (int32_t)region._offset.z };
            copy.dstOffset                  =   copy.srcOffset;
            copy.extent                     =   { region._extent.x
                                                , region._extent.y
                                                , region._extent.z == 0 ? 1 : region._extent.z };
            copies.push_back(copy);
        }
        vkCmdCopyImage(_native
                    , srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                    , dstImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
                    , (uint32_t)copies.size(), copies.data());

        /// 源: TRANSFER_SRC -> SHADER_READ_ONLY(拷贝后立刻恢复采样可用状态)
        insertImageMemoryBarrier(
            _native, srcImage,
            VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, 0, srcInfo._mips, 0, srcInfo._layer });
        /// 目标: TRANSFER_DST -> SHADER_READ_ONLY
        insertImageMemoryBarrier(
            _native, dstImage,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, 0, dstInfo._mips, 0, dstInfo._layer });

        /// 同步引擎侧布局记录
        src->setLayout(IL_SHADER_READ_ONLY_OPTIMAL);
        dst->setLayout(IL_SHADER_READ_ONLY_OPTIMAL);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::updateBuffer(GPUBuffer dstBuf,const void* data,uint64 length,uint64 dstOff)    {
        if (   !isValid() 
            || dstBuf  == nullptr 
            || data    == nullptr 
            || length  == 0)
            return  FEResult::ER_FAILED;
        vkCmdUpdateBuffer(_native,(VkBuffer)dstBuf->native(),dstOff,length,data);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::fillBuffer(GPUBuffer buf, uint64 dstOff, uint64 size, uint32 value)
    {
        if (   !isValid()
            || buf     == nullptr
            || size    == 0)
            return  FEResult::ER_FAILED;
        // size 必须是 4 的倍数（vkCmdFillBuffer 要求）
        size = size & ~(uint64_t(3));
        vkCmdFillBuffer(_native, (VkBuffer)buf->native(), dstOff, size, value);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::pipelineBarrier(uint32 srcStageMask, uint32 dstStageMask,
                                             uint32 srcAccessMask, uint32 dstAccessMask)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        VkMemoryBarrier barrier = {};
        barrier.sType           = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        barrier.srcAccessMask   = (VkAccessFlags)srcAccessMask;
        barrier.dstAccessMask   = (VkAccessFlags)dstAccessMask;
        vkCmdPipelineBarrier(_native,
                             (VkPipelineStageFlags)srcStageMask,
                             (VkPipelineStageFlags)dstStageMask,
                             0,
                             1, &barrier,
                             0, nullptr,
                             0, nullptr);
        return  FEResult::ER_SUCCESS;
    }
    FEResult    VKCmdBuffer::generateMips(GImgView view)
    {
        if (!isValid() || view == nullptr)
            return  FEResult::ER_FAILED;
        auto    image   =   view->cInfo()._image;
        if (image == nullptr || image->native() == nullptr)
            return  FEResult::ER_FAILED;
        const auto& imgInfo =   image->cInfo();
        const uint  mipLevels   =   imgInfo._mips;
        if (mipLevels < 2)
            return  FEResult::ER_SUCCESS;

        auto    vkImage =   (VkImage)image->native();

        /// 进入时状态(pass1 endRender 之后):mip0 = SHADER_READ_ONLY,
        /// 其余 mip 尚未触碰过(UNDEFINED)。流程:
        ///   0. mip0 SHADER_READ_ONLY -> TRANSFER_SRC(为第 1 轮 blit 准备 src)
        ///   1. 对每级 mip i=1..N:
        ///      a) 若 i>1,上轮已把 mip i-1 恢复到 SHADER_READ,这里再切回 TRANSFER_SRC
        ///      b) mip i UNDEFINED -> TRANSFER_DST
        ///      c) blit(mip i-1 -> mip i,线性过滤)
        ///      d) mip i-1 TRANSFER_SRC -> SHADER_READ(src 用完立刻恢复)
        ///      e) mip i   TRANSFER_DST -> SHADER_READ
        ///   循环结束后 mip 0..N 全部 SHADER_READ_ONLY
        insertImageMemoryBarrier(
            _native, vkImage,
            VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 });

        uint    srcW    =   imgInfo._width;
        uint    srcH    =   imgInfo._height;
        for (uint mip = 1; mip < mipLevels; ++mip)
        {
            const uint  dstW    =   srcW > 1 ? srcW >> 1 : 1;
            const uint  dstH    =   srcH > 1 ? srcH >> 1 : 1;

            /// i>1 时上轮末尾已把 src(mip i-1) 恢复到 SHADER_READ,这里再切回 TRANSFER_SRC
            if (mip > 1)
            {
                insertImageMemoryBarrier(
                    _native, vkImage,
                    VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, 1, 0, 1 });
            }

            /// dst(mip i) UNDEFINED -> TRANSFER_DST
            insertImageMemoryBarrier(
                _native, vkImage,
                0, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, 0, 1 });

            VkImageBlit blit                =   {};
            blit.srcSubresource.aspectMask  =   VK_IMAGE_ASPECT_COLOR_BIT;
            blit.srcSubresource.mipLevel    =   mip - 1;
            blit.srcSubresource.layerCount  =   1;
            blit.srcOffsets[0]              =   { 0, 0, 0 };
            blit.srcOffsets[1]              =   { (int32_t)srcW, (int32_t)srcH, 1 };
            blit.dstSubresource.aspectMask  =   VK_IMAGE_ASPECT_COLOR_BIT;
            blit.dstSubresource.mipLevel    =   mip;
            blit.dstSubresource.layerCount  =   1;
            blit.dstOffsets[0]              =   { 0, 0, 0 };
            blit.dstOffsets[1]              =   { (int32_t)dstW, (int32_t)dstH, 1 };
            vkCmdBlitImage(_native,
                           vkImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           vkImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           1, &blit, VK_FILTER_LINEAR);

            /// blit 完成:src 和 dst 都用完了,各自恢复 SHADER_READ
            /// src(mip i-1):TRANSFER_SRC -> SHADER_READ
            insertImageMemoryBarrier(
                _native, vkImage,
                VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, 1, 0, 1 });

            /// dst(mip i):TRANSFER_DST -> SHADER_READ
            insertImageMemoryBarrier(
                _native, vkImage,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                VkImageSubresourceRange{ VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, 0, 1 });

            srcW    =   dstW;
            srcH    =   dstH;
        }

        /// 循环结束后 mip 0..N 全部 SHADER_READ_ONLY,同步引擎侧状态
        image->setLayout(IL_SHADER_READ_ONLY_OPTIMAL);
        return  FEResult::ER_SUCCESS;
    }


    FEResult    VKCmdBuffer::draw  (   uint32_t firstVertex  
                                    , uint32_t vertexCount
                                    , uint32_t firstInstance
                                    , uint32_t instanceCount)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        vkCmdDraw(_native,vertexCount,instanceCount,firstVertex,firstInstance);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::drawIndex  ( uint32_t firstIndex
                                        , uint32_t indexCount
                                        , int32_t  vertexOffset
                                        , uint32_t firstInstance
                                        , uint32_t instanceCount)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        vkCmdDrawIndexed(_native,indexCount,instanceCount,firstIndex,vertexOffset,firstInstance);

        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::drawArrayIndirect(      ITO         buffer,
                                                    uint64      offset,
                                                    uint32_t    drawCount,
                                                    uint32_t    stride)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        vkCmdDrawIndirect(_native,(VkBuffer)buffer->native(),offset,drawCount,stride);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::drawIndexedIndirect(   ITO         buffer,
                                                    uint64      offset,
                                                    uint32_t    drawCount,
                                                    uint32_t    stride)
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        vkCmdDrawIndexedIndirect(_native,(VkBuffer)buffer->native(),offset,drawCount,stride);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::drawArrayIndirectCount(    ITO         buffer,
                                                        uint64      offset,
                                                        ITO         countBuffer,
                                                        uint64      countOffset,
                                                        uint32_t    maxDrawCount,
                                                        uint32_t    stride)
    {
        if (!isValid() || !buffer || !countBuffer)
            return  FEResult::ER_FAILED;
        /// Vulkan 1.2 核心(等价 VK_KHR_draw_indirect_count):
        /// countBuffer 中的计数值决定实际条数,maxDrawCount 只是上限
        vkCmdDrawIndirectCount(_native,(VkBuffer)buffer->native(),offset,
                                      (VkBuffer)countBuffer->native(),countOffset,
                                      maxDrawCount,stride);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::drawIndexedIndirectCount(  ITO         buffer,
                                                        uint64      offset,
                                                        ITO         countBuffer,
                                                        uint64      countOffset,
                                                        uint32_t    maxDrawCount,
                                                        uint32_t    stride)
    {
        if (!isValid() || !buffer || !countBuffer)
            return  FEResult::ER_FAILED;
        vkCmdDrawIndexedIndirectCount(_native,(VkBuffer)buffer->native(),offset,
                                             (VkBuffer)countBuffer->native(),countOffset,
                                             maxDrawCount,stride);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::setPrimitiveTopology(EPrimitive pri) 
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        if (!hasDynamic(PRIMITIVE_TOPOLOGY))
            return  FEResult::ER_FAILED;
        vkCmdSetPrimitiveTopology(_native,system2Native(pri));
        return  FEResult::ER_SUCCESS;
    }
    FEResult    VKCmdBuffer::dispatch(uint x,uint y,uint z) 
    {
        vkCmdDispatch(_native,x,y,z);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    VKCmdBuffer::end()
    {
        if (!isValid())
            return  FEResult::ER_FAILED;
        auto    result  =   vkEndCommandBuffer(_native);
        assert(result == VK_SUCCESS);
        return (result == VK_SUCCESS) ? FEResult::ER_SUCCESS : FEResult::ER_FAILED;
    }

    FEResult    VKCmdBuffer::submit(Queue queue)
    {
        auto&       vkDevice    =   (VKDevice&)_ctx.device();
        auto        device      =   vkDevice.logicalDevice();
        if (queue == nullptr)
            queue   =   vkDevice.queueGraphic();
        VkCommandBuffer cmdBufs[1]      =   {_native};
        VkSubmitInfo    submitInfo      =   {};
        submitInfo.sType                =   VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.commandBufferCount   =   1;
        submitInfo.pCommandBuffers      =   cmdBufs;

        VkFenceCreateInfo fenceCI       =   {};
        fenceCI.sType   =   VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fenceCI.flags   =   0;
        VkFence fence;
        VK_CHECK_RESULT(vkCreateFence(device, &fenceCI, nullptr, &fence));

        {
            /// 同一 VkQueue 的提交必须外部同步
            auto&   vkDev   =   (VKDevice&)_ctx.device();
            std::lock_guard<std::mutex> lock(vkDev.submitMutex());
            VK_CHECK_RESULT(vkQueueSubmit((VkQueue)queue->native(), 1, &submitInfo, fence));
        }
        /// 只等本次提交的 fence 即可保证资源可回收;设备级 waitIdle 会把
        /// 无关队列(渲染/计算)一起停住,是上传路径上的主要卡顿来源
        VK_CHECK_RESULT(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX));

        vkDestroyFence(device, fence, nullptr);

        return  FEResult::ER_SUCCESS;
    }

}
