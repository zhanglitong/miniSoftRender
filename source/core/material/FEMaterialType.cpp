
#include    "../../inc/material/FEMaterialType.hpp"
#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEBuffer.hpp"
#include    "../../inc/graphic/FEDevice.h"
#include    "../../inc/graphic/FEGPipeline.h"
#include    <algorithm>

namespace   FE
{
    /// <summary>
    /// 用材质级渲染状态覆盖管线创建参数:三态字段为 -1 时保持原值
    /// </summary>
    static  void    applyMaterialState(const FERenderState& st,FEPipeline::CreateInfo& ci)
    {
        mergeRenderState(ci._state,st);
    }

    FEMaterialType::FEMaterialType(FEContext& ctx,const String& program)
        : _ctx(ctx)
        , _program(program)
    {}

    FEMaterialType::~FEMaterialType()
    {
        /// 设备已销毁(退出阶段)时不再触碰 GPU 句柄
        if (!_ctx.hasDevice())
            return;
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        _passPipelines.clear();
        _variants.clear();
        _passShaders.clear();
        _params         =   nullptr;
        _paramMirror.clear();
        _paramCapacity  =   0;
    }

    uint32  FEMaterialType::allocInstance()
    {
        FEMutex::ScopeLock  lock(_instanceMutex);
        /// 先复用已释放的槽位,避免反复创建/销毁材质时实例下标无限增长
        if (!_freeInstances.empty())
        {
            uint32  result  =   _freeInstances.back();
            _freeInstances.pop_back();
            return  result;
        }
        return  _instanceCount ++;
    }

    void    FEMaterialType::freeInstance(uint32 id)
    {
        FEMutex::ScopeLock  lock(_instanceMutex);
        /// 越界或重复归还都会破坏槽位唯一性,这里只接受合法区间内的槽位
        if (id >= _instanceCount)
            return;
        for (auto var : _freeInstances)
        {
            if (var == id)
                return;
        }
        _freeInstances.emplace_back(id);
    }

    void    FEMaterialType::shrinkParams()
    {
        if (!_schema.valid() || !_ctx.hasDevice())
            return;
        /// 收缩要排序已释放槽位,按释放次数节流,避免逐个释放时反复排序
        uint32  instanceCount   =   0;
        uints   freed;
        {
            FEMutex::ScopeLock  lockInst(_instanceMutex);
            if (++ _freeSinceShrink < kShrinkFreeStep)
                return;
            _freeSinceShrink    =   0;
            if (_freeInstances.empty())
                return;
            instanceCount   =   _instanceCount;
            freed           =   _freeInstances;
        }
        FEMutex::ScopeLock  lockParam(_paramMutex);
        if (_params == nullptr)
            return;
        /// 已释放槽位升序排列,从水位线往下找仍被占用的最高槽位
        std::sort(freed.begin(),freed.end());
        uint32  need    =   instanceCount;
        while (need > 0 && std::binary_search(freed.begin(),freed.end(),need - 1))
            -- need;
        /// 槽位下标不做压缩(实例数据里保存着 matId,压缩要重建全部实例),
        /// 这里只归还缓冲容量:高于 need 的槽位暂时空闲,仍保留在空闲表里,
        /// 重新分配时会按需扩容回来
        const   uint32  floorCapacity   =   (_schema._capacity > 0) ? _schema._capacity : 64;
        const   uint32  target          =   (need > floorCapacity) ? need : floorCapacity;
        /// 收缩不到一半时不动:与 growParams 的 1.5 倍增长一起构成滞回
        if (_paramCapacity <= target * 2)
            return;
        /// 先按新长度重建,成功后再替换容量与镜像,失败时保持原状。
        /// 缓冲重建要访问设备,锁顺序与 growParams 一致(参数锁 → 设备锁)
        const   uint32  stride  =   _schema._stride;
        std::vector<uint8>  mirror(size_t(target) * stride,0);
        const   size_t  keep    =   (std::min)(mirror.size(),_paramMirror.size());
        if (keep > 0)
            memcpy(mirror.data(),_paramMirror.data(),keep);
        FEMutex::ScopeLock  lockGpu(_ctx.device().gpuMutex());
        if (!_params->resize(uint64(target) * stride))
        {
            LOG_ERR("FEMaterialType.shrinkParams(%s): resize failed!",_program.c_str());
            return;
        }
        _paramMirror.swap(mirror);
        _paramCapacity  =   target;
        _params->update(_paramMirror.data(),_paramMirror.size(),0);
    }

