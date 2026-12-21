#pragma     once
#include    <atomic>
#include    <deque>
#include    <map>
#include    <mutex>
#include    "graphic/FEDevice.h"
#include    "graphic/FECmdPool.h"
#include    "graphic/FETexture.h"
#include    "FEVulkan.h"

namespace   FE
{
    class   VKRenderSystem;
    class   VKDevice;
    class   VKTexture;

    using   DeviceProperties        =   VkPhysicalDeviceProperties;
    using   DeviceFeatures          =   VkPhysicalDeviceFeatures;
    using   MemoryProperties        =   VkPhysicalDeviceMemoryProperties;
    using   QueueFamilyProperties   =   std::vector<VkQueueFamilyProperties>;
    using   VkFormats               =   std::vector<VkFormat>;

    /// <summary>
    /// GPU 上传器:把一帧内所有贴图 copy 汇总成一个命令缓冲、一次提交，
    /// 用 timeline semaphore 的递增值表达"本批上传完成"。
    /// - 帧末 flush:一次性 vkQueueSubmit,不再 per-texture 队列等待/设备全等;
    /// - 渲染提交:等待该 timeline 值(GPU 侧同步,CPU 不阻塞);
    /// - 帧首 poll:vkGetSemaphoreCounterValue 非阻塞回收已完成的 staging/命令缓冲。
    /// </summary>
    class   VKUploader
    {
    public:
        VKUploader(FEContext& ctx,VKDevice& device);
        ~VKUploader();
        /// <summary>
        /// timeline semaphore 是否可用(设备不支持时回退到同步上传)
        /// </summary>
        bool        valid() const
        {
            return  _timeline    !=   VK_NULL_HANDLE;
        }
        /// <summary>
        /// 最近一次提交的时间线值(渲染提交需要等待它)
        /// </summary>
        uint64      committed() const
        {
            return  _committed.load();
        }
        /// <summary>
        /// 时间线信号量句柄
        /// </summary>
        VkSemaphore timeline() const
        {
            return  _timeline;
        }
        /// <summary>
        /// 记录一次纹理上传(数据写入 staging 并录制 copy),由帧末 flush 统一提交
        /// </summary>
        /// <param name="texture">目标纹理</param>
        /// <param name="data">像素数据</param>
        /// <param name="size">数据字节数</param>
        /// <returns>false 表示不支持或录制失败,调用方应回退同步上传</returns>
        bool        enqueueImage(VKTexture& texture,const void* data,uint64 size);
        /// <summary>
        /// 帧末提交本批上传,返回本次时间线值(无上传时返回 0)
        /// </summary>
        uint64      flush();
        /// <summary>
        /// 非阻塞回收已完成批次(staging/命令缓冲)
        /// </summary>
        void        poll();
        /// <summary>
        /// 等待所有上传完成并释放资源(设备销毁前调用)
        /// </summary>
        void        destroy();
    protected:
        /// <summary>
        /// 一批上传:命令缓冲 + staging + 完成时间线值
        /// </summary>
        struct  Batch
        {
            CMDPtr              cmd;
            /// staging 与原始尺寸配对,完成后按尺寸回收到池中复用
            std::vector<std::pair<GPUBuffer,uint64>>    stagings;
            uint64              value   =   0;
        };
        /// <summary>
        /// 确保有正在录制的命令缓冲
        /// </summary>
        bool        ensureRecording();
        /// <summary>
        /// 取一个同尺寸的空闲 staging 并写入数据;无空闲时返回空
        /// </summary>
        GPUBuffer   acquireStaging(const void* data,uint64 size);
    protected:
        FEContext&              _ctx;
        VKDevice&               _device;
        VkSemaphore             _timeline   =   VK_NULL_HANDLE;
        std::atomic<uint64>     _committed  =   {0};
        uint64                  _nextValue  =   0;
        CMDPool                 _pool;
        CMDPtr                  _recording;
        /// 当前批次正在使用的 staging(尺寸, 缓冲)
        std::vector<std::pair<GPUBuffer,uint64>>    _stagings;
        /// 按尺寸分类的空闲 staging 池:复用可避免每张贴图一次 vkAllocateMemory
        std::map<uint64,std::vector<GPUBuffer>>     _freeStaging;
        std::deque<Batch>       _inflight;
        std::mutex              _mutex;
    };

    class   VKDevice :public FEDevice
    {
        friend  class   VKUploader;
    public:
        VKRenderSystem& _renderSys;
    public:
        VKDevice(FEContext& ctx,VKRenderSystem& renderSys)
            :FEDevice(ctx)
            ,_renderSys(renderSys)
        {}

        VKDevice(const VKDevice& other)
            :FEDevice(other)
            ,_renderSys(other._renderSys)
        {}

        virtual ~VKDevice();
        
        inline  auto&       renderSystem() const
        {
            return  _renderSys;
        }
        inline  auto        physicalDevice() const
        {
            return  _physicalDevice;
        }
        inline  auto        logicalDevice() const
        {
            return  _logicalDevice;
        }
        virtual FEResult    create(const CreateInfo& cInfo) override;

