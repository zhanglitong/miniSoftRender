#include    "WGCmdBuffer.h"
#include    "graphic/FECmdDraw.h"
#include    "WGDevice.h"
#include    "WGGPUBuffer.h"
#include    "WGGImage.h"
#include    "WGPipeline.h"
#include    "WGCPipeline.h"
#include    "WGDSet.h"
#include    "WGSemaphore.h"
#include    "WGFence.h"

#include    <cstring>

namespace   FE
{

    WGCmdBuffer::~WGCmdBuffer()
    {
        if (_dummyVB)
        {
            wgpuBufferRelease(_dummyVB);
            _dummyVB    =   nullptr;
        }
        if (_computePassEncoder)
        {
            wgpuComputePassEncoderRelease(_computePassEncoder);
            _computePassEncoder    =   nullptr;
        }
        if (_renderPassEncoder)
        {
            wgpuRenderPassEncoderRelease(_renderPassEncoder);
            _renderPassEncoder     =   nullptr;
        }
        if (_native)
        {
            wgpuCommandEncoderRelease(_native);
            _native =   nullptr;
        }
    }

    bool WGCmdBuffer::create(const CreateInfo& cInf)
    {
        _cInfo =   cInf;

        auto&   wgDevice    =   (WGDevice&)(_ctx.device());
        _native             =   wgpuDeviceCreateCommandEncoder(wgDevice.device(), nullptr);

        return true;
    }

