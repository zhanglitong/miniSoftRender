#pragma     once

#include    "RSObject.h"
#include    "../FEMutex.hpp"
#include    "FECmdBuffer.h"
#include    "FERenderPass.h"
#include    "FEGPipeline.h"
#include    "FEShader.h"
#include    "FESwapchain.h"
#include    "FEGImage.h"
#include    "FEQueue.h"
#include    "FEDSetLayout.h"
#include    "FEDSetPool.h"
#include    "FEDSet.h"
#include    "FEFence.h"
#include    "FESemaphore.h"
#include    "FEGPUBuffer.h"
#include    "FETexture.h"
#include    "FETextureSys.hpp"
#include    "FELight.h"
#include    "FELightMgr.h"

namespace   FE
{
    class   FEImGuiBackend;
    /// <summary>
    /// 系统默认纹理种类:内容固定、全引擎共享,避免每个材质重复创建 1x1 贴图
    /// </summary>
    enum    EDefaultTex
    {
        DEFAULT_TEX_WHITE       =   0,  ///< (1,1,1,1)
        DEFAULT_TEX_NORMAL      =   1,  ///< (0.5,0.5,1,1) 平面法线
        DEFAULT_TEX_BLACK       =   2,  ///< (0,0,0,1)
        DEFAULT_TEX_BRDF        =   3,  ///< (1,0,0,1) BRDF LUT 占位
        DEFAULT_TEX_BLACK_CUBE  =   4,  ///< 1x1x6 黑色环境
        /// <summary>
        /// 1x1xN 白色阴影数组:与真实阴影图同为 2D 数组,采样恒为 1.0(完全受光)。
        /// 阴影趟被屏蔽时供 PBR 材质绑定,避免回落到 2D 纹理造成
        /// ImageViewType 与着色器 sampler2DArray 不匹配
        /// </summary>
        DEFAULT_TEX_SHADOW_ARRAY=   5,
        DEFAULT_TEX_MAX
    };
    DEFINE_CLASS_UUID(FEDevice,"{0C870EE5-B0CB-445B-A23A-DE0639B582DB}");
    /// <summary>
    /// 渲染设备抽象基类,统一封装图形/计算/拷贝队列与各类 GPU 资源的创建
    /// </summary>
    class   FE_API FEDevice : public FEObject
    {
    public:
        /// <summary>
        /// 设备创建完成通知回调
        /// </summary>
        using   NotifyCreate    =   std::function<void(FEDevice&)>;
        /// <summary>
        /// 设备销毁通知回调
        /// </summary>
        using   NotifyDestroy   =   std::function<void(FEDevice&)>;
        /// <summary>
        /// 管线名称到管线对象的映射表
        /// </summary>
        using   PipelineMgr     =   FEKeyValues<String,Pipeline>;
    public:
        /// <summary>
        /// 设备创建参数
        /// </summary>
        struct  CreateInfo
        {
            FEUuid      deviceId;       ///< 设备唯一标识
            PCSTRs      extensions;     ///< 需要启用的设备扩展名列表
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEDevice(FEContext& ctx)
            :FEObject(ctx)
        {
            _lightsMgr  =   new FELightMgr(_ctx);
        }
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源设备</param>
        FEDevice(const FEDevice& other)
            :FEObject(other)
        {
            _lightsMgr  =   new FELightMgr(_ctx);
        }
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEDevice()
        {}
        /// <summary>
        /// 无头/离屏渲染时内部颜色目标的格式。
        /// 着色器以线性空间输出颜色,支持 sRGB 的后端返回对应 sRGB 格式,
        /// 由硬件完成编码,使离屏截图与窗口显示保持一致
        /// </summary>
        virtual FEFormat    offscreenColorFormat() const
        {
            return  FMT_R8G8B8A8_UNORM;
        }
        /// <summary>
        /// 获取设备创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&       cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 获取已启用的设备扩展列表
        /// </summary>
        /// <returns>扩展名列表常量引用</returns>
        const   auto&       enableDeviceExtensions() const
        {
            return  _cInfo.extensions;
        }
        /// <summary>
        /// 获取图形命令池
        /// </summary>
        /// <returns>图形命令池</returns>
        inline  auto        graphicCmdPool()  const
        {
            return  _graphicPool;
        }
        /// <summary>
        /// 获取计算命令池
        /// </summary>
        /// <returns>计算命令池</returns>
        inline  auto        computeCmdPool()  const
        {
            return  _computePool;
        }
        /// <summary>
        /// 获取传输命令池
        /// </summary>
        /// <returns>传输命令池</returns>
        inline  auto        transferCmdPool()  const
        {
            return  _transferPool;
        }
        /// <summary>
        /// GPU 提交/资源创建锁:
        /// 主线程渲染与后台加载线程的纹理创建/上传通过它串行化。
        /// 递归锁,允许同线程嵌套加锁。
        /// </summary>
        inline  FEMutex&    gpuMutex()
        {
            return  _gpuMutex;
        }
        /// <summary>
        /// 只读访问同一把锁:queryCache 等 const 查询也要与后台创建线程互斥
        /// </summary>
        inline  FEMutex&    gpuMutex() const
        {
            return  _gpuMutex;
        }
        /// <summary>
        /// 获取管线映射表(const)
        /// </summary>
        /// <returns>管线映射表常量引用</returns>
        const   auto&       pipelines() const
        {
            return  _pipelineMgr;
        }
        /// <summary>
        /// 获取管线映射表
        /// </summary>
        /// <returns>管线映射表引用</returns>
        inline  auto&       pipelines()
        {
            return  _pipelineMgr;
        }
        /// <summary>
        /// 获取灯光管理器(const)
        /// </summary>
        /// <returns>灯光管理器常量引用</returns>
        const   auto&       lights() const
        {
            return  *_lightsMgr;
        }
        /// <summary>
        /// 获取灯光管理器
        /// </summary>
        /// <returns>灯光管理器引用</returns>
        inline  auto&       lights()
        {
            return  *_lightsMgr;
        }
        /// <summary>
        /// 获取图形队列
        /// </summary>
        /// <returns>图形队列</returns>
        virtual Queue       queueGraphic()          =   0;
        /// <summary>
        /// 获取计算队列
        /// </summary>
        /// <returns>计算队列</returns>
        virtual Queue       queueCompute()          =   0;
        /// <summary>
        /// 获取传输队列
        /// </summary>
        /// <returns>传输队列</returns>
        virtual Queue       queueTransfer()         =   0;