    void    FEMaterialType::setSchema(const FEMaterialSchema& schema)
    {
        /// schema 由首个使用该类型的管线提供,一旦建立不再变更
        if (_schema.valid())
            return;
        _schema         =   schema;
        _params         =   nullptr;
        _paramCapacity  =   0;
        _paramMirror.clear();
        if (!_schema.valid() || !_ctx.hasDevice())
            return;
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        _params =   _ctx.device().createSBO();
        if (_params == nullptr)
        {
            LOG_ERR("FEMaterialType.setSchema(%s): createSBO failed!",_program.c_str());
            return;
        }
        /// 预留槽位:不足时由 writeParams 按需扩容(扩容会通知材质重新绑定)
        const   uint32  capacity    =   (_schema._capacity > 0) ? _schema._capacity : 64;
        _paramCapacity  =   capacity;
        _paramMirror.assign(size_t(capacity) * _schema._stride,0);
        if (!_params->create({uint64(_paramCapacity) * _schema._stride,HOST_COHERENT_BIT}))
        {
            LOG_ERR("FEMaterialType.setSchema(%s): create param buffer failed!",_program.c_str());
            _params         =   nullptr;
            _paramCapacity  =   0;
            _paramMirror.clear();
            return;
        }
        _params->update(_paramMirror.data(),_paramMirror.size(),0);
    }

    void    FEMaterialType::writeParams(uint32 matId,const void* data,uint32 length)
    {
        if (!_schema.valid() || data == nullptr)
            return;
        const   uint32  stride  =   _schema._stride;
        const   uint32  copy    =   (length < stride) ? length : stride;
        FEMutex::ScopeLock  lock(_paramMutex);
        /// 槽位越界时扩容:按 1.5 倍增长,避免逐个材质扩容反复重建缓冲
        if (matId >= _paramCapacity)
            growParams(matId + 1 + (matId >> 1));
        if (_params == nullptr || matId >= _paramCapacity)
            return;
        uint8*  slot    =   _paramMirror.data() + size_t(matId) * stride;
        memset(slot,0,stride);
        memcpy(slot,data,copy);
        _params->update(slot,stride,uint64(matId) * stride);
    }

    void    FEMaterialType::growParams(uint32 capacity)
    {
        if (!_schema.valid() || capacity <= _paramCapacity || !_ctx.hasDevice())
            return;
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        if (_params == nullptr)
            return;
        const   uint32  stride  =   _schema._stride;
        /// 保留已有槽位数据:扩容后整块回传,新槽位补零
        uint8s          mirror(size_t(capacity) * stride,0);
        if (!_paramMirror.empty())
            memcpy(mirror.data(),_paramMirror.data(),_paramMirror.size());
        _paramMirror.swap(mirror);
        _paramCapacity  =   capacity;
        if (!_params->resize(uint64(_paramCapacity) * stride))
        {
            LOG_ERR("FEMaterialType.growParams(%s): resize failed!",_program.c_str());
            return;
        }
        _params->update(_paramMirror.data(),_paramMirror.size(),0);
    }