    FEResult WGCmdBuffer::reset()
    {
        auto&   wgDevice    =   (WGDevice&)(_ctx.device());
        if (_computePassEncoder)
        {
            wgpuComputePassEncoderRelease(_computePassEncoder);
            _computePassEncoder    =   nullptr;
        }
        if (_renderPassEncoder)
        {
            wgpuRenderPassEncoderRelease(_renderPassEncoder);
            _renderPassEncoder     =   nullptr;
        }
        if (_native)
            wgpuCommandEncoderRelease(_native);
        _native     =   wgpuDeviceCreateCommandEncoder(wgDevice.device(), nullptr);
        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::begin(bool oneTimeSubmit)
    {
        (void)oneTimeSubmit;
        if (_native == nullptr)
            return FEResult::ER_FAILED;
        else
            return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::setViewport(uint first,uint cnt,const Viewport* viewports)
    {
        (void)first;
        (void)cnt;
        (void)viewports;
        if (viewports)
        {
            auto&   viewport    =   viewports[0];
            wgpuRenderPassEncoderSetViewport(   _renderPassEncoder
                                                ,viewport.x
                                                ,viewport.y
                                                ,viewport.width
                                                ,viewport.height
                                                ,viewport.minDepth
                                                ,viewport.maxDepth);
        }
        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::setScissor(uint first,uint cnt,const RectU32* scissors)
    {
        (void)first;
        (void)cnt;
        (void)scissors;
        if (!_native || !_renderPassEncoder)
            return FEResult::ER_FAILED;
        
        wgpuRenderPassEncoderSetScissorRect(_renderPassEncoder
                                            ,scissors->left()
                                            ,scissors->top()
                                            ,scissors->width()
                                            ,scissors->height());
        return FEResult::ER_SUCCESS;

    }
    FEResult    WGCmdBuffer::setLineWidth(float )
    {
        return FEResult::ER_FAILED;
    }

    FEResult    WGCmdBuffer::setCullMode(CullMode mode) 
    {
        UNUSED(mode);
        switch (mode)
        {
        case CullMode::CM_NULL:
            break;
        case CullMode::CM_FRONT:
            break;
        case CullMode::CM_BACK:
            break;
        case CullMode::CM_FRONT_AND_BACK:
            break;
        default:
            break;
        }
        return FEResult::ER_FAILED;
    }

    FEResult    WGCmdBuffer::setDepthTest(bool )
    {
        return FEResult::ER_FAILED;
    }

    /// <summary>
    /// 创建/复用无深度趟的占位深度目标(尺寸不小于颜色附件,采样数一致)
    /// </summary>
    void    WGCmdBuffer::ensureDummyDepth(uint width,uint height,uint samples)
    {
        if (width == 0 || height == 0)
        {
            width   =   1;
            height  =   1;
        }
        if (samples == 0)
            samples =   1;
        if (_dummyDepthView && _dummyDepthW >= width && _dummyDepthH >= height
            && _dummyDepthSamples == samples)
            return;

        _dummyDepthView =   nullptr;
        _dummyDepth     =   _ctx.device().createGImage();
        FEGImage::CreateInfo    info    =   {};
        info._width     =   width;
        info._height    =   height;
        info._depth     =   1;
        info._usage     =   USAGE_DEPTH_STENCIL_ATTACHMENT;
        info._type      =   IT_2D;
        info._format    =   FMT_D32_S8_UNORM;
        info._aspect    =   ASPECT_DEPTH_BIT;
        info._layout    =   IL_UNDEFINED;
        info._samples   =   samples;
        if (_dummyDepth == nullptr || !_dummyDepth->create(info))
        {
            LOG_ERR("WGCmdBuffer: create dummy depth(%ux%u samples=%u) failed",width,height,samples);
            _dummyDepth =   nullptr;
            return;
        }
        _dummyDepthW        =   width;
        _dummyDepthH        =   height;
        _dummyDepthSamples  =   samples;
        _dummyDepthView     =   _dummyDepth->createView();
    }

    FEResult WGCmdBuffer::beginRender(const RenderInfo& rs)
    {
        if (!_native)
            return FEResult::ER_FAILED;

        WGPURenderPassDescriptor renderPassDesc = {};
        renderPassDesc.nextInChain      =   nullptr;

        WGPUTextureView attachments[1]  =   {};
        WGPUTextureView depthAttachment =   rs._depth ? (WGPUTextureView)rs._depth->native() : nullptr;
        if (!rs._colors.empty())
        {
            attachments[0]  =   (WGPUTextureView)rs._colors.front()->native();
        }
        /// 该趟没有深度附件时挂一张同尺寸占位深度:管线统一声明了深度格式,
        /// WebGPU 在 set_pipeline 时要求 pass 附件与管线完全一致
        if (depthAttachment == nullptr && !rs._colors.empty() && rs._colors.front()
            && rs._colors.front()->cInfo()._image)
        {
            const auto& imgInfo =   rs._colors.front()->cInfo()._image->cInfo();
            ensureDummyDepth(imgInfo._width,imgInfo._height,imgInfo._samples);
            if (_dummyDepthView)
                depthAttachment =   (WGPUTextureView)_dummyDepthView->native();
        }

        WGPURenderPassColorAttachment colorAttachment = {};
        colorAttachment.view                =   attachments[0];
        /// 多采样颜色 attachment 的解析目标(单采样,可用于呈现/采样)
        colorAttachment.resolveTarget       =   (!rs._resolveColors.empty() && rs._resolveColors.front())
                                                ? (WGPUTextureView)rs._resolveColors.front()->native()
                                                : nullptr;
        colorAttachment.clearValue          =   { rs._clearColor.x,rs._clearColor.y,rs._clearColor.z,rs._clearColor.w };
        colorAttachment.loadOp              =   (rs._loadColor || rs._colorCount == 0 || rs._colors.empty())
                                                ? WGPULoadOp_Load : WGPULoadOp_Clear;
        colorAttachment.storeOp             =   WGPUStoreOp_Store;
        /// depthSlice 必须显式设为 WGPU_DEPTH_SLICE_UNDEFINED,否则默认 0 会被当作
        /// "使用第 0 层切片",而 swapchain 颜色附件是 2D 纹理视图,触发验证错误:
        /// "Depth slice was provided but the color attachment's view is not 3D"。
        colorAttachment.depthSlice          =   WGPU_DEPTH_SLICE_UNDEFINED;

        /// WebGPU 要求 render pass 附件数量与管线声明的颜色目标完全一致,
        /// 不能像 Vulkan 那样直接不挂颜色附件(colorAttachmentCount=0 会报
        /// "Incompatible color attachments")。_skipColor 的趟改为 Load/Store:
        /// 既不清理也不写回,语义上等价于"不触碰颜色附件"
        renderPassDesc.colorAttachmentCount =   1;
        renderPassDesc.colorAttachments     =   &colorAttachment;

        WGPURenderPassDepthStencilAttachment depthStencilAttachment = {};
        depthStencilAttachment.view             =   depthAttachment;
        depthStencilAttachment.depthClearValue  =   rs._clearDepth;
        depthStencilAttachment.depthLoadOp      =   rs._loadDepth ? WGPULoadOp_Load : WGPULoadOp_Clear;
        depthStencilAttachment.depthStoreOp     =   WGPUStoreOp_Store;
        depthStencilAttachment.stencilClearValue=   rs._clearStencil;
        depthStencilAttachment.stencilLoadOp    =   WGPULoadOp_Clear;
        depthStencilAttachment.stencilStoreOp   =   WGPUStoreOp_Store;

        renderPassDesc.depthStencilAttachment = (depthAttachment == nullptr) ? nullptr : &depthStencilAttachment;

        _renderPassEncoder =   wgpuCommandEncoderBeginRenderPass(_native,   &renderPassDesc);
        if (!_renderPassEncoder)
            return FEResult::ER_FAILED;

        /// 新的 render pass:顶点缓冲绑定状态重置,避免沿用上一趟 pass 的槽位记录
        _currentPipeline    =   nullptr;
        _pendingPipeline    =   nullptr;
        _vbSlotBound.clear();
        _vbSlotInstance.clear();
        _vbSlotStride.clear();
        _vbSlotSize.clear();

        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::endRender(const RenderInfo& )
    {
        if (_renderPassEncoder)
        {
            wgpuRenderPassEncoderEnd(_renderPassEncoder);
            _renderPassEncoder =   nullptr;
        }
        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::bindPipeline(Pipeline pl)
    {
        if (!pl || !_native)
            return FEResult::ER_FAILED;

        /// compute 管线:开始 compute pass 并绑定 WGPUComputePipeline
        if (pl->type() == PL_COMPUTE)
        {
            if (!_computePassEncoder)
            {
                WGPUComputePassDescriptor computePassDesc    =   {};
                computePassDesc.nextInChain                  =   nullptr;
                computePassDesc.label                        =   { nullptr,0 };
                computePassDesc.timestampWrites              =   nullptr;
                _computePassEncoder  =   wgpuCommandEncoderBeginComputePass(_native,&computePassDesc);
                if (!_computePassEncoder)
                {
                    LOG_ERR("WGCmdBuffer.bindPipeline: wgpuCommandEncoderBeginComputePass failed");
                    return  FEResult::ER_FAILED;
                }
            }
            auto*   wgCPipeline =   const_cast<WGCPipeline*>(static_cast<const WGCPipeline*>(pl.get()));
            if (wgCPipeline)
            {
                _currentComputePipeline    =   (WGPUComputePipeline)wgCPipeline->native();
                wgpuComputePassEncoderSetPipeline(_computePassEncoder,_currentComputePipeline);
            }
            return  FEResult::ER_SUCCESS;
        }

        /// 图形管线
        if (!_renderPassEncoder)
            return FEResult::ER_FAILED;

        auto* wgPipeline = const_cast<WGPipeline*>(static_cast<const WGPipeline*>(pl.get()));
        if (wgPipeline)
        {
            _pendingPipeline =   (WGPURenderPipeline)wgPipeline->native();

            /// 记录该管线声明的顶点缓冲槽位(stride/步进模式),
            /// 并在 draw 前把未绑定或覆盖不足的槽位用零缓冲补齐(见 ensureVertexSlots)。
            const auto& vbBinds =   wgPipeline->cInfo()._binds;
            _vbSlotBound.assign(vbBinds.size(),0);
            _vbSlotInstance.assign(vbBinds.size(),0);
            _vbSlotStride.resize(vbBinds.size());
            _vbSlotSize.assign(vbBinds.size(),0);
            for (size_t i = 0;i < vbBinds.size();++i)
            {
                _vbSlotStride[i]    =   vbBinds[i].stride;
                _vbSlotInstance[i]  =   (vbBinds[i].inputRate == V_INPUT_INSTANCE) ? 1 : 0;
            }
        }

        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::bindDescriptors(const DSetBind& dss)
    {
        for (size_t i = 0;i < dss.dSets.size();i++)
        {
            if (dss.dSets[i])
            {
                auto* wgSet = const_cast<WGDSet*>(static_cast<const WGDSet*>(dss.dSets[i].get()));
                if (wgSet)
                {
                    WGPUBindGroup bindGroup =   (WGPUBindGroup)wgSet->native();
                    /// bind group 可能因对象未全部关联而推迟创建(_native 为 null),
                    /// 此时跳过绑定以避免向 WebGPU 提交无效 handle。
                    if (bindGroup == nullptr)
                    {
                        LOG_ERR("WGCmdBuffer.bindDescriptors: bind group at set[%zu] is null (deferred), skip",
                                i);
                        continue;
                    }
                    /// 根据 plBindPoint 选择 pass encoder,
                    /// PL_COMPUTE 路由到 _computePassEncoder,PL_GRAPIC 路由到 _renderPassEncoder
                    if (dss.plBindPoint == PL_COMPUTE && _computePassEncoder)
                    {
                        wgpuComputePassEncoderSetBindGroup(_computePassEncoder,dss.firstSet + (uint32_t)i,bindGroup,0,nullptr);
                    }
                    else if (_renderPassEncoder)
                    {
                        wgpuRenderPassEncoderSetBindGroup(_renderPassEncoder,dss.firstSet + (uint32_t)i,bindGroup,0,nullptr);
                    }
                    _bindGroups.push_back(bindGroup);
                }
            }
        }

        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::bindVBO(uint first,uint cnt,const VBOs& vbos,const uint64s& offset)
    {
        if (!_renderPassEncoder)
            return FEResult::ER_FAILED;

        for (uint i = 0;i < cnt;i++)
        {
            if (i < vbos.size() && vbos[i])
            {
                auto* wgBuf = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(vbos[i].get()));
                if (wgBuf)
                {
                    uint64_t bufferOffset = i < offset.size() ? offset[i] : 0;
                    uint64_t bufferSize = wgBuf->cInfo()._length;
                    if (bufferOffset >= bufferSize)
                        continue;
                    bufferSize -= bufferOffset;
                    wgpuRenderPassEncoderSetVertexBuffer(_renderPassEncoder,first + i,(WGPUBuffer)wgBuf->native(),bufferOffset,bufferSize);
                    if (first + i < _vbSlotBound.size())
                    {
                        _vbSlotBound[first + i] =   1;
                        _vbSlotSize[first + i]  =   bufferSize;
                    }
                }
            }
        }

        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::bindVBO(uint first,const VBO& vbo,uint64 offset)
    {
        if (!_renderPassEncoder || !vbo)
            return FEResult::ER_FAILED;

        auto* wgBuf = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(vbo.get()));
        if (wgBuf)
        {
            uint64_t bufferSize = wgBuf->cInfo()._length;
            wgpuRenderPassEncoderSetVertexBuffer(_renderPassEncoder,first,(WGPUBuffer)wgBuf->native(),offset,bufferSize);
            if (first < _vbSlotBound.size())
            {
                _vbSlotBound[first] =   1;
                _vbSlotSize[first]  =   bufferSize > offset ? bufferSize - offset : 0;
            }
        }

        return FEResult::ER_SUCCESS;
    }

    /// 在 draw 前补齐/覆盖不满足覆盖要求的顶点槽位(零缓冲)。
    /// Vulkan 允许未绑定或过小的 slot(越界读取返回零),WebGPU 则在 draw 时校验
    /// 每个声明槽位绑定的缓冲能覆盖本次 draw 的顶点/实例范围,否则报
    /// "Instance N extends beyond limit M imposed by the buffer in slot S"。
    /// 文本网格等不含实例属性的网格(引擎只绑定 slot 0)依赖此兜底:
    /// 其未绑定的实例槽位、以及以空缓冲绑定的槽位都会被覆盖为零缓冲。
    void    WGCmdBuffer::ensureVertexSlots(uint32 firstInstance,uint32 instanceCount)
    {
        if (!_renderPassEncoder || _vbSlotBound.empty())
            return;

        auto&   wgDevice    =   (WGDevice&)(_ctx.device());

        auto    ensureDummy =   [&](uint64_t need) -> bool
        {
            need    =   (need + 255) & ~uint64_t(255);
            if (need == 0)
                need    =   256;
            if (_dummyVB != nullptr && _dummyVBSize >= need)
                return  true;
            if (_dummyVB)
            {
                wgpuBufferRelease(_dummyVB);
                _dummyVB    =   nullptr;
            }
            WGPUBufferDescriptor    bd      =   {};
            bd.nextInChain                  =   nullptr;
            bd.label                        =   { nullptr,0 };
            bd.usage                        =   WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst;
            bd.size                         =   need;
            bd.mappedAtCreation             =   WGPU_FALSE;
            _dummyVB    =   wgpuDeviceCreateBuffer(wgDevice.device(),&bd);
            _dummyVBSize=   need;
            if (_dummyVB == nullptr)
                return  false;
            std::vector<uint8_t>    zeros(need,0);
            wgpuQueueWriteBuffer(wgDevice.queue(),_dummyVB,0,zeros.data(),need);
            return  true;
        };

        for (size_t slot = 0;slot < _vbSlotBound.size();++slot)
        {
            const uint32_t  stride      =   slot < _vbSlotStride.size()   ? _vbSlotStride[slot]   : 0;
            const bool      isInstance  =   slot < _vbSlotInstance.size() && _vbSlotInstance[slot] != 0;
            const uint64_t  boundSize   =   slot < _vbSlotSize.size()     ? _vbSlotSize[slot]     : 0;

            /// 该槽位需要覆盖的字节数:instance 步进槽位需覆盖
            /// [firstInstance, firstInstance+instanceCount) 的实例范围;顶点步进槽位不校验实例范围。
            uint64_t    required    =   0;
            if (isInstance)
            {
                const uint64_t  cnt =   instanceCount > 0 ? instanceCount : 1;
                required    =   uint64_t(firstInstance + cnt) * (stride > 0 ? stride : 4);
            }

            const bool  needFill    =   (boundSize == 0)                       ///< 未绑定或空缓冲
                                     || (required > 0 && boundSize < required);///< 已绑定但覆盖不足
            if (!needFill)
                continue;

            if (!ensureDummy(required > 256 ? required : 256))
            {
                LOG_ERR("WGCmdBuffer.ensureVertexSlots: create dummy vertex buffer failed (slot %zu)",slot);
                return;
            }
            wgpuRenderPassEncoderSetVertexBuffer(_renderPassEncoder,(uint32_t)slot,_dummyVB,0,_dummyVBSize);
            _vbSlotBound[slot]  =   1;
            _vbSlotSize[slot]   =   _dummyVBSize;
        }
    }

    FEResult WGCmdBuffer::bindIBO(IBO ibo,uint64 offset,FEIndexType typpe)
    {
        if (!_renderPassEncoder || !ibo)
            return FEResult::ER_FAILED;

        auto* wgBuf = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(ibo.get()));
        if (wgBuf)
        {
            WGPUIndexFormat indexFormat =   (typpe == INDEX_UINT16)
                ? WGPUIndexFormat_Uint16
                : WGPUIndexFormat_Uint32;
            uint64_t bufferSize = wgBuf->cInfo()._length;
            wgpuRenderPassEncoderSetIndexBuffer(_renderPassEncoder,(WGPUBuffer)wgBuf->native(),indexFormat,offset,bufferSize);
        }

        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::pushConstants(FEPipeline* pl,uint32_t shaderBits,uint32_t offset,uint32_t size,const void* data)
    {
        /// WebGPU Immediates(var<immediate>)是 push_constant 的原生等价物。
        /// 数据通过 wgpuRenderPassEncoderSetImmediates 下发到当前绑定的 render pipeline,
        /// 其 layout 的 immediateSize 必须 >= offset + size。
        /// shaderBits 在 WebGPU 中无意义(immediate 对 layout 内所有 stage 可见),忽略。
        (void)pl;
        (void)shaderBits;
        if (!_renderPassEncoder || size == 0 || data == nullptr)
            return FEResult::ER_SUCCESS;
        /// WebGPU 要求 set_immediates 时已有绑定的管线(延迟绑定需先落地)
        flushPipeline();
        wgpuRenderPassEncoderSetImmediates(_renderPassEncoder,offset,data,(size_t)size);
        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::copyBuffer(GPUBuffer srcBuf,GPUBuffer dstBuf,uint64 length,uint64 srcOff,uint64 dstOff)
    {
        if (!_native || !srcBuf || !dstBuf)
            return FEResult::ER_FAILED;

        auto* srcWg = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(srcBuf.get()));
        auto* dstWg = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(dstBuf.get()));
        if (srcWg && dstWg)
        {
            /// 越界防护:wgpu 验证层遇到非法拷贝会直接 panic 并 abort 整个进程,
            /// 这里提前拦截非法 range,跳过并记录错误,避免崩溃
            uint64  srcLen  =   srcWg->cInfo()._length;
            uint64  dstLen  =   dstWg->cInfo()._length;
            if (srcOff + length > srcLen || dstOff + length > dstLen)
            {
                LOG_ERR(    "WGCmdBuffer.copyBuffer: out-of-bounds copy skipped"
                            " (src %llu + %llu / %llu, dst %llu + %llu / %llu)"
                        ,   (unsigned long long)srcOff
                        ,   (unsigned long long)length
                        ,   (unsigned long long)srcLen
                        ,   (unsigned long long)dstOff
                        ,   (unsigned long long)length
                        ,   (unsigned long long)dstLen);
                return  FEResult::ER_FAILED;
            }
            wgpuCommandEncoderCopyBufferToBuffer(_native,
                (WGPUBuffer)srcWg->native(),srcOff,
                (WGPUBuffer)dstWg->native(),dstOff,
                length);
        }

        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::copyBuffer(GPUBuffer srcBuf,GPUBuffer dstBuf,const BufferCopys& ranges)
    {
        for (const auto& range : ranges)
        {
            auto result = copyBuffer(srcBuf,dstBuf,range.size,range.srcOffset,range.dstOffset);
            if (result != FEResult::ER_SUCCESS)
                return result;
        }
        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::copyImage(GImage src,GImage dst,const ImageCopys& regions)
    {
        if (!_native || src == nullptr || dst == nullptr)
            return FEResult::ER_FAILED;

        auto* srcWg = const_cast<WGGImage*>(static_cast<const WGGImage*>(src.get()));
        auto* dstWg = const_cast<WGGImage*>(static_cast<const WGGImage*>(dst.get()));
        if (srcWg == nullptr || dstWg == nullptr || srcWg->native() == nullptr || dstWg->native() == nullptr)
            return FEResult::ER_FAILED;

        for (const auto& region : regions)
        {
            WGPUTexelCopyTextureInfo    srcInfo =   {};
            srcInfo.texture     =   (WGPUTexture)srcWg->native();
            srcInfo.mipLevel    =   region._srcMip;
            srcInfo.origin      =   WGPUOrigin3D{ region._offset.x,region._offset.y,region._srcLayer };
            srcInfo.aspect      =   WGPUTextureAspect_All;

            WGPUTexelCopyTextureInfo    dstInfo =   {};
            dstInfo.texture     =   (WGPUTexture)dstWg->native();
            dstInfo.mipLevel    =   region._dstMip;
            dstInfo.origin      =   WGPUOrigin3D{ region._offset.x,region._offset.y,region._dstLayer };
            dstInfo.aspect      =   WGPUTextureAspect_All;

            /// 单层 2D 拷贝: depthOrArrayLayers 固定 1, 层由 origin.z 指定
            const   WGPUExtent3D    extent  =   { region._extent.x,region._extent.y,1 };
            wgpuCommandEncoderCopyTextureToTexture(_native,&srcInfo,&dstInfo,&extent);
        }

        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::updateBuffer(GPUBuffer dstBuf,const void* src,uint64 length,uint64 dstOff)
    {
        if (!dstBuf || !src)
            return FEResult::ER_FAILED;

        auto* dstWg = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(dstBuf.get()));
        if (dstWg)
        {
            auto& wgDevice = const_cast<WGDevice&>(static_cast<const WGDevice&>(_ctx.device()));
            auto queue = wgDevice.queue();
            wgpuQueueWriteBuffer(queue,(WGPUBuffer)dstWg->native(),dstOff,src,length);
        }

        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::draw(uint32_t firstVertex,uint32_t vertexCount,uint32_t firstInstance,uint32_t instanceCount)
    {
        if (!_renderPassEncoder)
            return FEResult::ER_FAILED;

        ensureVertexSlots(firstInstance,instanceCount);
        flushPipeline();
        wgpuRenderPassEncoderDraw(_renderPassEncoder,vertexCount,instanceCount,firstVertex,firstInstance);
        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::drawIndex(uint32_t firstIndex,uint32_t indexCount,int32_t vertexOffset,uint32_t firstInstance,uint32_t instanceCount)
    {
        if (!_renderPassEncoder)
            return FEResult::ER_FAILED;

        ensureVertexSlots(firstInstance,instanceCount);
        flushPipeline();
        wgpuRenderPassEncoderDrawIndexed(_renderPassEncoder,indexCount,instanceCount,firstIndex,vertexOffset,firstInstance);
        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::drawArrayIndirect(ITO buffer,uint64 offset,uint32_t drawCount,uint32_t stride)
    {
        if (!_renderPassEncoder || !buffer)
            return FEResult::ER_FAILED;

        auto* wgBuf = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(buffer.get()));
        if (wgBuf == nullptr || drawCount == 0)
            return FEResult::ER_SUCCESS;
        flushPipeline();
        /// wgpu 的多重绘制要求命令紧密排列(步长等于命令大小),否则逐条绘制
        if (stride != sizeof(FECmdIndex))
        {
            for (uint32_t i = 0; i < drawCount; ++ i)
                wgpuRenderPassEncoderDrawIndirect(_renderPassEncoder,(WGPUBuffer)wgBuf->native(),offset + uint64(i) * stride);
            return FEResult::ER_SUCCESS;
        }
        wgpuRenderPassEncoderMultiDrawIndirect(_renderPassEncoder,(WGPUBuffer)wgBuf->native(),offset,drawCount);
        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::drawIndexedIndirect(ITO buffer,uint64 offset,uint32_t drawCount,uint32_t stride)
    {
        if (!_renderPassEncoder || !buffer)
            return FEResult::ER_FAILED;

        auto* wgBuf = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(buffer.get()));
        if (wgBuf == nullptr || drawCount == 0)
            return FEResult::ER_SUCCESS;
        flushPipeline();
        /// wgpu 的多重绘制要求命令紧密排列(步长等于命令大小),否则逐条绘制
        if (stride != sizeof(FECmdIndex))
        {
            for (uint32_t i = 0; i < drawCount; ++ i)
                wgpuRenderPassEncoderDrawIndexedIndirect(_renderPassEncoder,(WGPUBuffer)wgBuf->native(),offset + uint64(i) * stride);
            return FEResult::ER_SUCCESS;
        }
        wgpuRenderPassEncoderMultiDrawIndexedIndirect(_renderPassEncoder,(WGPUBuffer)wgBuf->native(),offset,drawCount);
        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::drawArrayIndirectCount(ITO buffer,uint64 offset,ITO countBuffer,uint64 countOffset,uint32_t maxDrawCount,uint32_t stride)
    {
        if (!_renderPassEncoder || !buffer || !countBuffer)
            return FEResult::ER_FAILED;

        auto* wgBuf   = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(buffer.get()));
        auto* wgCount = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(countBuffer.get()));
        if (wgBuf == nullptr || wgCount == nullptr || maxDrawCount == 0)
            return FEResult::ER_SUCCESS;
        /// MultiDraw*IndirectCount 依赖设备的 MultiDrawIndirectCount 原生特性,
        /// 且要求命令紧密排列,无法用逐条绘制模拟(count 在 GPU 端)
        if (stride != sizeof(FECmdIndex))
            return FEResult::ER_FAILED;
        flushPipeline();
        wgpuRenderPassEncoderMultiDrawIndirectCount(_renderPassEncoder,(WGPUBuffer)wgBuf->native(),offset,
                                                    (WGPUBuffer)wgCount->native(),countOffset,maxDrawCount);
        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::drawIndexedIndirectCount(ITO buffer,uint64 offset,ITO countBuffer,uint64 countOffset,uint32_t maxDrawCount,uint32_t stride)
    {
        if (!_renderPassEncoder || !buffer || !countBuffer)
            return FEResult::ER_FAILED;

        auto* wgBuf   = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(buffer.get()));
        auto* wgCount = const_cast<WGGPUBuffer*>(static_cast<const WGGPUBuffer*>(countBuffer.get()));
        if (wgBuf == nullptr || wgCount == nullptr || maxDrawCount == 0)
            return FEResult::ER_SUCCESS;
        /// 同上:命令必须紧密排列
        if (stride != sizeof(FECmdIndex))
            return FEResult::ER_FAILED;
        flushPipeline();
        wgpuRenderPassEncoderMultiDrawIndexedIndirectCount(_renderPassEncoder,(WGPUBuffer)wgBuf->native(),offset,
                                                           (WGPUBuffer)wgCount->native(),countOffset,maxDrawCount);
        return FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::setPrimitiveTopology(EPrimitive pri)
    {
        (void)pri;
        return FEResult::ER_SUCCESS;
    }

    FEResult    WGCmdBuffer::dispatch(uint x,uint y,uint z)
    {
        if (!_computePassEncoder)
        {
            LOG_ERR("WGCmdBuffer.dispatch: no active compute pass encoder");
            return  FEResult::ER_FAILED;
        }
        wgpuComputePassEncoderDispatchWorkgroups(_computePassEncoder,x,y,z);
        return FEResult::ER_SUCCESS;
    }

    FEResult    WGCmdBuffer::beginDebugLabel(const char* name,const float4& color)
    {
        (void)color;
        if (!_native || name == nullptr)
            return  FEResult::ER_FAILED;
        WGPUStringView  label   =   { name, std::strlen(name) };
        wgpuCommandEncoderPushDebugGroup(_native, label);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    WGCmdBuffer::endDebugLabel()
    {
        if (!_native)
            return  FEResult::ER_FAILED;
        wgpuCommandEncoderPopDebugGroup(_native);
        return  FEResult::ER_SUCCESS;
    }

    FEResult    WGCmdBuffer::insertDebugMarker(const char* name,const float4& color)
    {
        (void)color;
        if (!_native || name == nullptr)
            return  FEResult::ER_FAILED;
        WGPUStringView  label   =   { name, std::strlen(name) };
        wgpuCommandEncoderInsertDebugMarker(_native, label);
        return  FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::end()
    {
        if (!_native)
            return FEResult::ER_FAILED;
        /// 若仍有未结束的 compute pass,在此结束
        if (_computePassEncoder)
        {
            wgpuComputePassEncoderEnd(_computePassEncoder);
            wgpuComputePassEncoderRelease(_computePassEncoder);
            _computePassEncoder    =   nullptr;
        }
        return  FEResult::ER_SUCCESS;
    }

    FEResult WGCmdBuffer::submit(Queue queue)
    {
        if (!_native || !queue)
            return FEResult::ER_FAILED;
        /// wgpuCommandEncoderFinish 会消费 encoder(内部引用计数 -1),
        /// 调用后 _native 不再属于本对象,置空以避免析构时二次释放。
        auto    cmdBuf  =   wgpuCommandEncoderFinish(_native,nullptr);
        _native         =   nullptr;
        wgpuQueueSubmit((WGPUQueue)queue->native(), 1, &cmdBuf);
        wgpuCommandBufferRelease(cmdBuf);
        return  FEResult::ER_SUCCESS;
    }
}
