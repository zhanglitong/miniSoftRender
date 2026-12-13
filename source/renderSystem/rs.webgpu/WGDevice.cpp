#include    "WGDevice.h"
#include    "WGRenderSystem.h"
#include    "WGCmdBuffer.h"
#include    "WGQueue.h"
#include    "WGFrameBuffer.h"
#include    "WGShader.h"
#include    "WGRenderPass.h"
#include    "WGPipeline.h"
#include    "WGCPipeline.h"
#include    "WGSwapchain.h"
#include    "WGGImage.h"
#include    "WGGImageView.h"
#include    "WGTexture.h"
#include    "WGCmdPool.h"
#include    "WGDSet.h"
#include    "WGDSetLayout.h"
#include    "WGDSetPool.h"
#include    "WGFence.h"
#include    "WGSemaphore.h"
#include    "WGGPUBuffer.h"

namespace   FE
{
    // WebGPU validation/device-lost 鍥炶皟锛屾妸閿欒淇℃伅鎵撳埌 stdout
    static void wgUncapturedErrorCb(WGPUDevice const* device,WGPUErrorType type,WGPUStringView msg,void* ud1,void* ud2)
    {
        (void)device; (void)ud1; (void)ud2;
        const char* typeStr = "Unknown";
        switch (type)
        {
        case WGPUErrorType_Validation:       typeStr = "Validation";       break;
        case WGPUErrorType_OutOfMemory:     typeStr = "OutOfMemory";       break;
        case WGPUErrorType_Internal:        typeStr = "Internal";           break;
        case WGPUErrorType_Unknown:         typeStr = "Unknown";           break;
        default: break;
        }
        printf("[WGPU UncapturedError][%s] %.*s\n",typeStr,(int)msg.length,msg.data ? msg.data : "");
        fflush(stdout);
    }

    static void wgDeviceLostCb(WGPUDevice const* device,WGPUDeviceLostReason reason,WGPUStringView msg,void* ud1,void* ud2)
    {
        (void)device; (void)ud1; (void)ud2;
        printf("[WGPU DeviceLost][reason=%d] %.*s\n",(int)reason,(int)msg.length,msg.data ? msg.data : "");
        fflush(stdout);
    }

    WGDevice::~WGDevice()
    {
        if (_destroyNotify) _destroyNotify(*this);

        _graphicPool =   nullptr;
        _computePool =   nullptr;
        _transferPool =   nullptr;

        _queueGraphic =   nullptr;
        _queueCompute =   nullptr;
        _queueTransfer =   nullptr;

        if (_nativeDevice)
        {
            wgpuDeviceDestroy(_nativeDevice);
            _nativeDevice =   nullptr;
        }
    }