        /// <summary>
        /// 创建设备
        /// </summary>
        /// <param name="cInfo">创建参数</param>
        /// <returns>创建结果</returns>
        virtual FEResult    create(const CreateInfo& cInfo) =   0;

        /// <summary>
        /// 等待设备上所有 GPU 任务执行完毕
        /// </summary>
        virtual void        waitIdle()              =   0;
        /// <summary>
        /// 帧末提交本帧累积的异步上传(默认无操作,支持批量上传的后端实现)
        /// </summary>
        virtual void        flushUploads()
        {}

        /// <summary>
        /// 创建围栏
        /// </summary>
        /// <returns>围栏对象</returns>
        virtual Fence       createFence()           =   0;
        /// <summary>
        /// 创建信号量
        /// </summary>
        /// <returns>信号量对象</returns>
        virtual Semaphore   createSemaphore()       =   0;
        /// <summary>
        /// 创建命令池
        /// </summary>
        /// <returns>命令池对象</returns>
        virtual CMDPool     createCmdPool()         =   0;
        /// <summary>
        /// 创建帧缓冲
        /// </summary>
        /// <returns>帧缓冲对象</returns>
        virtual FBOPtr      createFrameBuffer()     =   0;
        /// <summary>
        /// 创建着色器
        /// </summary>
        /// <returns>着色器对象</returns>
        virtual Shader      createShader()          =   0;
        /// <summary>
        /// 创建渲染通道
        /// </summary>
        /// <returns>渲染通道对象</returns>
        virtual RenderPass  createRenderPass()      =   0;
        /// <summary>
        /// 创建图形管线
        /// </summary>
        /// <returns>图形管线对象</returns>
        virtual GPipeline   createGPipeline()       =   0;
        /// <summary>
        /// 创建计算管线
        /// </summary>
        /// <returns>计算管线对象</returns>
        virtual Pipeline    createCPipeline()       =   0;
        /// <summary>
        /// 创建交换链
        /// </summary>
        /// <returns>交换链对象</returns>
        virtual Swapchain   createSwapchain()   =   0;
        /// <summary>
        /// 创建图像
        /// </summary>
        /// <returns>图像对象</returns>
        virtual GImage      createGImage()      =   0;
        /// <summary>
        /// 创建纹理对象(image+view+sampler)。
        /// 纹理支持当前仅 Vulkan 实现,未实现的后端返回 nullptr。
        /// </summary>
        virtual TexPtr      createTexture()
        {
            return  nullptr;
        }
        /// <summary>
        /// 获取系统默认纹理(懒创建并缓存到设备,全引擎共享):
        /// 调用方只读,不要对它调用 update/create,否则会影响所有材质
        /// </summary>
        TexPtr              defaultTexture(EDefaultTex kind);
        /// <summary>
        /// 默认纹理对应的缓存 Id,可用于 queryCache 直接取回
        /// </summary>
        static  const   FEUuid& defaultTextureId(EDefaultTex kind);
        /// <summary>
        /// 图像像素回读到主机内存(离屏/无头渲染用;未实现的后端返回 false)。
        /// dst 按 format 紧密排布,size 需不小于 宽*高*每像素字节。
        /// </summary>
        /// <param name="image">待回读图像</param>
        /// <param name="dst">目标主机内存</param>
        /// <param name="size">目标内存字节数</param>
        /// <param name="frame">当前帧:提供 acquire 信号量,回读提交需要等待它,可为空</param>
        /// <returns>true 表示回读成功</returns>
        virtual bool        readbackImage(GImage image,void* dst,uint64 size,Frame frame = nullptr)
        {
            UNUSED(image,dst,size,frame);
            return  false;
        }
        /// <summary>
        /// 创建调试 GUI(ImGui)渲染后端。
        /// 支持的后端(如 Vulkan)返回具体实现,未实现的后端返回 nullptr。
        /// 调用者负责在退出时 destroy() 并 delete。
        /// </summary>
        virtual FEImGuiBackend* createImGuiBackend()
        {
            return  nullptr;
        }
        /// <summary>
        /// 创建描述符集布局
        /// </summary>
        /// <returns>描述符集布局对象</returns>
        virtual DSetLayout  createDSLayout()        =   0;
        /// <summary>
        /// 创建描述符集池
        /// </summary>
        /// <returns>描述符集池对象</returns>
        virtual DSetPool    createDSetPool()        =   0;
        /// <summary>
        /// 创建描述符集
        /// </summary>
        /// <returns>描述符集对象</returns>
        virtual DSet        createDSet()            =   0;
        /// <summary>
        /// 是否支持 descriptor index(bindless)纹理调度:
        /// 支持时纹理在描述符数组中占一个槽位,材质参数表保存该槽位号,
        /// 着色器按槽位取样;不支持的后端返回 false,材质退回逐槽位绑定
        /// </summary>
        /// <returns>true 表示后端可用</returns>
        virtual bool        supportTextureIndex() const
        {
            return  false;
        }
        /// <summary>
        /// 创建一块纹理描述符数组:设备只提供原子能力(数组/描述符集/按槽位写入),
        /// 索引分配、空闲链与计数全部由上层纹理索引表负责。
        /// 创建时槽位 0 由设备内部指向默认白图,其余槽位同样指向默认白图。
        /// </summary>
        /// <param name="capacity">槽位总数(不得超过 textureIndexArrayLimit())</param>
        /// <returns>描述符数组对象,后端不支持或参数非法时返回 nullptr</returns>
        virtual TexIndexs   createTextureIndexArray(uint32 capacity)
        {
            UNUSED(capacity);
            return  nullptr;
        }
        /// <summary>
        /// 单块纹理描述符数组的槽位硬上限(受描述符数组总大小限制)
        /// </summary>
        /// <returns>槽位上限,不支持时返回 0</returns>
        virtual uint32      textureIndexArrayLimit() const
        {
            return  0;
        }
        /// <summary>
        /// 销毁描述符数组:其持有的描述符集与池随之释放。
        /// 通常由数组对象自身的智能指针析构完成,显式调用仅用于设备销毁前的主动回收
        /// </summary>
        /// <param name="array">待销毁的数组对象</param>
        virtual void        destroyTextureIndexArray(const TexIndexs& array)
        {
            UNUSED(array);
        }
        /// <summary>
        /// 创建顶点缓冲
        /// </summary>
        /// <returns>顶点缓冲对象</returns>
        virtual VBO         createVBO()             =   0;
        /// <summary>
        /// 创建索引缓冲
        /// </summary>
        /// <returns>索引缓冲对象</returns>
        virtual IBO         createIBO()             =   0;
        /// <summary>
        /// 创建统一缓冲
        /// </summary>
        /// <returns>统一缓冲对象</returns>
        virtual UBO         createUBO()             =   0;
        /// <summary>
        /// 创建间接绘制缓冲
        /// </summary>
        /// <returns>间接绘制缓冲对象</returns>
        virtual ITO         createITO()             =   0;
        /// <summary>
        /// 创建存储缓冲
        /// </summary>
        /// <returns>存储缓冲对象</returns>
        virtual SBO         createSBO()             =   0;

