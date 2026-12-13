#pragma     once
#include    "FEObject.h"
#include    "graphic/FEDSet.h"
#include    "graphic/FEPipeline.h"
#include    "graphic/FEPassDefine.h"
#include    "graphic/FETexture.h"
#include    "graphic/FEDevice.h"
#include    "graphic/FEConstUuid.h"
#include    "graphic/FEShaderDefine.h"
#include    "FEMessage.hpp"


namespace   FE
{
    /// <summary>
    /// 主机可见 UBO 块模板:持有 CPU 端数值与对应 GPU UBO,
    /// 通过脏标记在渲染前同步,避免每帧无条件上传
    /// </summary>
    template<typename UType,MemoryUsage usage = HOST_COHERENT_BIT>
    class   TBlock
    {
    public:
        /// <summary>
        /// 创建并分配对应的 GPU UBO(与渲染线程互斥)
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        TBlock(FEContext& ctx)
            : _device(ctx.device())
        {
            /// 后台加载线程会随材质一起创建 UBO,与主线程渲染互斥
            FEMutex::ScopeLock  lock(ctx.device().gpuMutex());
            _gpu    =   ctx.device().createUBO();
            _gpu->create({sizeof(UType),usage});
        }
        /// <summary>
        /// 把 CPU 端数值上传到 GPU 缓冲并清除脏标记
        /// </summary>
        void    update()
        {
            /// 先取本地快照:避免锁外解引用可能已被析构置空的 _gpu
            GPUBuffer   gpu =   _gpu;
            if (gpu == nullptr)
                return;
            /// 主机端写映射内存,需与渲染线程的提交互斥
            gpu->update(&_value,sizeof(_value),0);
            _dirty.store(false,std::memory_order_release);
        }
        /// <summary>
        /// 是否有待上传的修改
        /// </summary>
        /// <returns>true 表示需要调用 update</returns>
        bool    isDirty() const
        {
            return  _dirty.load(std::memory_order_acquire);
        }
        /// <summary>
        /// 标记数据已修改,等待下次同步
        /// </summary>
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
        /// <summary>
        /// 所属设备引用(取 GPU 互斥锁用)
        /// </summary>
        FEDevice&   _device;
    };
    /// <summary>
    /// 存储缓冲块模板:CPU 端保留一份数值并与 GPU SBO 同步,
    /// 该缓冲同时可被用作间接绘制的计数缓冲
    /// </summary>
    template<typename UType,MemoryUsage usage = DEVICE_DEFAULT_BIT>
    class   TStorge
    {
    public:
        /// <summary>
        /// 创建并分配对应的 GPU SBO(与渲染线程互斥)
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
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
        /// <summary>
        /// 把 CPU 端数值上传到 GPU 缓冲并清除脏标记
        /// </summary>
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
        /// <summary>
        /// 是否有待上传的修改
        /// </summary>
        /// <returns>true 表示需要调用 update</returns>
        bool    isDirty() const
        {
            return  _dirty.load(std::memory_order_acquire);
        }
        /// <summary>
        /// 标记数据已修改,等待下次同步
        /// </summary>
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
        /// <returns>true 表示读回成功</returns>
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
        /// <summary>
        /// 所属设备引用(取 GPU 互斥锁用)
        /// </summary>
        FEDevice&   _device;
    };