    bool    FEMaterialType::queryPipelines(const String& prefix,Variant& var) const    
    {
        /// 完整名命中(如计算管线 "computeCull/default"):一种管线覆盖全部图元
        Pipeline    exact;
        if (_ctx.device().pipelines().query(prefix,exact))
        {
            for (auto& pl : var._pipelines)
                pl  =   exact;
            return  true;
        }
        /// 图形管线按 "前缀/图元名" 逐项查询,
        /// 未覆盖的图元沿用最近一次命中的管线,避免个别图元缺失导致不可用
        Pipeline    validPL =   nullptr;
        for (uint8 i = 0; i < EPrimitive::PRI_MAX; ++i)
        {
            Pipeline    temp;
            String      plName  =   prefix + String("/") + String(nameOfEnum(EPrimitive(i)));
            if (_ctx.device().pipelines().query(plName,temp))
            {
                validPL             =   temp;
                var._pipelines[i]   =   temp;
            }
        }
        if (validPL == nullptr)
            return  false;
        for (auto& pl : var._pipelines)
        {
            if (pl == nullptr)
                pl  =   validPL;
        }
        return  true;
    }

    const   FEMaterialType::Variant*    FEMaterialType::ensureVariant(const String& prefix)
    {
        /// 管线查询会访问引擎共享缓存,必须与渲染帧互斥
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        auto    itr =   _variants.find(prefix);
        if (itr != _variants.end())
            return  &itr->second;
        Variant var;
        if (!queryPipelines(prefix,var))
            return  nullptr;
        /// 材质参数表由首个命中的管线 XML 声明(同类型各前缀布局一致)
        setSchema(var._pipelines[0]->cInfo()._materials);
        var._pushSetMask    =   var._pipelines[0]->cInfo()._pushSetMask;
        auto    result  =   _variants.emplace(prefix,std::move(var));
        return  &result.first->second;
    }

    void    FEMaterialType::fillStateKey(const FEPipeline::CreateInfo& ci,PassPipelineKey& key)
    {
        /// 直接复用管线状态作为缓存键,模板开关归一化为实际值便于去重
        key._state  =   ci._state;
        key._state._stencilEnable   =   int8(ci._state._stencil._enable ? 1 : 0);
    }