    FEResult WGDevice::create(const CreateInfo& cInfo)
    {
        auto gpu = _renderSys.gpu(cInfo.deviceId);
        assert(gpu.isValid());
        if (!gpu.isValid())
            return FEResult::ER_FAILED;
        _cInfo =   cInfo;
        LOG_INF("WGDevice.create()");
        LOG_INF("GPU.name = %s",gpu.name.c_str());
        LOG_INF("GPU.type = %s",FERenderSystem::nameOf(gpu.type));

        _gpuInfo            =   gpu;
        WGPUAdapter adapter =   (WGPUAdapter)gpu.gpu;
        if (!adapter)
            return FEResult::ER_FAILED;

        // Query adapter features to enable PassthroughShaders for SPIR-V passthrough
        // Also request Depth32FloatStencil8 feature for depth-stencil textures
        // VertexWritableStorage: required when vertex shader accesses storage buffer
        // Immediates: WebGPU 原生 push_constant 等价物(var<immediate>),
        //             用于替代此前用 uniform buffer 模拟 push constant 的方案。
        WGPUFeatureName requiredFeatures[8] =
        {
            (WGPUFeatureName)0x00030036,  // PassthroughShaders
            WGPUFeatureName_Depth32FloatStencil8,
            (WGPUFeatureName)0x00030005,  // VertexWritableStorage
            (WGPUFeatureName)WGPUNativeFeature_Immediates,
            /// Float32Filterable:让 32 位浮点纹理(如 HDR 环境立方体贴图 RGBA32F)
            /// 可被线性采样。WebGPU 核心里该格式不可过滤,若不开启,"float 采样类型 +
            /// 过滤采样器"的组合在创建 bind group 时会校验失败(PBR 环境图依赖线性采样)。
            /// 仅在 adapter 支持时请求,避免其不支持时设备请求整体失败。
            WGPUFeatureName_Float32Filterable,
            /// MultiDrawIndirectCount:绘制条数由 GPU 缓冲区决定
            /// (drawArray/IndexedIndirectCount 依赖该特性)
            (WGPUFeatureName)WGPUNativeFeature_MultiDrawIndirectCount
        };
        uint32_t    featureCount    =   4;
        _hasFloat32Filterable   =   wgpuAdapterHasFeature(adapter,WGPUFeatureName_Float32Filterable) != 0;
        if (_hasFloat32Filterable)
        {
            LOG_INF("WGDevice: Float32Filterable support = true");
            requiredFeatures[featureCount ++]   =   WGPUFeatureName_Float32Filterable;
        }
        else
        {
            LOG_WAR("WGDevice: Float32Filterable support = false (HDR float 纹理不可线性采样)");
        }

        /// 仅 adapter 支持时请求,否则设备请求会整体失败
        bool    hasMultiDrawIndirectCount   =   wgpuAdapterHasFeature(adapter,(WGPUFeatureName)WGPUNativeFeature_MultiDrawIndirectCount) != 0;
        if (hasMultiDrawIndirectCount)
        {
            LOG_INF("WGDevice: MultiDrawIndirectCount support = true");
            requiredFeatures[featureCount ++]   =   (WGPUFeatureName)WGPUNativeFeature_MultiDrawIndirectCount;
        }
        else
        {
            LOG_WAR("WGDevice: MultiDrawIndirectCount support = false (draw*IndirectCount 不可用)");
        }

        /// 间接绘制的 firstInstance 用于选择实例组(实例数据按组偏移存放)。
        /// WebGPU 默认要求间接命令的 firstInstance == 0,不开启该特性时
        /// 非 0 firstInstance 的整批命令会被丢弃(画面全黑)
        bool    hasIndirectFirstInstance    =   wgpuAdapterHasFeature(adapter,WGPUFeatureName_IndirectFirstInstance) != 0;
        if (hasIndirectFirstInstance)
        {
            LOG_INF("WGDevice: IndirectFirstInstance support = true");
            requiredFeatures[featureCount ++]   =   WGPUFeatureName_IndirectFirstInstance;
        }
        else
        {
            LOG_WAR("WGDevice: IndirectFirstInstance support = false (间接绘制 firstInstance 必须为 0)");
        }

        /// 顶点格式 float16x2(float16x4)在 WebGPU 中要求 shader-f16 特性,
        /// 倾斜摄影管线用 R16G16_FLOAT 存储纹理坐标;仅 adapter 支持时请求
        bool    hasShaderF16    =   wgpuAdapterHasFeature(adapter,WGPUFeatureName_ShaderF16) != 0;
        if (hasShaderF16)
        {
            LOG_INF("WGDevice: ShaderF16 support = true");
            requiredFeatures[featureCount ++]   =   WGPUFeatureName_ShaderF16;
        }
        else
        {
            LOG_WAR("WGDevice: ShaderF16 support = false (half 顶点格式不可用)");
        }

        /// 请求 immediate data 上限。PointData 布局为 _mvp(mat4,64)+2*u32,
        /// sizeof=80,这里预留到 128 以容纳后续扩展。仅显式设置需要的字段,
        /// 其余保持 WGPU_LIMIT_U32_UNDEFINED(由实现回退到默认值)。
        WGPULimits requiredLimits =   WGPU_LIMITS_INIT;
        requiredLimits.maxImmediateSize   =   128;
        /// OIT 链表等大型 SSBO(如 29M 节点 × 16B ≈ 450MB)超过 WebGPU 默认
        /// 的 256MB maxBufferSize / 128MB maxStorageBufferBindingSize,
        /// 直接用 adapter 实际上限覆盖这两项,其余保持默认
        WGPULimits adapterLimits =   WGPU_LIMITS_INIT;
        if (wgpuAdapterGetLimits(adapter,&adapterLimits) == WGPUStatus_Success)
        {
            requiredLimits.maxBufferSize                =   adapterLimits.maxBufferSize;
            requiredLimits.maxStorageBufferBindingSize  =   adapterLimits.maxStorageBufferBindingSize;
            LOG_INF("WGDevice limits: maxBufferSize=%llu maxStorageBufferBindingSize=%llu",
                    (unsigned long long)adapterLimits.maxBufferSize,
                    (unsigned long long)adapterLimits.maxStorageBufferBindingSize);
        }

        WGPUDeviceDescriptor deviceDesc = {};
        deviceDesc.nextInChain              =   nullptr;
        deviceDesc.label                    =   { "Device",6 };
        deviceDesc.requiredFeatureCount     =   featureCount;
        deviceDesc.requiredFeatures         =   requiredFeatures;
        deviceDesc.requiredLimits           =   &requiredLimits;
        deviceDesc.defaultQueue             =   {};
        deviceDesc.defaultQueue.nextInChain =   nullptr;
        deviceDesc.defaultQueue.label       =   { "Default Queue",13 };

        // 鍦?DeviceDescriptor 閲屾敞鍐?validation/device-lost 鍥炶皟
        deviceDesc.deviceLostCallbackInfo.nextInChain =   nullptr;
        deviceDesc.deviceLostCallbackInfo.mode        =   WGPUCallbackMode_AllowProcessEvents;
        deviceDesc.deviceLostCallbackInfo.callback     =   wgDeviceLostCb;
        deviceDesc.deviceLostCallbackInfo.userdata1   =   nullptr;
        deviceDesc.deviceLostCallbackInfo.userdata2   =   nullptr;

        deviceDesc.uncapturedErrorCallbackInfo.nextInChain =   nullptr;
        deviceDesc.uncapturedErrorCallbackInfo.callback    =   wgUncapturedErrorCb;
        deviceDesc.uncapturedErrorCallbackInfo.userdata1   =   nullptr;
        deviceDesc.uncapturedErrorCallbackInfo.userdata2   =   nullptr;

        struct DeviceRequestResult
        {
            WGPUDevice device;
        };

        auto deviceCallback = [](WGPURequestDeviceStatus status,WGPUDevice device,WGPUStringView message,void* userdata1,void* userdata2) 
        {
            (void)message;
            (void)userdata1;
            (void)userdata2;
            if (status == WGPURequestDeviceStatus_Success)
            {
                auto* result = static_cast<DeviceRequestResult*>(userdata1);
                result->device = device;
            }
        };

        DeviceRequestResult deviceResult;
        WGPURequestDeviceCallbackInfo callbackInfo = {};
        callbackInfo.nextInChain    =   nullptr;
        callbackInfo.callback       =   deviceCallback;
        callbackInfo.userdata1      =   &deviceResult;
        callbackInfo.userdata2      =   nullptr;

        wgpuAdapterRequestDevice(adapter,&deviceDesc,callbackInfo);

        _nativeDevice =   deviceResult.device;

        // Check device features
        if (_nativeDevice)
        {
            WGPUSupportedFeatures supportedFeatures = {};
            wgpuDeviceGetFeatures(_nativeDevice, &supportedFeatures);
            _hasPassthroughShaders = false;
            bool hasDepth32Stencil = false;
            bool hasImmediates = false;
            printf("wgpu device features count=%zu\n", supportedFeatures.featureCount);
            for (size_t i = 0; i < supportedFeatures.featureCount; i++)
            {
                printf("  feature[%zu] = 0x%08X\n", i, (unsigned)supportedFeatures.features[i]);
                if (supportedFeatures.features[i] == (WGPUFeatureName)0x00030036)
                {
                    _hasPassthroughShaders = true;
                }
                if (supportedFeatures.features[i] == WGPUFeatureName_Depth32FloatStencil8)
                {
                    hasDepth32Stencil = true;
                }
                if (supportedFeatures.features[i] == (WGPUFeatureName)WGPUNativeFeature_Immediates)
                {
                    hasImmediates = true;
                }
            }
            printf("wgpu device has PassthroughShaders(0x00030036): %s\n", _hasPassthroughShaders ? "YES" : "NO");
            printf("wgpu device has Depth32FloatStencil8: %s\n", hasDepth32Stencil ? "YES" : "NO");
            printf("wgpu device has Immediates(0x00030001): %s\n", hasImmediates ? "YES" : "NO");
            fflush(stdout);
        }
        if (!_nativeDevice)
            return FEResult::ER_FAILED;

        _queue =   wgpuDeviceGetQueue(_nativeDevice);

        _graphicPool    =   createCmdPool();
        _computePool    =   _graphicPool;
        _transferPool   =   _graphicPool;

        if (_createNotify) _createNotify(*this);

        return FEResult::ER_SUCCESS;
    }