    class   FEDevice;
    DEFINE_CLASS_UUID(FEMaterial,"{E3982354-7576-4F9A-BC38-5697DB03EEB3}");
    /// <summary>
    /// 材质渲染状态:管线中允许逐材质动态修改的状态集合。
    /// 所有字段采用三态语义:-1 表示沿用管线 XML 的默认值,
    /// 其余值覆盖默认值;趟(FEPassState)可在其上再做覆盖。
    /// </summary>
    struct  FEMaterialState
    {
        /// <summary>
        /// 模板状态(24 字节,4 字节对齐,置于首位消除填充)
        /// </summary>
        FEStencilState  _stencil            =   {};
        /// <summary>
        /// 混合常量 RGBA
        /// </summary>
        float           _blendConstants[4]  =   {0.0f,0.0f,0.0f,0.0f};
        /// <summary>
        /// 深度偏移常量项
        /// </summary>
        float           _depthBiasConstant  =   0.0f;
        /// <summary>
        /// 深度偏移斜率因子
        /// </summary>
        float           _depthBiasSlope     =   0.0f;
        /// <summary>
        /// 深度偏移最大值钳制
        /// </summary>
        float           _depthBiasClamp     =   0.0f;
        /// <summary>
        /// 深度边界下限
        /// </summary>
        float           _depthBoundsMin     =   0.0f;
        /// <summary>
        /// 深度边界上限
        /// </summary>
        float           _depthBoundsMax     =   1.0f;
        /// <summary>
        /// 线宽;<=0 表示沿用管线默认值
        /// </summary>
        float           _lineWidth          =   -1.0f;
        /// <summary>
        /// 面剔除模式:0=双面,1=FRONT,2=BACK,3=FRONT_AND_BACK
        /// </summary>
        int8            _cullMode           =   -1;
        /// <summary>
        /// 深度测试开关
        /// </summary>
        int8            _depthTest          =   -1;
        /// <summary>
        /// 深度写入开关
        /// </summary>
        int8            _depthWrite         =   -1;
        /// <summary>
        /// 深度比较函数(FEDepthCompare)
        /// </summary>
        int8            _depthCompare       =   FEDC_INHERIT;
        /// <summary>
        /// 深度偏移开关
        /// </summary>
        int8            _depthBias          =   -1;
        /// <summary>
        /// 深度边界测试开关
        /// </summary>
        int8            _depthBounds        =   -1;
        /// <summary>
        /// 模板测试开关;>=0 时整体应用 _stencil(比较函数/运算/掩码/参考值)
        /// </summary>
        int8            _stencilEnable      =   -1;
        /// <summary>
        /// 颜色混合开关
        /// </summary>
        int8            _blend              =   -1;
        /// <summary>
        /// 是否使用预乘 alpha(源因子取 ONE)
        /// </summary>
        int8            _premultipliedAlpha =   -1;
        /// <summary>
        /// 颜色混合因子/运算;-1 表示按 _premultipliedAlpha 推导
        /// </summary>
        int8            _blendSrcColor      =   -1;
        int8            _blendDstColor      =   -1;
        int8            _blendColorOp       =   -1;
        int8            _blendSrcAlpha      =   -1;
        int8            _blendDstAlpha      =   -1;
        int8            _blendAlphaOp       =   -1;
        /// <summary>
        /// 填充模式(FEFillMode)
        /// </summary>
        int8            _fillMode           =   -1;
        /// <summary>
        /// 正面朝向(FEFrontFace)
        /// </summary>
        int8            _frontFace          =   -1;
        /// <summary>
        /// 颜色写入掩码,按位对应 R/G/B/A;-1 表示沿用管线默认值
        /// </summary>
        int8            _colorWriteMask     =   -1;
        /// <summary>
        /// 逐字段比较两个材质状态(不比较结构体填充字节,
        /// 浮点按数值比较,避免 -0.0f 与 0.0f 被误判为不同)
        /// </summary>
        /// <param name="rhs">比较对象</param>
        /// <returns>全部字段一致时返回 true</returns>
        bool    operator==(const FEMaterialState& rhs) const
        {
            return  _cullMode           ==  rhs._cullMode
                &&  _depthTest          ==  rhs._depthTest
                &&  _depthWrite         ==  rhs._depthWrite
                &&  _depthCompare       ==  rhs._depthCompare
                &&  _depthBias          ==  rhs._depthBias
                &&  _depthBiasConstant  ==  rhs._depthBiasConstant
                &&  _depthBiasSlope     ==  rhs._depthBiasSlope
                &&  _depthBiasClamp     ==  rhs._depthBiasClamp
                &&  _depthBounds        ==  rhs._depthBounds
                &&  _depthBoundsMin     ==  rhs._depthBoundsMin
                &&  _depthBoundsMax     ==  rhs._depthBoundsMax
                &&  _stencilEnable      ==  rhs._stencilEnable
                &&  _stencil            ==  rhs._stencil
                &&  _blend              ==  rhs._blend
                &&  _premultipliedAlpha ==  rhs._premultipliedAlpha
                &&  _blendSrcColor      ==  rhs._blendSrcColor
                &&  _blendDstColor      ==  rhs._blendDstColor
                &&  _blendColorOp       ==  rhs._blendColorOp
                &&  _blendSrcAlpha      ==  rhs._blendSrcAlpha
                &&  _blendDstAlpha      ==  rhs._blendDstAlpha
                &&  _blendAlphaOp       ==  rhs._blendAlphaOp
                &&  _blendConstants[0]  ==  rhs._blendConstants[0]
                &&  _blendConstants[1]  ==  rhs._blendConstants[1]
                &&  _blendConstants[2]  ==  rhs._blendConstants[2]
                &&  _blendConstants[3]  ==  rhs._blendConstants[3]
                &&  _fillMode           ==  rhs._fillMode
                &&  _frontFace          ==  rhs._frontFace
                &&  _lineWidth          ==  rhs._lineWidth
                &&  _colorWriteMask     ==  rhs._colorWriteMask;
        }
        /// <summary>
        /// 逐字段字典序比较,用作管线变体缓存键
        /// </summary>
        /// <param name="rhs">比较对象</param>
        /// <returns>本对象严格小于 rhs 时返回 true</returns>
        bool    operator<(const FEMaterialState& rhs) const
        {
            if (_stencil            !=  rhs._stencil)           return  _stencil < rhs._stencil;
            if (_blendConstants[0]  !=  rhs._blendConstants[0]) return  _blendConstants[0] < rhs._blendConstants[0];
            if (_blendConstants[1]  !=  rhs._blendConstants[1]) return  _blendConstants[1] < rhs._blendConstants[1];
            if (_blendConstants[2]  !=  rhs._blendConstants[2]) return  _blendConstants[2] < rhs._blendConstants[2];
            if (_blendConstants[3]  !=  rhs._blendConstants[3]) return  _blendConstants[3] < rhs._blendConstants[3];
            if (_depthBiasConstant  !=  rhs._depthBiasConstant) return  _depthBiasConstant < rhs._depthBiasConstant;
            if (_depthBiasSlope     !=  rhs._depthBiasSlope)    return  _depthBiasSlope < rhs._depthBiasSlope;
            if (_depthBiasClamp     !=  rhs._depthBiasClamp)    return  _depthBiasClamp < rhs._depthBiasClamp;
            if (_depthBoundsMin     !=  rhs._depthBoundsMin)    return  _depthBoundsMin < rhs._depthBoundsMin;
            if (_depthBoundsMax     !=  rhs._depthBoundsMax)    return  _depthBoundsMax < rhs._depthBoundsMax;
            if (_lineWidth          !=  rhs._lineWidth)         return  _lineWidth < rhs._lineWidth;
            if (_cullMode           !=  rhs._cullMode)          return  _cullMode < rhs._cullMode;
            if (_depthTest          !=  rhs._depthTest)         return  _depthTest < rhs._depthTest;
            if (_depthWrite         !=  rhs._depthWrite)        return  _depthWrite < rhs._depthWrite;
            if (_depthCompare       !=  rhs._depthCompare)      return  _depthCompare < rhs._depthCompare;
            if (_depthBias          !=  rhs._depthBias)         return  _depthBias < rhs._depthBias;
            if (_depthBounds        !=  rhs._depthBounds)       return  _depthBounds < rhs._depthBounds;
            if (_stencilEnable      !=  rhs._stencilEnable)     return  _stencilEnable < rhs._stencilEnable;
            if (_blend              !=  rhs._blend)             return  _blend < rhs._blend;
            if (_premultipliedAlpha !=  rhs._premultipliedAlpha)return  _premultipliedAlpha < rhs._premultipliedAlpha;
            if (_blendSrcColor      !=  rhs._blendSrcColor)     return  _blendSrcColor < rhs._blendSrcColor;
            if (_blendDstColor      !=  rhs._blendDstColor)     return  _blendDstColor < rhs._blendDstColor;
            if (_blendColorOp       !=  rhs._blendColorOp)      return  _blendColorOp < rhs._blendColorOp;
            if (_blendSrcAlpha      !=  rhs._blendSrcAlpha)     return  _blendSrcAlpha < rhs._blendSrcAlpha;
            if (_blendDstAlpha      !=  rhs._blendDstAlpha)     return  _blendDstAlpha < rhs._blendDstAlpha;
            if (_blendAlphaOp       !=  rhs._blendAlphaOp)      return  _blendAlphaOp < rhs._blendAlphaOp;
            if (_fillMode           !=  rhs._fillMode)          return  _fillMode < rhs._fillMode;
            if (_frontFace          !=  rhs._frontFace)         return  _frontFace < rhs._frontFace;
            return  _colorWriteMask <   rhs._colorWriteMask;
        }
        /// <summary>
        /// 是否全部字段都处于"沿用管线默认值"状态
        /// </summary>
        /// <returns>true 表示没有任何覆盖</returns>
        bool    isDefault() const
        {
            return  *this   ==  FEMaterialState();
        }
        /// <summary>
        /// 恢复为全部继承管线默认值
        /// </summary>
        void    reset()
        {
            *this   =   FEMaterialState();
        }
    };

