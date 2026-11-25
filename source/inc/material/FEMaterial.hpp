#pragma     once
#include    "FEObject.h"
#include    "graphic/FEDSet.h"
#include    "graphic/FEPipeline.h"
#include    "graphic/FETexture.h"
#include    "graphic/FEDevice.h"
#include    "graphic/FEConstUuid.h"
#include    "graphic/FEShaderDefine.h"
#include    "FEMessage.hpp"


namespace   FE
{
    template<typename UType,MemoryUsage usage = HOST_COHERENT_BIT>
    class   TBlock
    {
    public:
        TBlock(FEContext& ctx)
            : _device(ctx.device())
        {
            /// 后台加载线程会随材质一起创建 UBO,与主线程渲染互斥
            FEMutex::ScopeLock  lock(ctx.device().gpuMutex());
            _gpu    =   ctx.device().createUBO();
            _gpu->create({sizeof(UType),usage});
        }
        void    update()
        {
            /// 先取本地快照:避免锁外解引用可能已被析构置空的 _gpu
            GPUBuffer   gpu =   _gpu;
            if (gpu == nullptr)
                return;
            /// 主机端写映射内存,需与渲染线程的提交互斥
            FEMutex::ScopeLock  lock(_device.gpuMutex());
            gpu->update(&_value,sizeof(_value),0);
            _dirty.store(false,std::memory_order_release);
        }
        bool    isDirty() const
        {
            return  _dirty.load(std::memory_order_acquire);
        }
        void    makeDirty()
        {
            _dirty.store(true,std::memory_order_release);
        }
        /// <summary>
        /// 使用前检查
        /// </summary>
        void    checkDirty()
        {
            if (isDirty())
                update();
        }
    public:
        UType       _value;
        GPUBuffer   _gpu;
        AtomicBool  _dirty  =   true;
    private:
        FEDevice&   _device;
    };
    template<typename UType,MemoryUsage usage = DEVICE_DEFAULT_BIT>
    class   TStorge
    {
    public:
        TStorge(FEContext& ctx)
            : _device(ctx.device())
        {
            /// 后台加载线程会随材质一起创建 SBO,与主线程渲染互斥
            FEMutex::ScopeLock  lock(ctx.device().gpuMutex());
            _value  =   {};
            _gpu    =   ctx.device().createSBO();
            /// 追加 INDIRECT 用途:存储缓冲同时可能作为间接绘制的计数缓冲
            /// (drawArray/IndexedIndirectCount 的 countBuffer),缺少该用途时
            /// Vulkan 校验层会报 buffer usage 不匹配
            _gpu->create({sizeof(UType),usage,TRANSFER_DST_BIT | TRANSFER_SRC_BIT | INDIRECT_BUFFER_BIT});
        }
        void    update()
        {
            /// 先取本地快照:避免锁外解引用可能已被析构置空的 _gpu
            GPUBuffer   gpu =   _gpu;
            if (gpu == nullptr)
                return;
            /// 主机端写映射内存,需与渲染线程的提交互斥
            FEMutex::ScopeLock  lock(_device.gpuMutex());
            gpu->update(&_value,sizeof(_value),0);
            _dirty.store(false,std::memory_order_release);
        }
        bool    isDirty() const
        {
            return  _dirty.load(std::memory_order_acquire);
        }
        void    makeDirty()
        {
            _dirty.store(true,std::memory_order_release);
        }
        /// <summary>
        /// 使用前检查
        /// </summary>
        void    checkDirty()
        {
            if (isDirty())
                update();
        }
        /// <summary>
        /// 同步显卡数据到内存端
        /// </summary>
        /// <returns></returns>
        bool    gpu2cpu()
        {
            static_assert(usage == HOST_COHERENT_BIT);
            if constexpr (usage != HOST_COHERENT_BIT)
                return  false;
            GPUBuffer   gpu =   _gpu;
            if (gpu == nullptr)
                return  false;
            /// 映射读回同样需要与渲染线程互斥
            FEMutex::ScopeLock  lock(_device.gpuMutex());
            auto    ptr =   gpu->lock(sizeof(_value),0);
            if (ptr == nullptr)
                return  false;
            memcpy(&_value,ptr,sizeof(_value));
            gpu->unlock();
            return  true;
        }
    public:
        UType       _value;
        GPUBuffer   _gpu;
        AtomicBool  _dirty  =   true;
    private:
        FEDevice&   _device;
    };