    void WGDevice::waitIdle()
    {
        if (_nativeDevice)
        {
            wgpuDevicePoll(_nativeDevice,true,nullptr);
        }
    }

    Fence WGDevice::createFence()
    {
        LOG_DBG("WGDevice.createFence");
        return new WGFence(_ctx);
    }

    Semaphore WGDevice::createSemaphore()
    {
        LOG_DBG("WGDevice.createSemaphore");
        return new WGSemaphore(_ctx);
    }

    CMDPool WGDevice::createCmdPool()
    {
        LOG_DBG("WGDevice.createCmdPool");
        return new WGCmdPool(_ctx);
    }

    FBOPtr WGDevice::createFrameBuffer()
    {
        LOG_DBG("WGDevice.createFrameBuffer");
        return new WGFrameBuffer(_ctx);
    }

    Shader WGDevice::createShader()
    {
        LOG_DBG("WGDevice.createShader");
        return new WGShader(_ctx);
    }

    RenderPass  WGDevice::createRenderPass()
    {
        LOG_DBG("WGDevice.createRenderPass");
        return new WGRenderPass(_ctx);
    }

    GPipeline   WGDevice::createGPipeline()
    {
        LOG_DBG("WGDevice.createGPipeline");
        return new WGPipeline(_ctx); 
    }
    Pipeline    WGDevice::createCPipeline()
    {
        LOG_DBG("WGDevice.createCPipeline");
        return  new WGCPipeline(_ctx);
    }