    /// <summary>
    /// 材质基类:管理描述符集、图元管线、UBO/贴图绑定与纹理重建通知,
    /// 子类按管线前缀初始化并补充各自的资源
    /// </summary>
    class   FE_API  FEMaterial:public FEObject
    {
    public:
        using   DSets            =   std::vector<DSet>;
        using   SetBindingsMap   =   std::map<uint16, Bindings>;
        using   PassShaderMap    =   std::map<String, Shader>;
    public:
        IMPLEMENT_CLASS_REFLECT(FEMaterial)
    protected:
        /// <summary>
        /// 材质使用的描述符集数组(随设备帧槽数量分配)
        /// </summary>
        DSets           _dsets          =   {};
        /// <summary>
        /// push 描述符集的 CPU 绑定表:该 set 不分配描述符集,
        /// 绘制前由命令缓冲把表内数据直接推送到管线
        /// </summary>
        SetBindingsMap  _pushBindings   =   {};
        /// <summary>
        /// 母版管线声明的 push set 位掩码(setup 时缓存)
        /// </summary>
        uint32          _pushSetMask    =   0;
        /// <summary>
        /// vulkan 每一种图元类型是一种pipeline
        /// 有些显卡支持动态设置图元类型，有些不支持
        /// 如果支持的显卡,则所有的内容是一样的
        /// 如果不支持,则每一个都是不同的管线
        /// </summary>
        Pipeline        _pipelines[PRI_MAX] =   {};
        /// <summary>
        /// 按趟缓存的两阶段着色器(由 passShader 惰性填充)
        /// </summary>
        mutable PassShaderMap   _passShaders    =   {};
        /// <summary>
        /// 趟变体管线的缓存键:同一材质可被多趟使用,按趟状态分别缓存
        /// </summary>
        struct  PassPipelineKey
        {
            /// <summary>
            /// 趟名:替换片元着色器的趟取 FEPassState::_shaderPass,纯状态变体统一填 "state"
            /// </summary>
            String          _pass;
            /// <summary>
            /// 趟管线模板名(FEPassState::_pipeline),非空时沿用模板的顶点/着色器布局
            /// </summary>
            String          _template;
            /// <summary>
            /// 图元拓扑:一套管线只对应一种拓扑,需参与键区分
            /// </summary>
            EPrimitive      _pri            =   PRI_TRIANGLES;
            /// <summary>
            /// 渲染目标采样数(MSAA);0 表示沿用母版管线采样数
            /// </summary>
            uint            _sampleCount    =   0;
            /// <summary>
            /// 本趟颜色附件数;0 表示无颜色输出(OIT Geometry Pass 等)
            /// </summary>
            uint            _colorCount     =   1;
            /// <summary>
            /// 颜色附件格式覆盖(FEFormat 数值);-1 表示沿用母版
            /// </summary>
            int             _colorFormat    =   -1;
            /// <summary>
            /// 深度附件格式覆盖(FEFormat 数值);-1 表示沿用母版
            /// </summary>
            int             _depthFormat    =   -1;
            /// <summary>
            /// 生效的渲染状态:复用材质状态的三态字段与比较逻辑,
            /// 填键时全部写入具体值(不再保留 -1 继承语义)
            /// </summary>
            FEMaterialState _state;