    class   FEDevice;
    DEFINE_CLASS_UUID(FEMaterial,"{E3982354-7576-4F9A-BC38-5697DB03EEB3}");
    class   FE_API  FEMaterial:public FEObject
    {
    public:
        using   DSets   =   std::vector<DSet>;
    public:
        IMPLEMENT_CLASS_REFLECT(FEMaterial)
    protected:
        DSets       _dsets      =   {};
        /// <summary>
        /// vulkan 每一种图元类型是一种pipeline
        /// 有些显卡支持动态设置图元类型，有些不支持
        /// 如果支持的显卡,则所有的内容是一样的
        /// 如果不支持,则每一个都是不同的管线
        /// </summary>
        Pipeline    _pipelines[PRI_MAX] =   {};
        
    public:
        FEMaterial(FEContext& ctx)
            :FEObject(ctx)
        {}

        FEMaterial(const FEMaterial& other)
            :FEObject(other)
        {}
        virtual ~FEMaterial()
        {
            /// 先退订纹理重建通知(委托内部加锁),再持 gpuMutex 释放 GPU 资源
            unwatchAllTextures();
            /// 最后一个引用可能在任何线程释放:销毁描述符集/管线引用前与渲染互斥
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            _dsets.clear();
            for (auto& var : _pipelines)
                var =   nullptr;
        }
        const   Pipeline    pipeline(EPrimitive pri) const
        {
            return  _pipelines[pri];
        }
        inline  Pipeline    pipeline(EPrimitive pri)
        {
            return  _pipelines[pri];
        }
        /// <summary>
        /// 按管线变体键取管线:默认只有主变体;具体材质按 key 解析输出变体
        /// (如 OIT 写出变体),渲染层不再调用任何效果专用接口
        /// </summary>
        virtual Pipeline    pipeline(EPrimitive pri,const FEPipelineKey& key)
        {
            if ((key._outputs & FEPipelineOutput::FE_PO_OIT_STORAGE) != 0)
                return  nullptr;
            return  pipeline(pri);
        }
        const   DSets&      dsets() const
        {
            return  _dsets;
        }
        inline  DSets&      dsets()
        {
            return  _dsets;
        }