    Swapchain WGDevice::createSwapchain()
    {
        LOG_DBG("WGDevice.createSwapchain");
        return new WGSwapchain(_ctx);
    }

    GImage WGDevice::createGImage()
    {
        LOG_DBG("WGDevice.createGImage");
        return new WGGImage(_ctx);
    }

    TexPtr WGDevice::createTexture()
    {
        LOG_DBG("WGDevice.createTexture");
        return new WGTexture(_ctx);
    }

    DSetLayout WGDevice::createDSLayout()
    {
        LOG_DBG("WGDevice.createDSLayout");
        return new WGDSetLayout(_ctx);
    }

    DSetLayouts WGDevice::createDSLayoutFromShaders(const std::vector<Shader>& shaders)
    {
        /// set -> (binding -> 合并后的 binding);每个 set 对应一个 bind group layout
        std::map<uint32_t,std::map<uint32_t,FEDSetBinding>> setMaps;

        for (const auto& shader : shaders)
        {
            if (!shader) continue;
            const auto* pShader = shader.get();
            const auto* wgShader = static_cast<const WGShader*>(pShader);
            const auto& reflectData = wgShader->reflectData();

            for (const auto& binding : reflectData._bindings)
            {
                auto&   bindingMap  =   setMaps[binding._set];
                uint32_t key        =   binding._binding;
                auto    it          =   bindingMap.find(key);
                if (it != bindingMap.end())
                {
                    it->second._stageFlags = (it->second._stageFlags | binding._stageFlags);
                }
                else
                {
                    FEDSetBinding setBinding;
                    setBinding._set             = (uint16_t)binding._set;
                    setBinding._binding         = binding._binding;
                    setBinding._descriptorType  = binding._descriptorType;
                    setBinding._descriptorCount = 1;
                    setBinding._stageFlags      = binding._stageFlags;
                    setBinding._name            = binding._name;
                    setBinding._typeName        = binding._typeName;
                    bindingMap[key]             = setBinding;
                }
            }
        }

        if (setMaps.empty())
            return {};

        DSetLayouts     layouts;
        const uint32_t  maxSet  =   setMaps.rbegin()->first;
        layouts.resize(maxSet + 1);
        for (auto& pair : setMaps)
        {
            std::vector<FEDSetBinding>  allBindings;
            for (auto& bindPair : pair.second)
                allBindings.push_back(bindPair.second);

            std::sort(allBindings.begin(),allBindings.end(),[](const FEDSetBinding& a,const FEDSetBinding& b) {
                return a._binding < b._binding;
            });

            FEDSetLayout::CreateInfo info;
            info._setNumber =   pair.first;
            info._bindings  =   allBindings;

            auto layout = new WGDSetLayout(_ctx);
            if (!layout->create(info))
            {
                delete layout;
                continue;
            }
            layouts[pair.first] =   layout;
        }
        /// 空槽补空布局:缺失的 group 仍需要布局对象占位
        for (uint32_t i = 0; i < layouts.size(); ++i)
        {
            if (layouts[i] != nullptr)
                continue;
            FEDSetLayout::CreateInfo info;
            info._setNumber =   i;
            auto layout = new WGDSetLayout(_ctx);
            if (layout->create(info))
                layouts[i]  =   layout;
            else
                delete layout;
        }
        return layouts;
    }