        virtual Queue       queueGraphic()      override;
        virtual Queue       queueCompute()      override;
        virtual Queue       queueTransfer()     override;

        virtual void        waitIdle()          override;
        /// <summary>
        /// 释放设备自持的 GPU 资源(上传器 staging/命令缓冲)。
        /// 必须在上下文清空设备引用之前调用:这些资源的析构需要访问设备
        /// </summary>
        virtual void        destroy()           override;
        /// <summary>
        /// 帧末提交本帧累积的纹理上传(一次 vkQueueSubmit,不等待完成)
        /// </summary>
        virtual void        flushUploads()      override;
        /// <summary>
        /// 上传器(可能为空:设备初始化失败时)
        /// </summary>
        VKUploader*         uploader() const
        {
            return  _uploader;
        }
        /// <summary>
        /// 是否支持 push descriptor(VK_KHR_push_descriptor)
        /// </summary>
        bool                pushDescriptorSupported() const override
        {
            return  _pushDescriptor && _fnPushDescriptor != nullptr;
        }
        /// <summary>
        /// push descriptor 策略:0=自动 1=强制 2=关闭(FE_PUSH_DESCRIPTOR 环境变量)
        /// </summary>
        int                 pushDescriptorMode() const override
        {
            return  _pushMode;
        }
        /// <summary>
        /// push descriptor 命令入口(扩展函数经 vkGetDeviceProcAddr 加载)
        /// </summary>
        PFN_vkCmdPushDescriptorSetKHR pushDescriptorCmd() const
        {
            return  _fnPushDescriptor;
        }
        /// <summary>
        /// 同一 VkQueue 的提交/呈现必须串行(Vulkan 只要求对象级同步)
        /// </summary>
        std::mutex&         submitMutex()
        {
            return  _submitMutex;
        }
        /// <summary>
        /// 同一 VkCommandPool 的分配/释放必须串行
        /// </summary>
        std::mutex&         cmdPoolMutex()
        {
            return  _cmdPoolMutex;
        }
        virtual Fence       createFence()       override;
        virtual Semaphore   createSemaphore()   override;

        virtual CMDPool     createCmdPool()     override;
        virtual FBOPtr      createFrameBuffer() override;
        virtual Shader      createShader()      override;
        virtual RenderPass  createRenderPass()  override;
        virtual GPipeline   createGPipeline()   override;
        virtual Pipeline    createCPipeline()   override;
        virtual Swapchain   createSwapchain()   override;
        virtual GImage      createGImage()      override;
        /// <summary>
        /// 无头离屏渲染使用 sRGB 颜色目标,与窗口交换链保持一致的线性输出约定
        /// </summary>
        virtual FEFormat    offscreenColorFormat() const override
        {
            return  FMT_R8G8B8A8_SRGB;
        }
        virtual TexPtr      createTexture()     override;
        virtual bool        readbackImage(GImage image,void* dst,uint64 size) override;
        virtual FEImGuiBackend* createImGuiBackend() override;
        /// <summary>
        /// 物理设备支持的最大采样数(MSAA),颜色/深度取样交集
        /// </summary>
        virtual uint        maxSampleCount() const override;

        virtual DSetLayout  createDSLayout()    override;
        DSetLayout          createDSLayoutFromShaders(const std::vector<Shader>& shaders);
        virtual DSetPool    createDSetPool()    override;
        virtual DSet        createDSet()        override;
        /// <summary>
        /// 是否启用 descriptor index(bindless)纹理调度
        /// </summary>
        virtual bool        supportTextureIndex() const override
        {
            return  _descriptorIndexing;
        }
        virtual uint32      acquireTextureIndex(const TexPtr& texture)  override;
        virtual bool        releaseTextureIndex(uint32 index)           override;
        virtual bool        refreshTextureIndex(uint32 index,const TexPtr& texture) override;
        virtual DSet        textureIndexSet() const override
        {
            return  _bindlessSet;
        }

        virtual VBO         createVBO()         override;
        virtual IBO         createIBO()         override;
        virtual UBO         createUBO()         override;
        virtual ITO         createITO()         override;
        virtual SBO         createSBO()         override;

        virtual GPUBuffer   createFromBuffer(const void*,uint64 length) override;
    public:
        uint32      getMemoryType(uint32_t typeBits
                                , VkMemoryPropertyFlags properties
                                , VkBool32 *memTypeFound = nullptr) const;
        uint32      getQueueFamilyIndex(VkQueueFlags queueFlags) const;

        uint32      getMemoryTypeIndex(uint32_t typeBits, VkMemoryPropertyFlags properties);

        VkResult    createLogicalDevice(DeviceFeatures enabledFeatures, const PCSTRs& enabledExtensions, void *pNextChain, bool useSwapChain = true, VkQueueFlags requestedQueueTypes = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT);
		
		bool        extensionSupported(const String& extension)
		{
			return (std::find(_supportedExtensions.begin(), _supportedExtensions.end(), extension) != _supportedExtensions.end());
		}