            /// <summary>
            /// 缓存键排序:保证 std::map 稳定查找
            /// </summary>
            bool    operator<(const PassPipelineKey& other) const
            {
                if (_pass != other._pass)               return  _pass < other._pass;
                if (_template != other._template)       return  _template < other._template;
                if (_pri != other._pri)                 return  _pri < other._pri;
                if (_sampleCount != other._sampleCount) return  _sampleCount < other._sampleCount;
                if (_colorCount != other._colorCount)   return  _colorCount < other._colorCount;
                if (_colorFormat != other._colorFormat) return  _colorFormat < other._colorFormat;
                if (_depthFormat != other._depthFormat) return  _depthFormat < other._depthFormat;
                return  _state < other._state;
            }
        };
        using   PassPipelineMap =   std::map<PassPipelineKey, Pipeline>;
        /// <summary>
        /// 按趟缓存的自有管线(如 OIT 收集趟/选中遮罩趟),
        /// 与母版管线共享描述符集,仅替换片元着色器与光栅状态
        /// </summary>
        PassPipelineMap         _passPipelines  =   {};
        /// <summary>
        /// 材质级渲染状态:三态字段,未设置时沿用管线 XML 默认值
        /// </summary>
        FEMaterialState         _renderState    =   {};
    public:
        /// <summary>
        /// 以渲染上下文构造材质
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEMaterial(FEContext& ctx)
            :FEObject(ctx)
        {}