    DSetPool WGDevice::createDSetPool()
    {
        LOG_DBG("WGDevice.createDSetPool");
        return new WGDSetPool(_ctx);
    }

    DSet WGDevice::createDSet()
    {
        LOG_DBG("WGDevice.createDSet");
        return new WGDSet(_ctx);
    }

    VBO WGDevice::createVBO()
    {
        LOG_DBG("WGDevice.createVBO");
        return new WGGPUBuffer(_ctx,BufferUsage::VERTEX_BUFFER_BIT);
    }

    IBO WGDevice::createIBO()
    {
        LOG_DBG("WGDevice.createIBO");
        return new WGGPUBuffer(_ctx,BufferUsage::INDEX_BUFFER_BIT);
    }

    UBO WGDevice::createUBO()
    {
        LOG_DBG("WGDevice.createUBO");
        return new WGGPUBuffer(_ctx,BufferUsage::UNIFORM_BUFFER_BIT);
    }

    ITO WGDevice::createITO()
    {
        LOG_DBG("WGDevice.createITO");
        return new WGGPUBuffer(_ctx,BufferUsage::INDIRECT_BUFFER_BIT);
    }

    SBO WGDevice::createSBO()
    {
        LOG_DBG("WGDevice.createSBO");
        return new WGGPUBuffer(_ctx,BufferUsage::STORAGE_BUFFER_BIT);
    }

    GPUBuffer WGDevice::createFromBuffer(const void* pData,uint64 length)
    {
        assert(length != 0 && pData != nullptr);
        if (length == 0 || pData == nullptr)
            return nullptr;
        LOG_DBG("WGDevice.createFromBuffer");
        auto object = new WGGPUBuffer(_ctx,BufferUsage::TRANSFER_SRC_BIT);
        FEGPUBuffer::CreateInfo cInfo;
        cInfo._bufUsages =   TRANSFER_SRC_BIT;
        cInfo._memUsages =   HOST_VISIBLE_BIT;
        cInfo._length =   length;
        if (object->create(cInfo))
        {
            object->update(pData,length,0);
            return object;
        }
        LOG_ERR("WGGPUBuffer.create return false");
        return nullptr;
    }