    Pipeline    FEMaterialType::pipelineForState(   const String& prefix
                                                ,   const Variant& var
                                                ,   EPrimitive pri
                                                ,   const FERenderState& state)
    {
        Pipeline    basePl  =   var._pipelines[uint(pri)];
        /// 无状态覆盖时直接复用母版,避免每帧加锁与查表
        if (basePl == nullptr || state.isDefault())
            return  basePl;

        FEPipeline::CreateInfo  cInfo   =   basePl->cInfo();
        applyMaterialState(state,cInfo);

        PassPipelineKey key;
        key._variant        =   prefix;
        key._pass           =   "state";
        key._pri            =   pri;
        key._sampleCount    =   cInfo._sampleCount;
        key._colorCount     =   cInfo._colorAttachmentCount;
        key._colorFormat    =   cInfo._colorFormatOverride ? int(cInfo._colorFormat) : -1;
        key._depthFormat    =   cInfo._depthFormatOverride ? int(cInfo._depthFormat) : -1;
        fillStateKey(cInfo,key);

        {
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            auto    it  =   _passPipelines.find(key);
            if (it != _passPipelines.end())
                return  it->second;
        }

        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        auto    it  =   _passPipelines.find(key);
        if (it != _passPipelines.end())
            return  it->second;

        auto    pl  =   _ctx.device().createGPipeline();
        if (pl == nullptr || !pl->create(cInfo))
            return  nullptr;

        pl->setName(basePl->name() + ".state");
        /// 复用同一控制块:GPipeline → Pipeline 上转,不能从裸指针重建
        Pipeline    result  =   static_cast<FEPipeline*>(pl.get());
        _passPipelines.emplace(key,result);
        return  result;
    }
    Pipeline    FEMaterialType::pipelineForPass(    const String& prefix
                                                ,   const Variant& var
                                                ,   EPrimitive pri
                                                ,   const FEPassDesc& pass
                                                ,   bool swapFs
                                                ,   const String& program
                                                ,   const FERenderState& state)
    {
        const   FEPassState&    passState   =   pass._state;
        const   String&         passName    =   passState._shaderPass;
        Pipeline    basePl  =   var._pipelines[uint(pri)];
        if (basePl == nullptr)
            return  nullptr;
        /// 与母版完全一致且材质无状态覆盖时直接复用,标准趟不额外克隆管线
        if (!swapFs && passState._pipeline.empty() && passState._extraLayouts.empty()
            && passState._sampleCount == 0 && passState._colorAttachmentCount == 1
            && passState._depthTest && passState._depthWrite && !passState._blend
            && passState._cullMode < 0 && passState._colorFormat == FMT_NONE
            && passState._depthCompare == FEDC_INHERIT && !passState._depthBias
            && !passState._premultipliedAlpha && !passState._stencil._enable
            && state.isDefault())
            return  basePl;

        /// 生效状态:母版 XML 默认值 → 材质状态 → 趟状态
        FEPipeline::CreateInfo  cInfo   =   basePl->cInfo();
        applyMaterialState(state,cInfo);
        cInfo._colorAttachmentCount =   passState._colorAttachmentCount;
        if (passState._sampleCount > 0)
            cInfo._sampleCount      =   passState._sampleCount;
        cInfo._state._depthTest         =   passState._depthTest ? 1 : 0;
        cInfo._state._depthWrite        =   passState._depthWrite ? 1 : 0;
        cInfo._state._blend             =   passState._blend ? 1 : 0;
        cInfo._state._premultipliedAlpha=   passState._premultipliedAlpha ? 1 : 0;
        if (passState._cullMode >= 0)
            cInfo._state._cullMode      =   int8(passState._cullMode);
        if (passState._colorFormat != FMT_NONE)
        {
            cInfo._colorFormat          =   passState._colorFormat;
            cInfo._colorFormatOverride  =   true;
        }
        if (passState._depthFormat != FMT_NONE)
        {
            cInfo._depthFormat          =   passState._depthFormat;
            cInfo._depthFormatOverride  =   true;
        }
        if (passState._depthCompare != FEDC_INHERIT)
            cInfo._state._depthCompare  =   int8(passState._depthCompare);
        /// 趟显式声明深度偏移/模板时覆盖,否则保留材质状态
        if (passState._depthBias)
        {
            cInfo._state._depthBias         =   1;
            cInfo._state._depthBiasConstant =   passState._depthBiasConstant;
            cInfo._state._depthBiasSlope    =   passState._depthBiasSlope;
            cInfo._state._depthBiasClamp    =   passState._depthBiasClamp;
        }
        if (passState._stencil._enable)
        {
            cInfo._state._stencil           =   passState._stencil;
            cInfo._state._stencilEnable     =   1;
        }
        /// 追加趟级全局布局(如 OIT 的 set 1):按布局自身的 set 号落位,
        /// 不能简单追加到末尾——母版布局可能已占用更大的 set 号
        /// (如 descriptor index 的纹理描述符数组固定在 set 2)
        for (auto& layout : passState._extraLayouts)
        {
            if (layout == nullptr)
                continue;
            const   uint32  setNumber   =   layout->cInfo()._setNumber;
            if (cInfo._dsLayouts.size() <= setNumber)
                cInfo._dsLayouts.resize(size_t(setNumber) + 1);
            cInfo._dsLayouts[setNumber] =   layout;
        }

        PassPipelineKey key;
        key._variant        =   prefix;
        key._pass           =   swapFs ? passName : String("state");
        key._template       =   passState._pipeline;
        key._pri            =   pri;
        key._sampleCount    =   cInfo._sampleCount;
        key._colorCount     =   cInfo._colorAttachmentCount;
        key._colorFormat    =   cInfo._colorFormatOverride ? int(cInfo._colorFormat) : -1;
        key._depthFormat    =   cInfo._depthFormatOverride ? int(cInfo._depthFormat) : -1;
        fillStateKey(cInfo,key);

        {
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            auto    it  =   _passPipelines.find(key);
            if (it != _passPipelines.end())
                return  it->second;
        }

        /// 加载趟着色器可能访问设备缓存,必须在锁外执行。
        /// 顶点着色器可选:缺失时沿用母版(如 selection/oit 只替换片元阶段)
        Shader  vs  =   nullptr;
        Shader  fs  =   nullptr;
        if (swapFs)
        {
            vs  =   passShader(program,passName,ST_VERTEX_BIT);
            fs  =   passShader(program,passName,ST_FRAGMENT_BIT);
            if (fs == nullptr)
            {
                /// 缓存缺失结果:避免每帧逐组重复尝试加载文件
                FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
                _passPipelines.emplace(key,nullptr);
                return  nullptr;
            }
        }

        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        auto    it  =   _passPipelines.find(key);
        if (it != _passPipelines.end())
            return  it->second;

        if (swapFs)
        {
            /// 按 stage 类型替换着色器:XML 的 shader 顺序不固定;
            /// vs 缺失时保留母版顶点阶段
            for (auto& shader : cInfo._shaders)
            {
                if (shader == nullptr)
                    continue;
                if (shader->cInfo()._shaderType == ST_FRAGMENT_BIT)
                    shader  =   fs;
                else if (vs != nullptr && shader->cInfo()._shaderType == ST_VERTEX_BIT)
                    shader  =   vs;
            }
        }

        auto    pl  =   _ctx.device().createGPipeline();
        if (pl == nullptr || !pl->create(cInfo))
            return  nullptr;

        pl->setName(basePl->name() + "." + key._pass);
        /// 复用同一控制块:GPipeline → Pipeline 上转,不能从裸指针重建
        Pipeline    result  =   static_cast<FEPipeline*>(pl.get());
        _passPipelines.emplace(key,result);
        return  result;
    }
    Shader  FEMaterialType::passShader(const String& program,const String& pass,ShaderTypes stage) const
    {
        if (program.empty() || pass.empty())
            return  nullptr;

        const   bool    isVertex    =   (stage == ST_VERTEX_BIT);
        const   String  cacheKey    =   program + "/" + pass + (isVertex ? ".vert" : ".frag");
        FEContext&      ctx         =   const_cast<FEContext&>(_ctx);

        {
            FEMutex::ScopeLock  lock(ctx.device().gpuMutex());
            auto    it  =   _passShaders.find(cacheKey);
            if (it != _passShaders.end())
                return  it->second;
        }

        String  absPath =   _ctx.resourcePath();
        /// 资源根路径可能不带结尾分隔符(如 FEViewer 的 ".../bin"),
        /// 直接拼接会得到 "bindata/...",这里补齐分隔符
        if (!absPath.empty() && absPath.back() != '/' && absPath.back() != '\\')
            absPath +=  '/';
        absPath +=  "data/shader/cache/" + program + "/shader." + pass
                 +  (isVertex ? ".vert.spv" : ".frag.spv");

        auto    buf =   FEBuffer::loadFile(ctx,absPath.c_str());
        if (buf == nullptr)
            return  nullptr;

        auto    shader  =   ctx.device().createShader();
        FEShader::CreateInfo    sci;
        sci._shaderType =   stage;
        sci._buffer     =   buf;
        if (shader == nullptr || !shader->create(sci))
            return  nullptr;

        FEMutex::ScopeLock  lock(ctx.device().gpuMutex());
        auto    it  =   _passShaders.find(cacheKey);
        if (it != _passShaders.end())
            return  it->second;
        _passShaders.emplace(cacheKey,shader);
        return  shader;
    }
}