        /// <summary>
        /// 子类重写，基类使用，返回0,则不写入
        /// </summary>
        /// <returns></returns>
        virtual uint        pushConstantSize() const
        {
            return  0;
        }
        virtual PCVOID      pushConstantData() const
        {
            return  nullptr;
        }
        /// <summary>
        /// 该函数会根据前缀字符串 + /类型 查询pipeline
        /// 例如 v3c4,系统会自动生成 v3c4/nameOfEnum(EPrimitive);
        /// for (uint8 i = 0; i < EPrimitive::PRI_MAX; ++i)
        /// {
        ///   String      plName  =   "v3c4/" + String(nameOfEnum(EPrimitive(i)));
        /// }
        /// </summary>
        /// <param name="prefix"></param>
        /// <returns></returns>
        virtual bool        setup(const String& prefix);
        /// <summary>
        /// 透明物体标记(alpha 混合/transmission):渲染工厂据此保证透明组
        /// 在同 factory 内所有不透明组之后绘制,渲染层据此把透明 factory
        /// 的渲染优先级排到最后,避免透明面先画被后续不透明几何覆盖。
        /// </summary>
        virtual bool        isTransparent() const { return false; }
        /// <summary>
        /// 透射材质标记(KHR_materials_transmission 因子>0):FEScene 据此决定
        /// 是否需要先渲染不透明场景到 sceneTex 再做折射双趟。默认 false。
        /// </summary>
        virtual bool        isTransmission() const { return false; }
        /// <summary>
        /// 渲染队列:材质只声明"自己属于哪个阶段、段内什么位置",
        /// 批次顺序由 RENDER_QUEUE_SEGMENTS 段表统一决定。
        /// 默认把现有语义映射为队列值;新增类别可覆盖本函数返回新的队列数值,
        /// 不必再为每个类别增加 isXxx() 接口或修改渲染工厂。
        /// </summary>
        virtual uint        renderQueue() const
        {
            if (isTransmission())
                return  RenderQueue::RQ_TRANSMISSION;
            if (isTransparent())
                return  RenderQueue::RQ_BLEND;
            return  RenderQueue::RQ_OPAQUE;
        }
        /// <summary>
        /// 应用动态设置
        /// </summary>
        virtual void        appDynamicState(CMDPtr cmd,EPrimitive pri);
        /// <summary>
        /// 查询描述符
        /// </summary>
        /// <param name="set"></param>
        /// <returns></returns>
        DSet    query(uint16 set);
        /// <summary>
        /// 绑定数据到描述符，调用完成后，需要调用更新函数，把数据传给显卡。
        /// </summary>
        /// <param name="set"></param>
        /// <param name="bind"></param>
        /// <param name="objects"></param>
        /// <returns></returns>
        bool    bind(uint16 set,uint16 bind,const Objects& objects,const uint64s& ranges = {},const uint64s& offsets = {});
        /// <summary>
        /// 绑定到指定的描述符集数组(bind 的底层实现)
        /// </summary>
        bool    bindTo(DSets& dsets,uint16 set,uint16 bind,const Objects& objects,const uint64s& ranges = {},const uint64s& offsets = {});
        /// <summary>
        /// 绑定纹理到槽位,并订阅它的重建通知:
        /// 纹理 create 重建(参数变化)后会按原槽位自动重绑
        /// </summary>
        bool    bindTexture(uint16 set,uint16 slot,TexPtr texture,const uint64s& ranges = {},const uint64s& offsets = {});
        bool    bindTextureTo(DSets& dsets,uint16 set,uint16 slot,TexPtr texture,const uint64s& ranges = {},const uint64s& offsets = {});
        /// <summary>
        /// 绑定引擎全局 UBO(GlobalUBOId)到 SB_Global。
        /// 昼夜衰减、解析天空 IBL、选中高亮等所有材质共用的引擎级状态都从这里读取;
        /// 着色器未声明该绑定时返回 false,不影响其余资源
        /// </summary>
        bool    bindSkyEnvironment()
        {
            auto    globalUBO   =   _ctx.device().queryCache(FEConstUuid::GlobalUBOId);
            if  (globalUBO == nullptr)
                return  false;
            return  bind(0,SB_Global,   {globalUBO});
        }
        /// <summary>
        /// 数据上传到显卡，需要手动调用
        /// </summary>
        void    update();
    protected:
        /// <summary>
        /// 实现 ubo,texture 自动关联(到指定描述符集;autoAttach 同时处理两套)
        /// </summary>
        void    autoAttach();
        void    autoAttachTo(DSets& dsets);
        /// <summary>
        /// 纹理重建通知:记录槽位并订阅,重复订阅会自动去重
        /// </summary>
        void    watchTexture(TexPtr texture,uint16 set,uint16 slot,
                             const uint64s& ranges,const uint64s& offsets);
        /// <summary>
        /// 退订指定纹理的全部槽位(换贴图/析构时调用)
        /// </summary>
        void    unwatchTexture(FETexture* texture);
        void    unwatchAllTextures();
    protected:
        /// <summary>
        /// 纹理绑定记录:纹理重建(fireNotify)后据此重绑原槽位
        /// </summary>
        struct  TexBinding
        {
            FETexture*  _texture    =   nullptr;
            uint16      _set        =   0;
            uint16      _bind       =   0;
            uint64s     _ranges     =   {};
            uint64s     _offsets    =   {};
        };
        std::vector<TexBinding> _texBindings;
    };
    using   Material        =   SharedPtr<FEMaterial>;
    using   Materials       =   std::vector<Material>;
    using   MaterialUSet    =   std::unordered_set<Material>;
}

namespace   std
{
    template<>
    class   hash<FE::Material>
    {
    public:
        inline  size_t operator()(const FE::Material& key) const noexcept
        {
            std::hash<void*>    data;
            return  data((void*)key.get());
        }
    };

    template<>
    class   hash<FE::FEMaterial*>
    {
    public:
        inline  size_t operator()(const FE::FEMaterial* key) const noexcept
        {
            std::hash<void*>    data;
            return  data((void*)key);
        }
    };
}