        /// <summary>
        /// 拷贝构造:仅复制基类对象状态,GPU 资源由子类自行重建
        /// </summary>
        /// <param name="other">源材质</param>
        FEMaterial(const FEMaterial& other)
            :FEObject(other)
            ,_renderState(other._renderState)
        {}
        /// <summary>
        /// 析构:退订纹理重建通知并释放描述符集与管线引用
        /// </summary>
        virtual ~FEMaterial()
        {
            /// 先退订纹理重建通知(委托内部加锁),再持 gpuMutex 释放 GPU 资源
            unwatchAllTextures();
            /// 最后一个引用可能在任何线程释放:销毁描述符集/管线引用前与渲染互斥
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            _dsets.clear();
            for (auto& var : _pipelines)
                var =   nullptr;
            _passPipelines.clear();
        }
        /// <summary>
        /// 获取指定图元类型的只读管线
        /// </summary>
        /// <param name="pri">图元类型</param>
        /// <returns>对应管线,未创建时为 nullptr</returns>
        const   Pipeline    pipeline(EPrimitive pri) const
        {
            return  _pipelines[pri];
        }
        /// <summary>
        /// 获取指定图元类型的管线
        /// </summary>
        /// <param name="pri">图元类型</param>
        /// <returns>对应管线,未创建时为 nullptr</returns>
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
            return  pipelineForState(pri);
        }
        /// <summary>
        /// 获取材质级渲染状态(只读)
        /// </summary>
        const   FEMaterialState&    renderState() const
        {
            return  _renderState;
        }
        /// <summary>
        /// 获取材质级渲染状态(可写);修改后新状态的管线变体按需创建
        /// </summary>
        FEMaterialState&    renderState()
        {
            return  _renderState;
        }
        /// <summary>
        /// 整体设置材质级渲染状态
        /// </summary>
        /// <param name="state">新状态</param>
        void    setRenderState(const FEMaterialState& state)
        {
            _renderState    =   state;
        }
        /// <summary>
        /// 设置面剔除模式:0=双面,1=FRONT,2=BACK,3=FRONT_AND_BACK,-1=继承
        /// </summary>
        void    setCullMode(int8 mode)
        {
            _renderState._cullMode  =   mode;
        }
        /// <summary>
        /// 设置双面渲染(等价于关闭面剔除)
        /// </summary>
        /// <param name="sided">true 表示双面</param>
        void    setDoubleSided(bool sided)
        {
            _renderState._cullMode  =   sided ? 0 : -1;
        }
        /// <summary>
        /// 设置深度测试开关
        /// </summary>
        void    setDepthTest(bool enabled)
        {
            _renderState._depthTest =   enabled ? 1 : 0;
        }
        /// <summary>
        /// 设置深度写入开关
        /// </summary>
        void    setDepthWrite(bool enabled)
        {
            _renderState._depthWrite=   enabled ? 1 : 0;
        }
        /// <summary>
        /// 设置深度比较函数
        /// </summary>
        void    setDepthCompare(int8 compare)
        {
            _renderState._depthCompare  =   compare;
        }
        /// <summary>
        /// 设置深度偏移
        /// </summary>
        void    setDepthBias(bool enabled,float constant = 0.0f,float slope = 0.0f,float clamp = 0.0f)
        {
            _renderState._depthBias         =   enabled ? 1 : 0;
            _renderState._depthBiasConstant =   constant;
            _renderState._depthBiasSlope    =   slope;
            _renderState._depthBiasClamp    =   clamp;
        }
        /// <summary>
        /// 设置深度边界测试
        /// </summary>
        void    setDepthBounds(bool enabled,float minDepth = 0.0f,float maxDepth = 1.0f)
        {
            _renderState._depthBounds       =   enabled ? 1 : 0;
            _renderState._depthBoundsMin    =   minDepth;
            _renderState._depthBoundsMax    =   maxDepth;
        }
        /// <summary>
        /// 设置模板测试状态
        /// </summary>
        void    setStencilState(const FEStencilState& state)
        {
            _renderState._stencilEnable =   state._enable ? 1 : 0;
            _renderState._stencil       =   state;
        }
        /// <summary>
        /// 设置颜色混合开关
        /// </summary>
        void    setBlend(bool enabled)
        {
            _renderState._blend =   enabled ? 1 : 0;
        }
        /// <summary>
        /// 设置预乘 alpha
        /// </summary>
        void    setPremultipliedAlpha(bool enabled)
        {
            _renderState._premultipliedAlpha    =   enabled ? 1 : 0;
        }
        /// <summary>
        /// 设置颜色混合因子与运算
        /// </summary>
        void    setBlendFactors(   int8    srcColor
                               ,   int8    dstColor
                               ,   int8    colorOp
                               ,   int8    srcAlpha
                               ,   int8    dstAlpha
                               ,   int8    alphaOp)
        {
            _renderState._blendSrcColor =   srcColor;
            _renderState._blendDstColor =   dstColor;
            _renderState._blendColorOp  =   colorOp;
            _renderState._blendSrcAlpha =   srcAlpha;
            _renderState._blendDstAlpha =   dstAlpha;
            _renderState._blendAlphaOp  =   alphaOp;
        }
        /// <summary>
        /// 设置混合常量
        /// </summary>
        void    setBlendConstants(const float4& constants)
        {
            for (int i = 0; i < 4; ++i)
                _renderState._blendConstants[i] = constants[i];
        }
        /// <summary>
        /// 设置填充模式(FEFillMode)
        /// </summary>
        void    setFillMode(int8 mode)
        {
            _renderState._fillMode  =   mode;
        }
        /// <summary>
        /// 设置正面朝向(FEFrontFace)
        /// </summary>
        void    setFrontFace(int8 face)
        {
            _renderState._frontFace =   face;
        }
        /// <summary>
        /// 设置线宽;<=0 表示沿用管线默认值
        /// </summary>
        void    setLineWidth(float width)
        {
            _renderState._lineWidth =   width;
        }
        /// <summary>
        /// 设置颜色写入掩码(按位 R/G/B/A)
        /// </summary>
        void    setColorWriteMask(int8 mask)
        {
            _renderState._colorWriteMask    =   mask;
        }
        /// <summary>
        /// 按趟取管线:材质自己决定本趟用哪条管线。
        /// - 趟状态与母版一致时直接返回母版管线;
        /// - 其余情况从母版克隆,套用趟状态(采样数/颜色附件数/深度/混合/剔除),
        ///   并在趟指定了非 base 的帧元着色器时替换它(如 OIT 收集趟)。
        /// 结果按 (趟, 图元, 采样数, 颜色附件数, 光栅状态) 缓存。
        /// 材质不支持该趟着色器时返回 nullptr,由工厂跳过该材质。
        /// </summary>
        /// <param name="pri">当前图元类型</param>
        /// <param name="pass">趟描述(状态与可选材质覆盖)</param>
        /// <returns>本趟实际绘制管线;不可用时为 nullptr</returns>
        Pipeline            pipelineForPass(EPrimitive pri,const FEPassDesc& pass);
        /// <summary>
        /// 按材质级渲染状态取管线:状态全为继承时直接返回母版管线,
        /// 否则以母版为模板创建/复用状态变体(供 WebGPU 等静态后端固化状态)。
        /// </summary>
        /// <param name="pri">当前图元类型</param>
        /// <returns>本材质该图元使用的管线;不可用时为 nullptr</returns>
        Pipeline            pipelineForState(EPrimitive pri);
        /// <summary>
        /// 把最终生效的管线创建参数写入变体缓存键
        /// </summary>
        /// <param name="ci">生效的创建参数</param>
        /// <param name="key">输出缓存键</param>
        void                fillStateKey(const FEPipeline::CreateInfo& ci,PassPipelineKey& key) const;
        /// <summary>
        /// 绑定材质资源:set 0 是材质自身的描述符集,
        /// 其后依次是趟声明的全局描述符集(如 OIT 的 set 1)。
        /// 工厂只负责几何缓冲与绘制,描述符集由材质自己绑定。
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="bindings">趟级全局绑定(可为空)</param>
        /// <param name="pl">当前已绑定的管线</param>
        virtual void        bind(CMDPtr cmd,const FEPassBindings* bindings,FEGPipeline* pl);
        /// <summary>
        /// 着色器程序名:用于按 pass 加载片元着色器(如 "pbr"/"text")。
        /// 返回空表示该材质不提供 pass shader。
        /// </summary>
        virtual String      shaderProgram() const
        {
            return  String();
        }
        /// <summary>
        /// 某一趟的着色器程序目录名:默认与 shaderProgram() 相同,
        /// 材质可在个别趟使用独立的着色器目录(如蒙皮阴影趟)
        /// </summary>
        /// <param name="pass">趟名</param>
        /// <returns>着色器程序目录名</returns>
        virtual String      passShaderProgram(const String& pass) const
        {
            (void)pass;
            return  shaderProgram();
        }
        /// <summary>
        /// 该材质是否支持某一趟(如文本叠加层可拒绝 OIT)
        /// </summary>
        /// <param name="pass">趟名</param>
        /// <returns>true 表示支持</returns>
        virtual bool        supportsPass(const String& pass) const
        {
            (void)pass;
            return  true;
        }
        /// <summary>
        /// 加载/缓存某个 pass 的指定阶段着色器:
        /// 路径为 data/shader/cache/&lt;shaderProgram&gt;/shader.&lt;pass&gt;.&lt;stage&gt;.spv
        /// </summary>
        /// <param name="pass">趟名</param>
        /// <param name="stage">着色器阶段</param>
        /// <returns>着色器;不可用为 nullptr</returns>
        Shader              passShader(const String& pass, ShaderTypes stage) const;
        /// <summary>
        /// 获取只读描述符集数组
        /// </summary>
        /// <returns>描述符集数组</returns>
        const   DSets&      dsets() const
        {
            return  _dsets;
        }
        /// <summary>
        /// 获取可写描述符集数组
        /// </summary>
        /// <returns>描述符集数组</returns>
        inline  DSets&      dsets()
        {
            return  _dsets;
        }

