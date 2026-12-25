
#include    "VKDevice.h"
#include    "VKRenderSystem.h"

#include    "FEFormatHelper.hpp"

#include    <cstring>

#include    "VKCmdBuffer.h"
#include    "VKQueue.h"
#include    "VKFrameBuffer.h"
#include    "VKDebugUtils.h"
#include    "VKInstanceExtensions.h"
#include    "VKInstanceLayers.h"
#include    "VKShader.h"
#include    "VKRenderPass.h"
#include    "VKGPipeline.h"
#include    "VKSwapchain.h"
#include    "VKGImage.h"
#include    "VKCmdPool.h"
#include    "VKGImageView.h"
#include    "VKTexture.h"
#include    "VKDSet.h"
#include    "VKDSetLayout.h"
#include    "VKDSetPool.h"
#include    "VKFence.h"
#include    "VKSemaphore.h"
#include    "VKGPUBuffer.h"
#include    "VKCPipeline.h"
#include    "VKImGuiBackend.h"

namespace   FE
{
    PCSTR       needExtensions[]    =   
    {
        VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME,
        VK_KHR_MAINTENANCE_1_EXTENSION_NAME,
        VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME,
        /// <summary>
        /// 使用动态渲染
        /// </summary>
        VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME,
        /// <summary>
        /// 绘制线样式
        /// </summary>
        VK_EXT_LINE_RASTERIZATION_EXTENSION_NAME,
    };

    VKUploader::VKUploader(FEContext& ctx,VKDevice& device)
        :_ctx(ctx)
        ,_device(device)
    {
        if (!_device._timelineSemaphore)
            return;
        auto    vkDevice    =   _device.logicalDevice();
        if (vkDevice == nullptr)
            return;

        VkSemaphoreTypeCreateInfo   typeInfo    =   {};
        typeInfo.sType          =   VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
        typeInfo.semaphoreType  =   VK_SEMAPHORE_TYPE_TIMELINE;
        typeInfo.initialValue   =   0;

        VkSemaphoreCreateInfo       semInfo     =   {};
        semInfo.sType   =   VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        semInfo.pNext   =   &typeInfo;
        if (vkCreateSemaphore(vkDevice,&semInfo,nullptr,&_timeline) != VK_SUCCESS)
            _timeline   =   VK_NULL_HANDLE;
    }

    VKUploader::~VKUploader()
    {
        destroy();
    }

    bool    VKUploader::ensureRecording()
    {
        if (_recording != nullptr)
            return  true;
        if (_pool == nullptr)
        {
            _pool   =   _device.createCmdPool();
            if (_pool == nullptr)
                return  false;
            if (!_pool->create({_device.getQueueFamilyIndex(VK_QUEUE_GRAPHICS_BIT)}))
            {
                _pool   =   nullptr;
                return  false;
            }
        }
        _recording  =   _pool->createCmd();
        if (_recording == nullptr)
            return  false;
        if (_recording->begin(true) != FEResult::ER_SUCCESS)
        {
            _recording  =   nullptr;
            return  false;
        }
        return  true;
    }