        /// <summary>
        /// 按类型名创建管线
        /// </summary>
        /// <param name="typeName">管线类型名,compute 表示计算管线</param>
        /// <returns>管线对象</returns>
        inline  Pipeline    createPipeline(const char* typeName)
        {
            if (_stricmp(typeName,"compute") == 0)
                return  createCPipeline().get();
            else
                return  createGPipeline().get();;

        }
        /// <summary>
        /// cpu buffer for trans src
        /// </summary>
        /// <param name="">源数据指针</param>
        /// <param name="length">数据长度(字节)</param>
        /// <returns>GPU 缓冲对象</returns>
        virtual GPUBuffer   createFromBuffer(const void*,uint64 length)   =   0;
        /// <summary>
        /// 主要作用是缓冲系统内置的对象
        /// </summary>
        /// <param name="object">待缓存的对象</param>
        /// <returns>是否缓存成功</returns>
        virtual bool        cacheObject(Object object);
        /// <summary>
        /// 查询内置对象
        /// </summary>
        /// <param name="id">对象唯一标识</param>
        /// <returns>查到的对象,未找到时为空</returns>
        virtual Object      queryCache(const FEUuid& id) const;
        /// <summary>
        /// 销毁
        /// </summary>
        virtual void        destroy();
        /// <summary>
        /// 设备是否已销毁:销毁后句柄全部失效,任何 GPU 资源都不能再访问设备。
        /// 用于退出阶段区分"设备对象还在,但后端设备已不可用"的空壳状态
        /// </summary>
        /// <returns>true 表示后端设备已销毁</returns>
        inline  bool        isDestroyed() const
        {
            return  _destroyed;
        }
        /// <summary>
        /// 是否支持 WGSL 文本 shader(WGDevice 返回 true,VKDevice 返回 false)。
        /// 用于 FEPipelineHelper 在加载 .spv 时决定是否优先查找同名 .wgls 兄弟文件。
        /// </summary>
        virtual bool        supportWGSLShaders() const
        {
            return  false;
        }
        /// <summary>
        /// 设备支持的最大采样数(MSAA):默认 1(不支持多采样)
        /// </summary>
        virtual uint        maxSampleCount() const
        {
            return  1;
        }
        /// <summary>
        /// push descriptor 策略:0=自动(默认) 1=强制使用 2=关闭
        /// 可用环境变量 FE_PUSH_DESCRIPTOR=auto|on|off 覆盖
        /// </summary>
        virtual int         pushDescriptorMode() const
        {
            return  0;
        }
        /// <summary>
        /// 当前设备是否支持 push descriptor(VK_KHR_push_descriptor)
        /// </summary>
        virtual bool        pushDescriptorSupported() const
        {
            return  false;
        }
        /// <summary>
        /// 是否启用 push descriptor:开启后管线优先走 push 路径,
        /// 不支持或显式关闭时自动回退到普通描述符集绑定
        /// </summary>
        inline  bool        pushDescriptorEnabled() const
        {
            return  pushDescriptorMode() != 2 && pushDescriptorSupported();
        }
    public:
        NotifyCreate    _createNotify;      ///< 创建完成通知回调
        NotifyDestroy   _destroyNotify;     ///< 销毁通知回调
    protected:
        CreateInfo      _cInfo;             ///< 设备创建参数
        bool            _destroyed  = false;///< 后端设备是否已销毁(句柄失效)
        CMDPool         _graphicPool;       ///< 图形命令池
        CMDPool         _computePool;       ///< 计算命令池
        CMDPool         _transferPool;      ///< 传输命令池
        Objects         _cacheObject;       ///< 内置对象缓存表
        /// <summary>
        /// 管理系统中的所有管线
        /// </summary>
        PipelineMgr     _pipelineMgr;
        /// <summary>
        /// 管理灯光对象
        /// </summary>
        LightMgr        _lightsMgr;
        /// <summary>
        /// 串行化主线程渲染与后台线程 GPU 资源创建/上传
        /// </summary>
        mutable FEMutex _gpuMutex;

    };
    /// <summary>
    /// 设备智能指针别名
    /// </summary>
    using   Device  =   SharedPtr<FEDevice>;
}