    Queue WGDevice::queueGraphic()
    {
        if (_queueGraphic == nullptr)
        {
            _queueGraphic =   new WGQueue(_ctx,_queue);
        }
        return _queueGraphic;
    }

    Queue WGDevice::queueCompute()
    {
        if (_queueCompute == nullptr)
        {
            _queueCompute =   new WGQueue(_ctx,_queue);
        }
        return _queueCompute;
    }

    Queue WGDevice::queueTransfer()
    {
        if (_queueTransfer == nullptr)
        {
            _queueTransfer =   new WGQueue(_ctx,_queue);
        }
        return _queueTransfer;
    }

    WGPUTextureFormat WGDevice::getWGPUTextureFormat(FEFormat format) const
    {
        switch (format)
        {
        case FMT_R8_UNORM:              return WGPUTextureFormat_R8Unorm;
        case FMT_R8_UINT:               return WGPUTextureFormat_R8Uint;
        case FMT_R8_SINT:               return WGPUTextureFormat_R8Sint;
        case FMT_R16_FLOAT:             return WGPUTextureFormat_R16Float;
        case FMT_R16_UINT:              return WGPUTextureFormat_R16Uint;
        case FMT_R16_SINT:              return WGPUTextureFormat_R16Sint;
        case FMT_R32_FLOAT:             return WGPUTextureFormat_R32Float;
        case FMT_R32_UINT:              return WGPUTextureFormat_R32Uint;
        case FMT_R32_SINT:              return WGPUTextureFormat_R32Sint;

        case FMT_R8G8_UNORM:            return WGPUTextureFormat_RG8Unorm;
        case FMT_R8G8_UINT:             return WGPUTextureFormat_RG8Uint;
        case FMT_R8G8_SINT:             return WGPUTextureFormat_RG8Sint;
        case FMT_R16G16_FLOAT:          return WGPUTextureFormat_RG16Float;
        case FMT_R32G32_FLOAT:          return WGPUTextureFormat_RG32Float;
        case FMT_R32G32_UINT:           return WGPUTextureFormat_RG32Uint;
        case FMT_R32G32_SINT:           return WGPUTextureFormat_RG32Sint;

        case FMT_R8G8B8A8_UNORM:        return WGPUTextureFormat_RGBA8Unorm;
        case FMT_R8G8B8A8_SRGB:         return WGPUTextureFormat_RGBA8UnormSrgb;
        case FMT_R8G8B8A8_UINT:         return WGPUTextureFormat_RGBA8Uint;
        case FMT_R8G8B8A8_SINT:         return WGPUTextureFormat_RGBA8Sint;
        case FMT_R16G16B16A16_FLOAT:    return WGPUTextureFormat_RGBA16Float;
        case FMT_R32G32B32A32_FLOAT:    return WGPUTextureFormat_RGBA32Float;
        case FMT_R32G32B32A32_UINT:     return WGPUTextureFormat_RGBA32Uint;
        case FMT_R32G32B32A32_SINT:     return WGPUTextureFormat_RGBA32Sint;

        case FMT_B8G8R8A8_UNORM:        return WGPUTextureFormat_BGRA8Unorm;
        case FMT_B8G8R8A8_SRGB:         return WGPUTextureFormat_BGRA8UnormSrgb;

        case FMT_A2B10G10R10_UNORM:     return WGPUTextureFormat_RGB10A2Unorm;
        case FMT_A2B10G10R10_UINT:      return WGPUTextureFormat_RGB10A2Uint;

        case FMT_D16_UNORM:             return WGPUTextureFormat_Depth16Unorm;
        case FMT_D32_UNORM:             return WGPUTextureFormat_Depth32Float;
        case FMT_D32_S8_UNORM:          return WGPUTextureFormat_Depth32FloatStencil8;

        default:                        return WGPUTextureFormat_Undefined;
        }
    }
}