    GPUBuffer   VKUploader::acquireStaging(const void* data,uint64 size)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        auto    itr =   _freeStaging.find(size);
        if (itr == _freeStaging.end() || itr->second.empty())
            return  nullptr;
        GPUBuffer   buffer  =   itr->second.back();
        itr->second.pop_back();
        if (buffer == nullptr || !buffer->update(data,size,0))
            return  nullptr;
        return  buffer;
    }

    bool    VKUploader::enqueueImage(VKTexture& texture,const void* data,uint64 size)
    {
        if (_timeline == VK_NULL_HANDLE || data == nullptr || size == 0)
            return  false;
        GImage  image   =   texture.image();
        if (image == nullptr || image->native() == nullptr)
            return  false;

        /// 优先复用同尺寸空闲 staging(避免每张贴图一次 vkCreateBuffer/vkAllocateMemory),
        /// 没有空闲时才新建。创建/分配本身是自由线程的
        GPUBuffer   staging =   acquireStaging(data,size);
        if (staging == nullptr)
            staging =   _device.createFromBuffer(data,size);
        if (staging == nullptr)
            return  false;

        const auto&     ci          =   image->cInfo();
        const uint      mipLevels   =   ci._mips  >   0   ?   ci._mips   :   1;
        const uint      layerCount  =   ci._layer >   0   ?   ci._layer  :   1;

        /// staging -> image,面主序、面内 mip 顺序(与 FETexture::CreateInfo 约定一致)。
        /// 必须先完成 region/大小校验再录制命令:失败时不能给批次留下半条命令
        std::vector<VkBufferImageCopy>  regions;
        if (layerCount > 1 || mipLevels > 1)
        {
            const uint  bpp     =   FEFormatHelper::sizeOf(ci._format);
            const uint2 be      =   FEFormatHelper::blockExtent(ci._format);
            uint64      offset  =   0;
            uint        mipW    =   ci._width;
            uint        mipH    =   ci._height;
            for (uint layer = 0; layer < layerCount; ++layer)
            {
                mipW    =   ci._width;
                mipH    =   ci._height;
                for (uint mip = 0; mip < mipLevels; ++mip)
                {
                    VkBufferImageCopy   region      =   {};
                    region.bufferOffset                 =   offset;
                    region.imageSubresource.aspectMask  =   VK_IMAGE_ASPECT_COLOR_BIT;
                    region.imageSubresource.mipLevel    =   mip;
                    region.imageSubresource.baseArrayLayer  =   layer;
                    region.imageSubresource.layerCount  =   1;
                    region.imageExtent                  =   { mipW,mipH,1 };
                    regions.push_back(region);
                    const uint64    blocksX =   (uint64(mipW) + be.x - 1) / be.x;
                    const uint64    blocksY =   (uint64(mipH) + be.y - 1) / be.y;
                    offset  +=   blocksX * blocksY * bpp;
                    mipW    =   mipW > 1 ? mipW >> 1 : 1;
                    mipH    =   mipH > 1 ? mipH >> 1 : 1;
                }
            }
            if (offset > size)
            {
                LOG_ERR("VKUploader: image data too small (%llu > %llu)",(uint64)size,offset);
                return  false;
            }
        }
        else
        {
            VkBufferImageCopy   region      =   {};
            region.imageSubresource.aspectMask  =   VK_IMAGE_ASPECT_COLOR_BIT;
            region.imageSubresource.layerCount  =   1;
            region.imageExtent                  =   { ci._width,ci._height,1 };
            regions.push_back(region);
        }

        std::lock_guard<std::mutex> lock(_mutex);
        if (!ensureRecording())
            return  false;

        VkCommandBuffer cmd         =   (VkCommandBuffer)_recording->native();
        if (cmd == nullptr)
            return  false;

        /// UNDEFINED -> TRANSFER_DST_OPTIMAL
        VkImageSubresourceRange range   =   {};
        range.aspectMask                =   VK_IMAGE_ASPECT_COLOR_BIT;
        range.baseMipLevel              =   0;
        range.levelCount                =   mipLevels;
        range.baseArrayLayer            =   0;
        range.layerCount                =   layerCount;

        VkImageMemoryBarrier    barrier =   {};
        barrier.sType                   =   VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout               =   VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout               =   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcQueueFamilyIndex     =   VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex     =   VK_QUEUE_FAMILY_IGNORED;
        barrier.image                   =   (VkImage)image->native();
        barrier.subresourceRange        =   range;
        barrier.srcAccessMask           =   0;
        barrier.dstAccessMask           =   VK_ACCESS_TRANSFER_WRITE_BIT;

        vkCmdPipelineBarrier(cmd
                            ,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT
                            ,VK_PIPELINE_STAGE_TRANSFER_BIT
                            ,0,0,nullptr,0,nullptr,1,&barrier);

        vkCmdCopyBufferToImage(cmd
                            ,(VkBuffer)staging->native()
                            ,barrier.image
                            ,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
                            ,(uint32_t)regions.size(),regions.data());

        /// TRANSFER_DST_OPTIMAL -> SHADER_READ_ONLY_OPTIMAL
        barrier.oldLayout       =   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout       =   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcAccessMask   =   VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask   =   VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd
                            ,VK_PIPELINE_STAGE_TRANSFER_BIT
                            ,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
                            ,0,0,nullptr,0,nullptr,1,&barrier);

        _stagings.emplace_back(staging,size);
        /// 布局切换已录制,GPU 侧由渲染提交等待 timeline 值保证先后顺序
        image->setLayout(IL_SHADER_READ_ONLY_OPTIMAL);
        return  true;
    }

    uint64  VKUploader::flush()
    {
        poll();
        std::lock_guard<std::mutex> lock(_mutex);
        if (_recording == nullptr)
            return  0;
        if (_recording->end() != FEResult::ER_SUCCESS)
        {
            _recording  =   nullptr;
            _stagings.clear();
            return  0;
        }

        const uint64    value   =   ++_nextValue;
        VkCommandBuffer cmd     =   (VkCommandBuffer)_recording->native();
        VkSemaphore     sem     =   _timeline;
        VkTimelineSemaphoreSubmitInfo   timelineInfo    =   {};
        timelineInfo.sType                      =   VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
        timelineInfo.signalSemaphoreValueCount  =   1;
        timelineInfo.pSignalSemaphoreValues     =   &value;

        VkSubmitInfo    submitInfo  =   {};
        submitInfo.sType                =   VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.pNext                =   &timelineInfo;
        submitInfo.commandBufferCount   =   1;
        submitInfo.pCommandBuffers      =   &cmd;
        submitInfo.signalSemaphoreCount =   1;
        submitInfo.pSignalSemaphores    =   &sem;

        VkQueue queue   =   (VkQueue)_device.queueGraphic()->native();
        VkResult    submitResult;
        {
            /// 加载线程和渲染线程都会提交到同一 VkQueue,必须串行
            std::lock_guard<std::mutex> submitLock(_device.submitMutex());
            submitResult    =   vkQueueSubmit(queue,1,&submitInfo,nullptr);
        }
        if (submitResult != VK_SUCCESS)
        {
            LOG_ERR("VKUploader.flush: vkQueueSubmit failed");
            _recording  =   nullptr;
            _stagings.clear();
            return  0;
        }

        Batch   batch;
        batch.cmd       =   _recording;
        batch.stagings  =   std::move(_stagings);
        batch.value     =   value;
        _inflight.emplace_back(std::move(batch));
        _recording      =   nullptr;
        _stagings.clear();
        _committed.store(value);
        return  value;
    }

    void    VKUploader::poll()
    {
        if (_timeline == VK_NULL_HANDLE)
            return;
        uint64  done    =   0;
        if (vkGetSemaphoreCounterValue(_device.logicalDevice(),_timeline,&done) != VK_SUCCESS)
            return;
        std::lock_guard<std::mutex> lock(_mutex);
        /// 时间线水位是单调的:value <= done 的批次都已执行完,可安全回收
        while (!_inflight.empty() && _inflight.front().value <= done)
        {
            for (auto& staging : _inflight.front().stagings)
            {
                /// 每种尺寸最多缓存 8 个,避免渲染线程/加载线程长时间不释放占满内存
                auto&   pool    =   _freeStaging[staging.second];
                if (pool.size() < 8 && staging.first != nullptr)
                    pool.emplace_back(std::move(staging.first));
            }
            _inflight.pop_front();
        }
    }

    void    VKUploader::destroy()
    {
        if (_timeline == VK_NULL_HANDLE)
            return;
        /// 设备销毁前统一等待,保证在途批次与 staging 已无人使用
        _device.waitIdle();
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _inflight.clear();
            _stagings.clear();
            _freeStaging.clear();
            _recording  =   nullptr;
            _pool       =   nullptr;
        }
        vkDestroySemaphore(_device.logicalDevice(),_timeline,nullptr);
        _timeline   =   VK_NULL_HANDLE;
    }

    VKDevice::~VKDevice()
    {
        if (_destroyNotify) _destroyNotify(*this);

        /// 上传器必须先于命令池/设备释放:它持有在途 staging 与命令缓冲
        if (_uploader != nullptr)
        {
            _uploader->destroy();
            delete _uploader;
            _uploader   =   nullptr;
        }

        _graphicPool    =   nullptr;
        _computePool    =   nullptr;
        _transferPool   =   nullptr;

        _queueGraphic   =   nullptr;       
        _queueCompute   =   nullptr;
        _queueTransfer  =   nullptr;
        
        if (_logicalDevice)
        {
            vkDestroyDevice(_logicalDevice,nullptr);
        }
    }
    FEResult    VKDevice::create(const CreateInfo& cInfo)
    {
        auto    gpu     =   _renderSys.gpu(cInfo.deviceId);
        assert(gpu.isValid());
        if (!gpu.isValid())
            return  FEResult::ER_FAILED;
        _cInfo          =   cInfo;
        LOG_INF("VKDevice.create()");
        LOG_INF("GPU.name   =   %s",gpu.name.c_str());
        LOG_INF("GPU.type   =   %s",FERenderSystem::nameOf(gpu.type));
        LOG_INF("GPU.id     =   %s",gpu.gpuId.toString().c_str());
        
        _physicalDevice =  (VkPhysicalDevice)gpu.gpu;

        vkGetPhysicalDeviceProperties(_physicalDevice,       &_properties);
        vkGetPhysicalDeviceFeatures(_physicalDevice,         &_features);
        vkGetPhysicalDeviceMemoryProperties(_physicalDevice, &_memoryProperties);
        uint32_t    queueFamilyCount    =    0;
        vkGetPhysicalDeviceQueueFamilyProperties(_physicalDevice, &queueFamilyCount, nullptr);
        assert(queueFamilyCount > 0);
        _queueFamilyProperties.resize(queueFamilyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(_physicalDevice, &queueFamilyCount, _queueFamilyProperties.data());

        uint32_t extCount = 0;
        vkEnumerateDeviceExtensionProperties(_physicalDevice, nullptr, &extCount, nullptr);
        if (extCount > 0)
        {
            std::vector<VkExtensionProperties> extensions(extCount);
            if (vkEnumerateDeviceExtensionProperties(_physicalDevice, nullptr, &extCount, &extensions.front()) == VK_SUCCESS)
            {
                for (auto& ext : extensions)
                {
                    _supportedExtensions.push_back(ext.extensionName);
                }
            }
        } 
        for (auto var : needExtensions)
        {
            if (supportExtension(var) )
                _cInfo.extensions.push_back(var);
        }
        VkPhysicalDeviceFeatures supportedFeatures{};
        vkGetPhysicalDeviceFeatures(_physicalDevice, &supportedFeatures);

        if (supportedFeatures.wideLines)            
            _enabledFeatures.wideLines          =   supportedFeatures.wideLines;
        else
            _enabledFeatures.wideLines          =   VK_FALSE;   
        /// 点云按距离调整点大小(gl_PointSize>1)必须启用 largePoints，否则被钳制为 1 像素
        if (supportedFeatures.largePoints)
            _enabledFeatures.largePoints        =   supportedFeatures.largePoints;
        else
            _enabledFeatures.largePoints        =   VK_FALSE;
        if (supportedFeatures.multiDrawIndirect)    
            _enabledFeatures.multiDrawIndirect  =   supportedFeatures.multiDrawIndirect;
        else
            _enabledFeatures.multiDrawIndirect  =   VK_FALSE;

        // PPLL OIT 需要 fragment shader 能写 storage buffer
        if (supportedFeatures.fragmentStoresAndAtomics)
            _enabledFeatures.fragmentStoresAndAtomics = VK_TRUE;
        else
            LOG_INF("fragmentStoresAndAtomics not supported — OIT PPLL will not work");
        
        if(createLogicalDevice(_enabledFeatures,_cInfo.extensions,nullptr) != VK_SUCCESS)
            return  FEResult::ER_FAILED;
        _queueGraphic   =   queueGraphic();
        _queueCompute   =   queueCompute();
        _queueTransfer  =   queueTransfer();
        /// 上传器必须在任何纹理创建之前就绪:帧末统一提交本帧累积的贴图上传
        _uploader       =   nullptr;//new VKUploader(_ctx,*this);

        if (_createNotify)  _createNotify(*this);

        return  FEResult::ER_SUCCESS;
    }

    void    VKDevice::waitIdle()
    {
        if (_logicalDevice)
        {
            vkDeviceWaitIdle(_logicalDevice);
        }
    }

    void    VKDevice::destroy()
    {
        /// 上传器持有 staging(GPU 缓冲)与录制用命令缓冲,其析构要通过 _ctx.device()
        /// 取设备句柄。必须在 _ctx._device 被清空(触发 VKDevice 对象析构)之前释放,
        /// 否则这些资源析构时设备引用已为空,退出时会崩溃
        if (_uploader != nullptr)
            _uploader->destroy();
        waitIdle();
        FEDevice::destroy();
    }

    void    VKDevice::flushUploads()
    {
        if (_uploader != nullptr)
            _uploader->flush();
    }

    Fence   VKDevice::createFence()
    {
        LOG_DBG("VKRenderSystem.createFence");
        return  new VKFence(_ctx);
    }

    Semaphore   VKDevice::createSemaphore() 
    {
        LOG_DBG("VKRenderSystem.createSemaphore");
        return  new VKSemaphore(_ctx);
    }

    CMDPool     VKDevice::createCmdPool()   
    {
        LOG_DBG("VKRenderSystem.createCmdPool");
        return  new VKCmdPool(_ctx);
    }
    FBOPtr      VKDevice::createFrameBuffer() 
    {
        LOG_DBG("VKRenderSystem.createFrameBuffer");
        return  new VKFrameBuffer(_ctx);
    }
    Shader      VKDevice::createShader()      
    {
        LOG_DBG("VKRenderSystem.createShader");
        return  new VKShader(_ctx);
    }
    RenderPass  VKDevice::createRenderPass()  
    {
        LOG_DBG("VKRenderSystem.createRenderPass");
        return  new VKRenderPass(_ctx);
    }
    GPipeline   VKDevice::createGPipeline()   
    {
        LOG_DBG("VKRenderSystem.createGPipeline");
        return  new VKGPipeline(_ctx);
    }
    Pipeline    VKDevice::createCPipeline()   
    {
        LOG_DBG("VKRenderSystem.createCPipeline");
        return  new VKCPipeline(_ctx);
    }
    
    Swapchain   VKDevice::createSwapchain()        
    {
        LOG_DBG("VKRenderSystem.Swapchain");
        return  new VKSwapchain(_ctx);
    }
    GImage      VKDevice::createGImage()
    {
        LOG_DBG("VKRenderSystem.createGImage");
        return  new VKGImage(_ctx);
    }

    TexPtr      VKDevice::createTexture()
    {
        LOG_DBG("VKRenderSystem.createTexture");
        return  new VKTexture(_ctx);
    }

    FEImGuiBackend* VKDevice::createImGuiBackend()
    {
        LOG_DBG("VKRenderSystem.createImGuiBackend");
        return  new VKImGuiBackend(_ctx,*this);
    }

    uint        VKDevice::maxSampleCount() const
    {
        VkSampleCountFlags  mask    =   (_properties.limits.framebufferColorSampleCounts
                                    &   _properties.limits.framebufferDepthSampleCounts);
        if (mask & VK_SAMPLE_COUNT_16_BIT)  return  16;
        if (mask & VK_SAMPLE_COUNT_8_BIT)   return  8;
        if (mask & VK_SAMPLE_COUNT_4_BIT)   return  4;
        if (mask & VK_SAMPLE_COUNT_2_BIT)   return  2;
        return  1;
    }

    DSetLayout  VKDevice::createDSLayout()
   {
       LOG_DBG("VKRenderSystem.createDSLayout");
       return  new VKDSetLayout(_ctx);
   }
    DSetLayout  VKDevice::createDSLayoutFromShaders(const std::vector<Shader>& shaders)
   {
       std::vector<FEDSetBinding>        allBindings;
       std::map<uint32_t, FEDSetBinding> bindingMap;

       for (const auto& shader : shaders)
       {
           if (!shader) continue;
           const auto* pShader      =   shader.get();
           const auto* vkShader     =   static_cast<const VKShader*>(pShader);
           const auto& reflectData  =   vkShader->reflectData();

           for (const auto& binding : reflectData._bindings)
           {
               uint32_t key = binding._binding;
               auto it = bindingMap.find(key);
               if (it != bindingMap.end())
               {
                   it->second._stageFlags = (it->second._stageFlags | binding._stageFlags);
               }
               else
               {
                   bindingMap[key] = binding;
               }
           }
       }

       for (const auto& pair : bindingMap)
       {
           allBindings.push_back(pair.second);
       }

       std::sort(allBindings.begin(), allBindings.end(), [](const FEDSetBinding& a, const FEDSetBinding& b) {
           return a._binding < b._binding;
       });

       if (allBindings.empty())
           return nullptr;

       FEDSetLayout::CreateInfo info;
       info._bindings = allBindings;

       auto layout = new VKDSetLayout(_ctx);
       if (!layout->create(info))
       {
           delete layout;
           return nullptr;
       }
       return layout;
   }
    DSetPool    VKDevice::createDSetPool() 
   {
       LOG_DBG("VKRenderSystem.createDSetPool");
       return  new VKDSetPool(_ctx);
   }
    DSet        VKDevice::createDSet()   
   {
       LOG_DBG("VKRenderSystem.createDSet");
       return  new VKDSet(_ctx);
   }

    namespace
    {
        /// <summary>
        /// Vulkan 侧纹理描述符数组实现:自带 capacity + 描述符集/池 + 写锁,
        /// 只暴露创建/绑定/按槽位写入三个原子能力,不参与索引分配
        /// </summary>
        class   VKFETexIndexs :public FETexIndexs
        {
        public:
            /// <summary>
            /// 构造:引用计数从 0 开始,布局/池/集任一失败则留空,
            /// 调用方按 dset() == nullptr 判定失败并 decRef 回收
            /// </summary>
            /// <param name="device">所属设备</param>
            /// <param name="capacity">槽位总数</param>
            /// <param name="white">默认白图(全部槽位初始指向它)</param>
            VKFETexIndexs( VKDevice&  device
                               ,uint32      capacity
                               ,const TexPtr& white);
            /// <summary>
            /// 析构:释放描述符集/池/布局
            /// </summary>
            virtual ~VKFETexIndexs();
            /// <summary>
            /// 数组槽位总数
            /// </summary>
            /// <returns>槽位数量</returns>
            virtual uint32      capacity() const    override
            {
                return  _capacity;
            }
            /// <summary>
            /// 数组所在的描述符集
            /// </summary>
            /// <returns>描述符集</returns>
            virtual DSet        dset() const    override
            {
                return  _dset;
            }
            /// <summary>
            /// 从数组分配一个空闲槽位(空闲链优先,否则在末尾顺延;槽位 0 固定为默认白图)
            /// </summary>
            /// <returns>槽位号,数组占满时返回 0</returns>
            virtual uint32      alloc() const    override;
            /// <summary>
            /// 归还槽位:该槽位重新指向默认白图并进空闲链,可被后续分配复用
            /// </summary>
            /// <param name="slot">槽位号</param>
            virtual void        free(uint32 slot) const   override;
            /// <summary>
            /// 按槽位号写入纹理(内部持锁;纹理为空时该槽位指向默认白图)
            /// </summary>
            /// <param name="slot">槽位号</param>
            /// <param name="texture">目标纹理</param>
            /// <returns>true 表示写入成功</returns>
            virtual bool        write(uint32 slot,const TexPtr& texture) const    override;
        private:
            /// <summary>
            /// 按槽位号写入单个描述符(调用方已持锁)
            /// </summary>
            /// <param name="slot">槽位号</param>
            /// <param name="texture">目标纹理</param>
            /// <returns>true 表示写入成功</returns>
            bool                writeSlot(uint32 slot,const TexPtr& texture) const;
        private:
            /// <summary>
            /// 所属设备(取逻辑设备句柄与默认白图)
            /// </summary>
            VKDevice&               _device;
            /// <summary>
            /// 槽位总数
            /// </summary>
            uint32                  _capacity   =   0;
            /// <summary>
            /// 描述符数组的布局(更新后绑定,descriptor index 兼容)
            /// </summary>
            DSetLayout              _layout;
            /// <summary>
            /// 描述符集池
            /// </summary>
            DSetPool                _pool;
            /// <summary>
            /// 描述符集(材质绑定的目标)
            /// </summary>
            DSet                    _dset;
            /// <summary>
            /// 默认白图(槽位 0 与失效槽位固定指向它,创建数组时一并缓存)
            /// </summary>
            TexPtr                  _white;
            /// <summary>
            /// 可复用的空闲槽位号(分配时优先取用;槽位 0 固定为默认白图,永不入链)
            /// </summary>
            mutable std::vector<uint32>     _freeSlots;
            /// <summary>
            /// 当前已顺延占用的末尾槽位(含槽位 0;空闲链回收不影响它)
            /// </summary>
            mutable uint32                  _nextSlot   =   1;
            /// <summary>
            /// 数组写入串行锁(描述符写入必须与渲染提交互斥)
            /// </summary>
            mutable std::mutex              _mutex;
        };

        VKFETexIndexs::VKFETexIndexs( VKDevice&  device
                                                ,uint32      capacity
                                                ,const TexPtr& white)
            :_device(device)
            ,_capacity(capacity)
            ,_white(white)
        {
            if (_capacity == 0)
                return;
            /// 1. 布局: descriptor index 布局(更新后绑定), 与管线反射出的同 set 布局一致
            _layout =   _device.createDSLayout();
            if (_layout == nullptr)
                return;
            FEDSetLayout::CreateInfo    layoutCI;
            layoutCI._setNumber             =   BINDLESS_TEX_SET;
            layoutCI._descriptorIndexing    =   true;
            FEDSetBinding   bind            =   {};
            bind._set                       =   (uint16_t)BINDLESS_TEX_SET;
            bind._binding                   =   (uint16_t)BINDLESS_TEX_BINDING;
            bind._descriptorType            =   DT_COMBINED_IMAGE_SAMPLER;
            bind._descriptorCount           =   (uint16_t)_capacity;
            /// 阶段标志必须与管线布局反射出的同一 set 完全一致(全部图形阶段),
            /// 否则两者不兼容,材质绑定该描述符集会被校验层拒绝
            bind._stageFlags                =   ST_VERTEX_BIT
                                            |   ST_TESSELLATION_CONTROL_BIT
                                            |   ST_TESSELLATION_EVALUATION_BIT
                                            |   ST_GEOMETRY_BIT
                                            |   ST_FRAGMENT_BIT;
            bind._name                      =   BINDLESS_TEX_NAME;
            layoutCI._bindings.push_back(bind);
            if (!_layout->create(layoutCI))
            {
                _device.ctx().log().error("bindless: create descriptor set layout failed");
                _layout =   nullptr;
                return;
            }
            /// 2. 池与集
            _pool   =   _device.createDSetPool();
            if (_pool == nullptr)
                return;
            FEDSetPool::CreateInfo  poolCI;
            poolCI._layouts =   {_layout};
            poolCI._maxSets =   1;
            if (!_pool->create(poolCI))
            {
                _device.ctx().log().error("bindless: create descriptor pool failed");
                _pool   =   nullptr;
                return;
            }
            _dset   =   _device.createDSet();
            if (_dset == nullptr)
                return;
            FEDSet::CreateInfo  setCI;
            setCI._layout           =   _layout;
            setCI._pool             =   _pool;
            setCI._set              =   (uint)BINDLESS_TEX_SET;
            if (!_dset->create(setCI))
            {
                _device.ctx().log().error("bindless: create descriptor set failed");
                _dset   =   nullptr;
                return;
            }
            /// 3. 全部槽位先指向默认白图:索引 0 与已释放索引都得到安全采样值
            if (_white != nullptr)
            {
                std::vector<VkDescriptorImageInfo>  infos;
                VKTexture*  pWhite  =   dynamic_cast<VKTexture*>(_white.get());
                if (pWhite != nullptr && pWhite->sampler() != nullptr && pWhite->native() != nullptr)
                {
                    infos.resize(_capacity);
                    for (auto& info : infos)
                    {
                        info.sampler        =   pWhite->sampler();
                        info.imageView      =   (VkImageView)pWhite->native();
                        info.imageLayout    =   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    }
                    VkWriteDescriptorSet    wds =   {};
                    wds.sType               =   VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                    wds.dstSet              =   (VkDescriptorSet)_dset->native();
                    wds.dstBinding          =   BINDLESS_TEX_BINDING;
                    wds.dstArrayElement     =   0;
                    wds.descriptorCount     =   _capacity;
                    wds.descriptorType      =   VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                    wds.pImageInfo          =   infos.data();
                    vkUpdateDescriptorSets(_device.logicalDevice(),1,&wds,0,nullptr);
                }
            }
            _device.ctx().log().infor("texture index array ready (set=%d, capacity=%d)",BINDLESS_TEX_SET,_capacity);
        }

        VKFETexIndexs::~VKFETexIndexs()
        {
            /// 设备句柄销毁前: waitIdle 已在 VKDevice::destroy 完成,
            /// 这里只需释放描述符集/池/布局,不再回取设备
            _dset   =   nullptr;
            _pool   =   nullptr;
            _layout =   nullptr;
        }

        bool    VKFETexIndexs::writeSlot(uint32 slot,const TexPtr& texture) const
        {
            if (_dset == nullptr || slot >= _capacity)
                return  false;
            /// 纹理为空或视图不可用时回落到默认白图,保证槽位始终指向有效描述符
            TexPtr  target  =   texture;
            if (target == nullptr || target->image() == nullptr)
                target      =   _white;
            VKTexture*  pTexture    =   dynamic_cast<VKTexture*>(target.get());
            if (pTexture == nullptr || pTexture->sampler() == nullptr || pTexture->native() == nullptr)
                return  false;
            VkDescriptorImageInfo   info    =   {};
            info.sampler        =   pTexture->sampler();
            info.imageView      =   (VkImageView)pTexture->native();
            info.imageLayout    =   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            VkWriteDescriptorSet    wds =   {};
            wds.sType               =   VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            wds.dstSet              =   (VkDescriptorSet)_dset->native();
            wds.dstBinding          =   BINDLESS_TEX_BINDING;
            wds.dstArrayElement     =   slot;
            wds.descriptorCount     =   1;
            wds.descriptorType      =   VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            wds.pImageInfo          =   &info;
            vkUpdateDescriptorSets(_device.logicalDevice(),1,&wds,0,nullptr);
            return  true;
        }

        bool    VKFETexIndexs::write(uint32 slot,const TexPtr& texture) const
        {
            std::lock_guard<std::mutex> lock(_mutex);
            return  writeSlot(slot,texture);
        }
        uint32  VKFETexIndexs::alloc() const
        {
            std::lock_guard<std::mutex> lock(_mutex);
            if (!_freeSlots.empty())
            {
                const   uint32   slot    =   _freeSlots.back();
                _freeSlots.pop_back();
                return  slot;
            }
            /// 空闲链为空: 在末尾顺延;槽位 0 固定为默认白图,分配从 1 开始
            const   uint32   slot       =   _nextSlot;
            if (slot >= _capacity)
            {
                _device.ctx().log().error("bindless texture array exhausted (capacity %d)",_capacity);
                return  0;
            }
            _nextSlot   =   slot + 1;
            return  slot;
        }
        void    VKFETexIndexs::free(uint32 slot) const
        {
            if (slot == 0)
                return;
            std::lock_guard<std::mutex> lock(_mutex);
            /// 槽位重新指向默认白图:仍持有该索引的旧帧数据不会读到已销毁的视图
            writeSlot(slot,nullptr);
            _freeSlots.push_back(slot);
        }
    }

    TexIndexs   VKDevice::createTextureIndexArray(uint32 capacity)
    {
        if (!_descriptorIndexing || capacity == 0)
            return  nullptr;
        /// 默认白图在加锁前解析:取默认纹理要走设备缓存,不能在数组写锁内进入
        const   TexPtr  white   =   defaultTexture(DEFAULT_TEX_WHITE);
        /// FEReference 侵入式计数:裸指针构造即 +1,失败时手动 decRef 回收
        VKFETexIndexs*    raw =   new VKFETexIndexs(*this,capacity,white);
        if (raw == nullptr || raw->dset() == nullptr)
        {
            delete  raw;
            return  nullptr;
        }
        return  TexIndexs(raw);
    }

    uint32  VKDevice::textureIndexArrayLimit() const
    {
        return  BINDLESS_TEX_CAPACITY;
    }

    void    VKDevice::destroyTextureIndexArray(const TexIndexs& array)
    {
        UNUSED(array);
        /// 数组对象由智能指针析构回收,设备侧无需额外动作
    }

    VBO         VKDevice::createVBO() 
    {
        LOG_DBG("VKRenderSystem.createVBO");
        return  new VKGPUBuffer(_ctx,BufferUsage::VERTEX_BUFFER_BIT);
    }
    IBO         VKDevice::createIBO()
    {
        LOG_DBG("VKRenderSystem.createIBO");
        return  new VKGPUBuffer(_ctx,BufferUsage::INDEX_BUFFER_BIT);
    }
    UBO         VKDevice::createUBO() 
    {
        LOG_DBG("VKRenderSystem.createUBO");
        return  new VKGPUBuffer(_ctx,BufferUsage::UNIFORM_BUFFER_BIT);
    }
    ITO         VKDevice::createITO() 
    {
        LOG_DBG("VKRenderSystem.createITO");
        return  new VKGPUBuffer(_ctx,BufferUsage::INDIRECT_BUFFER_BIT);
    }

    SBO         VKDevice::createSBO() 
    {
        LOG_DBG("VKRenderSystem.createSBO");
        return  new VKGPUBuffer(_ctx,BufferUsage::STORAGE_BUFFER_BIT);
    }
    
    GPUBuffer   VKDevice::createFromBuffer(const void* pData,uint64 length) 
    {
        assert(length != 0  && pData != nullptr);
        if (length == 0 || pData == nullptr)
            return  nullptr;
        LOG_DBG("VKRenderSystem.createUBO");
        GPUBuffer   object  =  new VKGPUBuffer(_ctx,BufferUsage::TRANSFER_SRC_BIT);
        FEGPUBuffer::CreateInfo cInfo;
        cInfo._bufUsages    =   TRANSFER_SRC_BIT;
        cInfo._memUsages    =   HOST_VISIBLE_BIT;
        cInfo._length       =   length;
        if(object->create(cInfo))
        {
            object->update(pData,length,0);
            return  object;
        }
        LOG_ERR("VKGPUBuffer.create return false");
        return  nullptr;
    }

    bool    VKDevice::readbackImage(GImage image,void* dst,uint64 size,Frame frame)
    {
        if (image == nullptr || dst == nullptr || size == 0)
            return  false;
        const auto&     imgInfo =   image->cInfo();
        const uint64    need    =   uint64(imgInfo._width) * uint64(imgInfo._height)
                                    * uint64(FEFormatHelper::sizeOf(imgInfo._format));
        if (need == 0 || size < need)
        {
            LOG_ERR("VKDevice.readbackImage: size mismatch (%llu < %llu)",size,need);
            return  false;
        }
        if (_logicalDevice == nullptr || _graphicPool == nullptr || _queueGraphic == nullptr)
            return  false;

        /// 1. 主机可见 staging buffer(拷贝目标),HOST_COHERENT 无需额外 invalidate
        GPUBuffer   staging =   new VKGPUBuffer(_ctx,BufferUsage::TRANSFER_DST_BIT);
        FEGPUBuffer::CreateInfo bInfo   =   {};
        bInfo._length       =   need;
        bInfo._bufUsages    =   TRANSFER_DST_BIT;
        bInfo._memUsages    =   HOST_VISIBLE_BIT | HOST_COHERENT_BIT;
        if (!staging->create(bInfo))
            return  false;

        /// 2. 一次性命令缓冲:布局切换 -> copy(布局由下一次 beginRender 反切)
        VkCommandPool   cmdPool =   (VkCommandPool)_graphicPool->native();
        VkCommandBufferAllocateInfo cmdAI   =   {};
        cmdAI.sType                 =   VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cmdAI.commandPool           =   cmdPool;
        cmdAI.level                 =   VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cmdAI.commandBufferCount    =   1;
        VkCommandBuffer cmd =   nullptr;
        {
            std::lock_guard<std::mutex> lock(_cmdPoolMutex);
            if (vkAllocateCommandBuffers(_logicalDevice,&cmdAI,&cmd) != VK_SUCCESS)
                return  false;
        }

        VkCommandBufferBeginInfo beginInfo  =   {};
        beginInfo.sType                     =   VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        beginInfo.flags                     =   VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_CHECK_RESULT(vkBeginCommandBuffer(cmd,&beginInfo));

        VkImage     nativeImage =   (VkImage)image->native();
        VkImageMemoryBarrier barrier    =   {};
        barrier.sType                   =   VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.srcQueueFamilyIndex     =   VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex     =   VK_QUEUE_FAMILY_IGNORED;
        barrier.image                   =   nativeImage;
        barrier.subresourceRange        =   {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        barrier.oldLayout               =   system2Native(imgInfo._layout);
        barrier.newLayout               =   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        barrier.srcAccessMask           =   VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        barrier.dstAccessMask           =   VK_ACCESS_TRANSFER_READ_BIT;
        vkCmdPipelineBarrier(cmd
                            ,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT
                            ,VK_PIPELINE_STAGE_TRANSFER_BIT
                            ,0,0,nullptr,0,nullptr,1,&barrier);

        VkBufferImageCopy   region  =   {};
        region.imageSubresource     =   {VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        region.imageExtent          =   {imgInfo._width,imgInfo._height,1};
        vkCmdCopyImageToBuffer(cmd
                            ,nativeImage
                            ,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                            ,(VkBuffer)staging->native()
                            ,1,&region);

        /// 反切布局放到下一次 beginRender 里完成(图形队列),
        /// 避免在传输队列上使用 COLOR_ATTACHMENT 阶段导致的校验告警
        VK_CHECK_RESULT(vkEndCommandBuffer(cmd));

        /// 3. 提交到图形队列并等待(命令池来自图形队列族,支持 ALL_COMMANDS 阶段)。
        /// 回读是本帧对该图像的首个使用,必须等待 acquire 信号量,
        /// 否则布局切换会早于呈现引擎真正释放图像(校验层 02207;
        /// 这也意味着与上一帧呈现内容的竞争);等待后信号量即被消费,
        /// 主渲染提交不再重复等待它(见 FEFrame::_acquireConsumed)
        VkQueue     queue   =   (VkQueue)queueGraphic()->native();
        VkSemaphore acquireSem  =   (frame != nullptr && frame->_semPresentComplete && !frame->_acquireConsumed)
                                    ? (VkSemaphore)frame->_semPresentComplete->native()
                                    : VK_NULL_HANDLE;
        VkPipelineStageFlags    waitStage   =   VK_PIPELINE_STAGE_TRANSFER_BIT;
        VkSubmitInfo submitInfo =   {};
        submitInfo.sType                =   VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.commandBufferCount   =   1;
        submitInfo.pCommandBuffers      =   &cmd;
        if (acquireSem != VK_NULL_HANDLE)
        {
            submitInfo.waitSemaphoreCount   =   1;
            submitInfo.pWaitSemaphores      =   &acquireSem;
            submitInfo.pWaitDstStageMask    =   &waitStage;
        }
        {
            std::lock_guard<std::mutex> lock(_submitMutex);
            VK_CHECK_RESULT(vkQueueSubmit(queue,1,&submitInfo,nullptr));
            VK_CHECK_RESULT(vkQueueWaitIdle(queue));
        }
        if (acquireSem != VK_NULL_HANDLE)
            frame->_acquireConsumed =   true;

        {
            std::lock_guard<std::mutex> lock(_cmdPoolMutex);
            vkFreeCommandBuffers(_logicalDevice,cmdPool,1,&cmd);
        }

        /// 4. 映射并拷贝到调用者缓冲
        bool    result  =   false;
        void*   pData   =   staging->lock(need,0);
        if (pData)
        {
            std::memcpy(dst,pData,(size_t)need);
            staging->unlock();
            /// 布局停留在 TRANSFER_SRC,下一帧 beginRender 会自行切回 COLOR_ATTACHMENT
            image->setLayout(IL_TRANSFER_SRC_OPTIMAL);
            result  =   true;
        }
        staging =   nullptr;
        return  result;
    }

    uint32      VKDevice::getMemoryType(uint32_t typeBits, VkMemoryPropertyFlags properties, VkBool32 *memTypeFound) const
    {
        for (uint32_t i = 0; i < _memoryProperties.memoryTypeCount; i++)
        {
            if ((typeBits & 1) == 1)
            {
                if ((_memoryProperties.memoryTypes[i].propertyFlags & properties) == properties)
                {
                    if (memTypeFound)
                    {
                        *memTypeFound = true;
                    }
                    return i;
                }
            }
            typeBits >>= 1;
        }

        if (memTypeFound)
        {
            *memTypeFound = false;
            return 0;
        }
        else
        {
            throw std::runtime_error("Could not find a matching memory type");
        }
    }

    uint32      VKDevice::getQueueFamilyIndex(VkQueueFlags queueFlags) const
    {
        // Dedicated queue for compute
        // Try to find a queue family index that supports compute but not graphics
        if ((queueFlags & VK_QUEUE_COMPUTE_BIT) == queueFlags)
        {
            for (uint32_t i = 0; i < static_cast<uint32_t>(_queueFamilyProperties.size()); i++)
            {
                if ((_queueFamilyProperties[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && ((_queueFamilyProperties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0))
                {
                    return i;
                }
            }
        }

        // Dedicated queue for transfer
        // Try to find a queue family index that supports transfer but not graphics and compute
        if ((queueFlags & VK_QUEUE_TRANSFER_BIT) == queueFlags)
        {
            for (uint32_t i = 0; i < static_cast<uint32_t>(_queueFamilyProperties.size()); i++)
            {
                if ((_queueFamilyProperties[i].queueFlags & VK_QUEUE_TRANSFER_BIT) 
                && ((_queueFamilyProperties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0) 
                && ((_queueFamilyProperties[i].queueFlags & VK_QUEUE_COMPUTE_BIT)  == 0))
                {
                    return i;
                }
            }
        }

        // For other queue types or if no separate compute queue is present, return the first one to support the requested flags
        for (uint32_t i = 0; i < static_cast<uint32_t>(_queueFamilyProperties.size()); i++)
        {
            if ((_queueFamilyProperties[i].queueFlags & queueFlags) == queueFlags)
            {
                return i;
            }
        }
        throw std::runtime_error("Could not find a matching queue family index");
    }

    uint32      VKDevice::getMemoryTypeIndex(uint32_t typeBits, VkMemoryPropertyFlags properties)
    {
        for (uint32_t i = 0; i < _memoryProperties.memoryTypeCount; i++)
        {
            if ((typeBits & 1) == 1)
            {
                if ((_memoryProperties.memoryTypes[i].propertyFlags & properties) == properties)
                {
                    return i;
                }
            }
            typeBits >>= 1;
        }

        throw "Could not find a suitable memory type!";
    }

    VkResult    VKDevice::createLogicalDevice(DeviceFeatures enabledFeatures, const PCSTRs& enabledExtensions, void* pNextChain, bool useSwapChain, VkQueueFlags requestedQueueTypes)
    {            
        std::vector<VkDeviceQueueCreateInfo> queueCreateInfos{};

        const float defaultQueuePriority(0.0f);

        /// Graphics queue
        if (requestedQueueTypes & VK_QUEUE_GRAPHICS_BIT)
        {
            _queueFamilyIndices.graphics =   getQueueFamilyIndex(VK_QUEUE_GRAPHICS_BIT);
            VkDeviceQueueCreateInfo queueInfo   =   {};
            queueInfo.sType             =   VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            queueInfo.queueFamilyIndex  =   _queueFamilyIndices.graphics;
            queueInfo.queueCount        =   1;
            queueInfo.pQueuePriorities  =   &defaultQueuePriority;
            queueCreateInfos.push_back(queueInfo);
        }
        else
        {
            _queueFamilyIndices.graphics =   0;
        }
        /// Dedicated compute queue
        if (requestedQueueTypes & VK_QUEUE_COMPUTE_BIT)
        {
            _queueFamilyIndices.compute      =   getQueueFamilyIndex(VK_QUEUE_COMPUTE_BIT);
            if (_queueFamilyIndices.compute != _queueFamilyIndices.graphics)
            {
                // If compute family index differs, we need an additional queue create info for the compute queue
                VkDeviceQueueCreateInfo queueInfo   =   {};
                queueInfo.sType             =   VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
                queueInfo.queueFamilyIndex  =   _queueFamilyIndices.compute;
                queueInfo.queueCount        =   1;
                queueInfo.pQueuePriorities  =   &defaultQueuePriority;
                queueCreateInfos.push_back(queueInfo);
            }
        }
        else
        {
            _queueFamilyIndices.compute  =   _queueFamilyIndices.graphics;
        }
        /// Dedicated transfer queue
        if (requestedQueueTypes & VK_QUEUE_TRANSFER_BIT)
        {
            _queueFamilyIndices.transfer     =   getQueueFamilyIndex(VK_QUEUE_TRANSFER_BIT);
            if ((_queueFamilyIndices.transfer != _queueFamilyIndices.graphics) && (_queueFamilyIndices.transfer != _queueFamilyIndices.compute))
            {
                VkDeviceQueueCreateInfo queueInfo   =   {};
                queueInfo.sType             =   VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
                queueInfo.queueFamilyIndex  =   _queueFamilyIndices.transfer;
                queueInfo.queueCount        =   1;
                queueInfo.pQueuePriorities  =   &defaultQueuePriority;
                queueCreateInfos.push_back(queueInfo);
            }
        }
        else if(_queueFamilyIndices.transfer == _queueFamilyIndices.graphics)
            _queueFamilyIndices.transfer =   _queueFamilyIndices.graphics;
        else if(_queueFamilyIndices.transfer == _queueFamilyIndices.compute)
            _queueFamilyIndices.transfer =   _queueFamilyIndices.compute;
        else
            _queueFamilyIndices.transfer =   _queueFamilyIndices.graphics;

        PCSTRs  deviceExtensions(enabledExtensions);
        if (useSwapChain)
            deviceExtensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        /// OIT: 几何趟（0 attachment）中复用带 color attachment 的普通管线需要此特性
        bool    unusedAttachmentsSupported  =   supportExtension(VK_EXT_DYNAMIC_RENDERING_UNUSED_ATTACHMENTS_EXTENSION_NAME);
        VkPhysicalDeviceDynamicRenderingUnusedAttachmentsFeaturesEXT    unusedAttachmentsFeatures    =   {};
        /// 查询线光栅化特性的详细支持情况
        bool    lineRasterizationSupported  =   supportExtension(VK_EXT_LINE_RASTERIZATION_EXTENSION_NAME);
        VkPhysicalDeviceLineRasterizationFeaturesEXT    lineFeatures    =   {};
        

        lineFeatures.sType  =   VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES_EXT;
        lineFeatures.pNext  =   nullptr;
        if(lineRasterizationSupported)
        {
            VkPhysicalDeviceFeatures2 features2{};
            features2.sType     =   VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            features2.pNext     =   &lineFeatures;
            vkGetPhysicalDeviceFeatures2(_physicalDevice, &features2);

            lineRasterizationSupported  =   lineFeatures.stippledRectangularLines ||  lineFeatures.stippledBresenhamLines || lineFeatures.stippledSmoothLines;
        }

        VkDeviceCreateInfo deviceCreateInfo =   {};
        deviceCreateInfo.sType                  =   VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        deviceCreateInfo.queueCreateInfoCount   =   static_cast<uint32_t>(queueCreateInfos.size());
        deviceCreateInfo.pQueueCreateInfos      =   queueCreateInfos.data();
        deviceCreateInfo.pEnabledFeatures       =   &enabledFeatures;

        // If a pNext(Chain) has been passed, we need to add it to the device creation info
        VkPhysicalDeviceFeatures2                           physicalDeviceFeatures2     =   {};
        VkPhysicalDeviceExtendedDynamicState3FeaturesEXT    dynamicState3Features       =   {};
        VkPhysicalDeviceDynamicRenderingFeatures            dynamicRenderingFeatures    =   {};

        if (pNextChain) 
        {
            physicalDeviceFeatures2.sType       =   VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            physicalDeviceFeatures2.features    =   enabledFeatures;
            physicalDeviceFeatures2.pNext       =   pNextChain;
            deviceCreateInfo.pEnabledFeatures   =   nullptr;
            deviceCreateInfo.pNext              =   &physicalDeviceFeatures2;
        }
        else
        {
            dynamicState3Features.sType         =   VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT;
            dynamicState3Features.pNext         =   nullptr;

            /// 根据需求启用功能，例如启用动态设置多边形模式和光栅化采样数
            dynamicState3Features.extendedDynamicState3PolygonMode          =   VK_TRUE;          
            /// 对应 vkCmdSetPolygonModeEXT[reference:9]
            dynamicState3Features.extendedDynamicState3RasterizationSamples =   VK_TRUE; 
            deviceCreateInfo.pNext              =   &dynamicState3Features;

            
            dynamicRenderingFeatures.sType              =   VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES_KHR;
            dynamicRenderingFeatures.pNext              =   nullptr;
            dynamicRenderingFeatures.dynamicRendering   =   VK_TRUE;

            dynamicState3Features.pNext                 =   &dynamicRenderingFeatures;
        }
        // OIT: 几何趟复用普通管线（colorAttachmentCount=1 的管线画进 0-attachment rendering）
        // 需要 dynamicRenderingUnusedAttachments 特性；支持的设备同时启用扩展 + 特性
        if (unusedAttachmentsSupported)
        {
            deviceExtensions.push_back(VK_EXT_DYNAMIC_RENDERING_UNUSED_ATTACHMENTS_EXTENSION_NAME);
            unusedAttachmentsFeatures.sType                             =   VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_UNUSED_ATTACHMENTS_FEATURES_EXT;
            unusedAttachmentsFeatures.pNext                             =   nullptr;
            unusedAttachmentsFeatures.dynamicRenderingUnusedAttachments =   VK_TRUE;
        }
        if (lineRasterizationSupported)
        {
            // lineFeatures 挂在链尾（dynamicRendering 或 unusedAttachments 之后）
            if (unusedAttachmentsSupported)
            {
                unusedAttachmentsFeatures.pNext                         =   &lineFeatures;
                dynamicRenderingFeatures.pNext                          =   &unusedAttachmentsFeatures;
            }
            else
            {
                dynamicRenderingFeatures.pNext                          =   &lineFeatures;
            }
            lineFeatures.pNext                                          =   nullptr;
        }
        else if (unusedAttachmentsSupported)
        {
            dynamicRenderingFeatures.pNext                              =   &unusedAttachmentsFeatures;
        }
#if (defined(VK_USE_PLATFORM_IOS_MVK) || defined(VK_USE_PLATFORM_MACOS_MVK) || defined(VK_USE_PLATFORM_METAL_EXT)) && defined(VK_KHR_portability_subset)
        // SRS - When running on iOS/macOS with MoltenVK and VK_KHR_portability_subset is defined and supported by the device, enable the extension
        if (extensionSupported(VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME))
        {
            deviceExtensions.push_back(VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME);
        }
#endif
        /// push descriptor 策略:默认自动(支持则启用),可用环境变量强制切换
        ///   FE_PUSH_DESCRIPTOR=auto (默认) / on (强制,不支持时回退) / off (关闭)
        {
            const   char*   modeText    =   std::getenv("FE_PUSH_DESCRIPTOR");
            if (modeText != nullptr)
            {
                if (_stricmp(modeText,"off") == 0 || strcmp(modeText,"0") == 0)
                    _pushMode   =   2;
                else if (_stricmp(modeText,"on") == 0 || strcmp(modeText,"1") == 0)
                    _pushMode   =   1;
                else
                    _pushMode   =   0;
            }
            const   bool    supported   =   extensionSupported(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);
            if (_pushMode == 2)
            {
                _pushDescriptor =   false;
                LOG_DBG("push descriptor: off (FE_PUSH_DESCRIPTOR=off)");
            }
            else if (supported)
            {
                _pushDescriptor =   true;
                deviceExtensions.push_back(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);
                LOG_DBG("push descriptor: enabled%s",_pushMode == 1 ? " (forced)" : " (auto)");
            }
            else if (_pushMode == 1)
            {
                LOG_WAR("push descriptor: forced by FE_PUSH_DESCRIPTOR=on but unsupported, fallback to descriptor sets");
            }
        }
        /// Vulkan 1.2 drawIndirectCount: vkCmdDrawIndirectCount / vkCmdDrawIndexedIndirectCount
        /// 的前提特性。1.2+ 设备上该特性默认未启用,不显式打开时校验层会报
        /// "drawIndirectCount must be enabled to call this command"
        VkPhysicalDeviceVulkan12Features    vulkan12Features  =   {};
        vulkan12Features.sType          =   VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        vulkan12Features.pNext          =   nullptr;
        bool    drawIndirectCountSupported  =   false;
        bool    timelineSemaphoreSupported  =   false;
        if (_properties.apiVersion >= VK_API_VERSION_1_2)
        {
            /// descriptor index 特性与 Vulkan1.2 特性同链查询:
            /// bindless 纹理数组要求着色器能按非一致索引取样,
            /// 并且允许描述符集处于绑定期时改写其中的单个元素
            VkPhysicalDeviceDescriptorIndexingFeatures  indexingQuery  =   {};
            indexingQuery.sType     =   VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES;
            indexingQuery.pNext     =   nullptr;
            vulkan12Features.pNext  =   &indexingQuery;
            VkPhysicalDeviceFeatures2   queryFeatures2  =   {};
            queryFeatures2.sType    =   VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            queryFeatures2.pNext    =   &vulkan12Features;
            vkGetPhysicalDeviceFeatures2(_physicalDevice,&queryFeatures2);
            drawIndirectCountSupported  =   vulkan12Features.drawIndirectCount == VK_TRUE;
            timelineSemaphoreSupported  =   vulkan12Features.timelineSemaphore  == VK_TRUE;
            /// 运行期改写槽位 + 非一致索引取样同时可用才启用 bindless
            _descriptorIndexing =   indexingQuery.shaderSampledImageArrayNonUniformIndexing   == VK_TRUE
                                &&  indexingQuery.descriptorBindingSampledImageUpdateAfterBind == VK_TRUE;
            vulkan12Features.shaderSampledImageArrayNonUniformIndexing      =   _descriptorIndexing ? VK_TRUE : VK_FALSE;
            vulkan12Features.descriptorBindingSampledImageUpdateAfterBind   =   _descriptorIndexing ? VK_TRUE : VK_FALSE;
            vulkan12Features.pNext  =   nullptr;
        }
        if (!_descriptorIndexing)
            LOG_WAR("descriptor index unsupported: texture descriptor array disabled");
        /// 上传器依赖 timeline semaphore 表达"本批上传完成"的水位
        vulkan12Features.timelineSemaphore  =   timelineSemaphoreSupported ? VK_TRUE : VK_FALSE;
        _timelineSemaphore                  =   timelineSemaphoreSupported;
        if (drawIndirectCountSupported || timelineSemaphoreSupported || _descriptorIndexing)
        {
            /// 挂到链首,避免与后续追加的 line/unusedAttachments 链尾逻辑纠缠
            vulkan12Features.pNext  =   const_cast<void*>(deviceCreateInfo.pNext);
            deviceCreateInfo.pNext  =   &vulkan12Features;
        }
        else
        {
            LOG_WAR("drawIndirectCount not supported,GPU 裁剪的间接绘制将不可用");
        }
        if (!timelineSemaphoreSupported)
            LOG_WAR("timelineSemaphore not supported,纹理上传回退到同步提交");
        if (deviceExtensions.size() > 0)
        {
            for (auto enabledExtension : deviceExtensions)
            {
                if (!extensionSupported(enabledExtension)) 
                {
                    std::cerr << "Enabled device extension \"" << enabledExtension << "\" is not present at device level\n";
                }
            }
            deviceCreateInfo.enabledExtensionCount      =   (uint32_t)deviceExtensions.size();
            deviceCreateInfo.ppEnabledExtensionNames    =   deviceExtensions.data();
        }
        _enabledFeatures    =   enabledFeatures;
        VkResult result     =   vkCreateDevice(_physicalDevice, &deviceCreateInfo, nullptr, &_logicalDevice);
        if (result != VK_SUCCESS) 
        {
            return result;
        }
        _graphicPool    =   createCmdPool();
        _computePool    =   createCmdPool();
        _transferPool   =   createCmdPool();
        /// 设备扩展命令必须通过 vkGetDeviceProcAddr 取函数指针(加载器不导出)
        if (_pushDescriptor)
        {
            _fnPushDescriptor   =   (PFN_vkCmdPushDescriptorSetKHR)
                                    vkGetDeviceProcAddr(_logicalDevice,"vkCmdPushDescriptorSetKHR");
            if (_fnPushDescriptor == nullptr)
                _pushDescriptor =   false;
        }

        _graphicPool    ->create({_queueFamilyIndices.graphics});
        _computePool    ->create({_queueFamilyIndices.compute});
        _transferPool   ->create({_queueFamilyIndices.transfer});

        return result;
    }

    VkFormat    VKDevice::getSupportedDepthFormat(bool checkSamplingSupport)
    {
        VkFormats   depthFormats    = 
        { 
            VK_FORMAT_D32_SFLOAT_S8_UINT, 
            VK_FORMAT_D32_SFLOAT, 
            VK_FORMAT_D24_UNORM_S8_UINT, 
            VK_FORMAT_D16_UNORM_S8_UINT, 
            VK_FORMAT_D16_UNORM 
        };
        for (auto& format : depthFormats)
        {
            VkFormatProperties formatProperties;
            vkGetPhysicalDeviceFormatProperties(_physicalDevice, format, &formatProperties);
            if (formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
            {
                if (checkSamplingSupport) 
                {
                    if (!(formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT))
                    {
                        continue;
                    }
                }
                return format;
            }
        }
        throw std::runtime_error("Could not find a matching depth format");
    }

    Queue       VKDevice::queueGraphic()
    {
        if (_queueGraphic == nullptr)
        {
            VkQueue vkQ     =   nullptr;
            vkGetDeviceQueue(_logicalDevice, _queueFamilyIndices.graphics, 0, &vkQ);
            assert(vkQ != nullptr);
            _queueGraphic  =   new VKQueue(_ctx,vkQ);
        }
        
        return  _queueGraphic;
    }
    Queue       VKDevice::queueCompute()
    {
        if (_queueCompute == nullptr)
        {
            VkQueue vkQ     =   nullptr;
            vkGetDeviceQueue(_logicalDevice, _queueFamilyIndices.compute, 0, &vkQ);
            assert(vkQ != nullptr);
            _queueCompute  =   new VKQueue(_ctx,vkQ);
        }

        return  _queueCompute;
    }

    Queue       VKDevice::queueTransfer()
    {
        if (_queueTransfer == nullptr)
        {
            VkQueue vkQ     =   nullptr;
            vkGetDeviceQueue(_logicalDevice, _queueFamilyIndices.transfer, 0, &vkQ);
            assert(vkQ != nullptr);
            _queueTransfer  =   new VKQueue(_ctx,vkQ);
        }
        return  _queueTransfer;
    };

    void    VKDevice::initializeImageToShaderReadable(GImage img)
    {
        if (img == nullptr || img->native() == nullptr)
            return;
        if (_graphicPool == nullptr || _queueGraphic == nullptr)
            return;

        auto    vkImg   =   (VkImage)img->native();
        const auto& info =   img->cInfo();

        /// 从 VKCmdPool 拿 VkCommandPool
        auto*   vkPool  =   dynamic_cast<VKCmdPool*>(_graphicPool.get());
        if (vkPool == nullptr)
            return;
        auto    pool    =   (VkCommandPool)vkPool->native();
        auto    queue   =   (VkQueue)_queueGraphic->native();

        /// 1. 分配临时 cmd buffer
        VkCommandBufferAllocateInfo allocInfo   =   {};
        allocInfo.sType                         =   VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocInfo.commandPool                   =   pool;
        allocInfo.level                         =   VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocInfo.commandBufferCount            =   1;
        VkCommandBuffer     cmd                 =   VK_NULL_HANDLE;
        if (vkAllocateCommandBuffers(_logicalDevice, &allocInfo, &cmd) != VK_SUCCESS)
            return;

        /// 2. record:全链 UNDEFINED -> SHADER_READ_ONLY barrier
        VkCommandBufferBeginInfo beginInfo  =   {};
        beginInfo.sType                     =   VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        vkBeginCommandBuffer(cmd, &beginInfo);

        VkImageMemoryBarrier    barrier     =   {};
        barrier.sType                       =   VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout                   =   VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout                   =   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcQueueFamilyIndex         =   VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex         =   VK_QUEUE_FAMILY_IGNORED;
        barrier.image                       =   vkImg;
        barrier.subresourceRange.aspectMask =   VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.baseMipLevel   =   0;
        barrier.subresourceRange.levelCount     =   info._mips;
        barrier.subresourceRange.baseArrayLayer  =   0;
        barrier.subresourceRange.layerCount      =   info._layer == 0 ? 1 : info._layer;
        barrier.srcAccessMask               =   0;
        barrier.dstAccessMask               =   VK_ACCESS_SHADER_READ_BIT;

        vkCmdPipelineBarrier(cmd,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            0, 0, nullptr, 0, nullptr, 1, &barrier);

        vkEndCommandBuffer(cmd);

        /// 3. submit + wait + free
        VkSubmitInfo    submitInfo  =   {};
        submitInfo.sType            =   VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.commandBufferCount = 1;
        submitInfo.pCommandBuffers  =   &cmd;
        {
            std::lock_guard<std::mutex> lock(_submitMutex);
            vkQueueSubmit(queue, 1, &submitInfo, VK_NULL_HANDLE);
            vkQueueWaitIdle(queue);
        }
        {
            std::lock_guard<std::mutex> lock(_cmdPoolMutex);
            vkFreeCommandBuffers(_logicalDevice, pool, 1, &cmd);
        }

        /// 4. 引擎侧同步
        img->setLayout(IL_SHADER_READ_ONLY_OPTIMAL);
    }

}