        /// <summary>
        /// 子类重写，基类使用，返回0,则不写入
        /// </summary>
        /// <returns>push constant 字节数,0 表示不使用</returns>
        virtual uint        pushConstantSize() const
        {
            return  0;
        }
        /// <summary>
        /// 子类重写,返回 push constant 数据指针
        /// </summary>
        /// <returns>数据指针,与 pushConstantSize 配套</returns>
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
        /// <param name="prefix">管线名称前缀</param>
        /// <returns>true 表示全部图元管线均查询成功</returns>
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
        /// <param name="cmd">命令缓冲</param>
        /// <param name="pri">当前绘制的图元类型</param>
        virtual void        appDynamicState(CMDPtr cmd,EPrimitive pri);
        /// <summary>
        /// 指定 set 是否为 push descriptor 集(没有 GPU 描述符集)
        /// </summary>
        /// <param name="set">描述符集编号</param>
        /// <returns>true 表示该 set 走 push 路径</returns>
        bool    isPushSet(uint16 set) const;
        /// <summary>
        /// 查询描述符
        /// </summary>
        /// <param name="set">描述符集索引</param>
        /// <returns>对应描述符集,越界或未分配时为 nullptr</returns>
        DSet    query(uint16 set);
        /// <summary>
        /// 绑定数据到描述符，调用完成后，需要调用更新函数，把数据传给显卡。
        /// </summary>
        /// <param name="set">描述符集索引</param>
        /// <param name="bind">绑定槽位</param>
        /// <param name="objects">待绑定的对象列表</param>
        /// <param name="ranges">各绑定对象的数据字节范围(可选)</param>
        /// <param name="offsets">各绑定对象的数据偏移(可选)</param>
        /// <returns>true 表示绑定成功</returns>
        bool    bind(uint16 set,uint16 bind,const Objects& objects,const uint64s& ranges = {},const uint64s& offsets = {});
        /// <summary>
        /// 绑定到指定的描述符集数组(bind 的底层实现)
        /// </summary>
        /// <param name="dsets">目标描述符集数组</param>
        /// <param name="set">描述符集索引</param>
        /// <param name="bind">绑定槽位</param>
        /// <param name="objects">待绑定的对象列表</param>
        /// <param name="ranges">各绑定对象的数据字节范围(可选)</param>
        /// <param name="offsets">各绑定对象的数据偏移(可选)</param>
        /// <returns>true 表示绑定成功</returns>
        bool    bindTo(DSets& dsets,uint16 set,uint16 bind,const Objects& objects,const uint64s& ranges = {},const uint64s& offsets = {});
        /// <summary>
        /// 绑定纹理到槽位,并订阅它的重建通知:
        /// 纹理 create 重建(参数变化)后会按原槽位自动重绑
        /// </summary>
        /// <param name="set">描述符集索引</param>
        /// <param name="slot">绑定槽位</param>
        /// <param name="texture">纹理指针</param>
        /// <param name="ranges">数据字节范围(可选)</param>
        /// <param name="offsets">数据偏移(可选)</param>
        /// <returns>true 表示绑定成功</returns>
        bool    bindTexture(uint16 set,uint16 slot,TexPtr texture,const uint64s& ranges = {},const uint64s& offsets = {});
        /// <summary>
        /// 绑定纹理到指定描述符集数组(bindTexture 的底层实现)
        /// </summary>
        /// <param name="dsets">目标描述符集数组</param>
        /// <param name="set">描述符集索引</param>
        /// <param name="slot">绑定槽位</param>
        /// <param name="texture">纹理指针</param>
        /// <param name="ranges">数据字节范围(可选)</param>
        /// <param name="offsets">数据偏移(可选)</param>
        /// <returns>true 表示绑定成功</returns>
        bool    bindTextureTo(DSets& dsets,uint16 set,uint16 slot,TexPtr texture,const uint64s& ranges = {},const uint64s& offsets = {});
        /// <summary>
        /// 绑定引擎全局 UBO(GlobalUBOId)到 SB_Global。
        /// 昼夜衰减、解析天空 IBL、选中高亮等所有材质共用的引擎级状态都从这里读取;
        /// 着色器未声明该绑定时返回 false,不影响其余资源
        /// </summary>
        /// <returns>true 表示绑定成功</returns>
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
        /// <summary>
        /// 针对指定描述符集数组执行自动关联
        /// </summary>
        /// <param name="dsets">目标描述符集数组</param>
        void    autoAttachTo(DSets& dsets);
        /// <summary>
        /// 对 push 集的 CPU 绑定表执行自动关联(这些 set 没有描述符集)
        /// </summary>
        void    autoAttachPush();
        /// <summary>
        /// 纹理重建通知:按 (set,slot) 幂等订阅,重复绑定会替换旧回调
        /// </summary>
        /// <param name="texture">纹理指针</param>
        /// <param name="set">描述符集索引</param>
        /// <param name="slot">绑定槽位</param>
        /// <param name="ranges">数据字节范围</param>
        /// <param name="offsets">数据偏移</param>
        void    watchTexture(TexPtr texture,uint16 set,uint16 slot,const uint64s& ranges,const uint64s& offsets);
        /// <summary>
        /// 退订指定纹理的全部槽位(换贴图/析构时调用)
        /// </summary>
        /// <param name="texture">要退订的纹理裸指针</param>
        void    unwatchTexture(FETexture* texture);
        /// <summary>
        /// 退订全部纹理重建通知(析构时调用)
        /// </summary>
        void    unwatchAllTextures();
        /// <summary>
        /// 查询指定 set/slot 当前绑定的纹理
        /// </summary>
        /// <param name="set">描述符集索引</param>
        /// <param name="slot">绑定槽位</param>
        /// <returns>纹理指针,该槽位未绑定纹理时返回 nullptr</returns>
        FETexture* queryBoundTexture(uint16 set,uint16 slot) const;
        /// <summary>
        /// 收集当前绑定表中的纹理对象(按指针去重)
        /// </summary>
        /// <param name="out">输出纹理指针列表</param>
        void    collectBoundTextures(std::vector<FETexture*>& out) const;
        /// <summary>
        /// 退订指定纹理在某个槽位上的通知(按 set/slot 精确移除)
        /// </summary>
        /// <param name="texture">纹理裸指针</param>
        /// <param name="set">描述符集索引</param>
        /// <param name="slot">绑定槽位</param>
        void    unwatchSlot(FETexture* texture,uint16 set,uint16 slot);
        /// <summary>
        /// 退订当前绑定表上的全部纹理通知
        /// </summary>
        void    unwatchBoundTextures();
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
        /// <summary>
        /// 以材质共享指针为键的哈希:直接取底层对象地址
        /// </summary>
        /// <param name="key">材质共享指针</param>
        /// <returns>哈希值</returns>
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
        /// <summary>
        /// 以材质裸指针为键的哈希
        /// </summary>
        /// <param name="key">材质裸指针</param>
        /// <returns>哈希值</returns>
        inline  size_t operator()(const FE::FEMaterial* key) const noexcept
        {
            std::hash<void*>    data;
            return  data((void*)key);
        }
    };
}