		VkFormat	getSupportedDepthFormat(bool checkSamplingSupport);
        /// <summary>
        /// 用临时 cmd buffer 把 image 全链从 UNDEFINED 切到 SHADER_READ_ONLY,
        /// 用于 renderTarget(multi-mip)刚创建/resize 后的初始状态,
        /// 避免第 1 帧 pass1 分支未进时 shader 采样 UNDEFINED image 触发验证层报错
        /// </summary>
        void    initializeImageToShaderReadable(GImage img);
        /// <summary>
        /// 
        /// </summary>
        /// <param name="name"></param>
        /// <returns></returns>
        bool        supportExtension(const char* name) const
        {
            auto    itr =   std::find(_supportedExtensions.begin(),_supportedExtensions.end(),name);
            if (itr == _supportedExtensions.end())
                return  false;
            else
                return  true;
        }
    protected:
		VkPhysicalDevice	    _physicalDevice         =   VK_NULL_HANDLE;
		VkDevice			    _logicalDevice          =   VK_NULL_HANDLE;
        VkCommandPool		    _commandPool            =   VK_NULL_HANDLE;
        DeviceProperties        _properties             =   {};
        DeviceFeatures          _features               =   {};
        DeviceFeatures          _enabledFeatures        =   {};
        MemoryProperties        _memoryProperties       =   {};
        QueueFamilyProperties   _queueFamilyProperties  =   {};
		Strings				    _supportedExtensions    =   {};

        Queue                   _queueGraphic           =   {};       
        Queue                   _queueCompute           =   {};
        Queue                   _queueTransfer          =   {};
        /// <summary>
        /// 纹理上传器
        /// </summary>
        VKUploader*             _uploader               =   nullptr;
        /// <summary>
        /// 设备是否启用了 push descriptor 扩展
        /// </summary>
        bool                    _pushDescriptor         =   false;
        /// <summary>
        /// push descriptor 策略:0=自动 1=强制 2=关闭
        /// </summary>
        int                     _pushMode               =   0;
        /// <summary>
        /// vkCmdPushDescriptorSetKHR 函数指针
        /// </summary>
        PFN_vkCmdPushDescriptorSetKHR   _fnPushDescriptor   =   nullptr;
        /// <summary>
        /// 队列提交/呈现串行锁(同一 VkQueue 不允许并发 submit)
        /// </summary>
        std::mutex              _submitMutex;
        /// <summary>
        /// 命令池分配/释放串行锁
        /// </summary>
        std::mutex              _cmdPoolMutex;
        /// <summary>
        /// 设备是否启用了 timeline semaphore(Vulkan 1.2+)
        /// </summary>
        bool                    _timelineSemaphore      =   false;
        /// <summary>
        /// 设备是否启用了 descriptor index 所需特性(非一致数组取样 + 更新后绑定)
        /// </summary>
        bool                    _descriptorIndexing     =   false;
        /// <summary>
        /// 全局 bindless 纹理描述符表是否已创建
        /// </summary>
        bool                    _bindlessReady          =   false;
        /// <summary>
        /// 全局 bindless 纹理描述符集的布局
        /// </summary>
        DSetLayout              _bindlessLayout;
        /// <summary>
        /// 全局 bindless 纹理描述符集的池
        /// </summary>
        DSetPool                _bindlessPool;
        /// <summary>
        /// 全局 bindless 纹理描述符集(材质在自身 set 之后绑定)
        /// </summary>
        DSet                    _bindlessSet;
        /// <summary>
        /// 槽位表:下标即描述符索引,保存当前指向的纹理
        /// </summary>
        TexPtrs                 _bindlessSlots          =   {};
        /// <summary>
        /// 0 号槽位与失效槽位固定的默认白图(创建 bindless 表时一并缓存,
        /// 避免在持有 bindless 锁时再去取默认纹理)
        /// </summary>
        TexPtr                  _bindlessWhite          =   {};
        /// <summary>
        /// 可复用的空闲描述符索引
        /// </summary>
        std::vector<uint32>     _bindlessFree           =   {};
        /// <summary>
        /// bindless 表读写的串行锁(描述符写入必须与渲染提交互斥)
        /// </summary>
        std::mutex              _bindlessMutex;
        /// <summary>
        /// 懒创建全局 bindless 描述符表(布局/池/集,并把全部槽位指向默认白图)
        /// </summary>
        /// <param name="white">默认白图(在持有 bindless 锁之前取得,避免锁序反转)</param>
        /// <returns>true 表示可用</returns>
        bool                    ensureBindlessTable(const TexPtr& white);
        /// <summary>
        /// 把纹理写入指定的描述符数组下标(索引 0 与失效索引指向默认白图)
        /// </summary>
        /// <param name="index">描述符索引</param>
        /// <param name="texture">目标纹理,为空时写默认白图</param>
        /// <returns>true 表示写入成功</returns>
        bool                    writeBindlessSlot(uint32 index,const TexPtr& texture);
		struct  QueueFamilyIndex
		{
			uint32_t graphics;
			uint32_t compute;
			uint32_t transfer;
		};
        QueueFamilyIndex    _queueFamilyIndices    =   {};
    };
}
