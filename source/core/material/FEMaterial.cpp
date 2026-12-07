
#include    "../inc/material/FEMaterial.hpp"
#include    "../inc/FEBuffer.hpp"
#include    "../inc/graphic/FEGPipeline.h"
#include    "../inc/graphic/FEDevice.h"
#include    "../inc/graphic/FEConstUuid.h"
#include    "../inc/graphic/FEPassBindings.h"
#include    "../inc/graphic/FECmdBuffer.h"

namespace   FE
{
    bool    FEMaterial::setup(const String& prefix)
    {
        /// 后台加载线程会与主线程同时创建材质:管线查询与描述符集分配必须互斥
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        /// 管线重载后趟变体必须按新母版管线重建,先丢弃旧缓存
        _passPipelines.clear();
        /// 1. 典型的管线建立，正确配置了管线的情况下,一种图元结构建立一种类型的管线
        /// 2. 用户自定义配置了指定类型图元的管线，没有全部覆盖,那么使用该类型填充其他类型
        ///    避免一些错误
        Pipeline    validPL =   nullptr;
        for (uint8 i = 0; i < EPrimitive::PRI_MAX; ++i)
        {
            Pipeline    temp;
            String      plName  =   prefix + String("/") + String(nameOfEnum(EPrimitive(i)));
            if(_ctx.device().pipelines().query(plName,temp))
            {
                validPL         =   temp;
                _pipelines[i]   =   temp;
            }
        }
        if (validPL)
        {
            for (auto& var : _pipelines)
            {
                if (var == nullptr) var =   validPL;
            }
        }
        for (auto& var: _pipelines)
        {
            if (var == nullptr) continue;
            _dsets  =   _pipelines[0]->createDSets();
            break;
        }
        if (_dsets.empty())
            return  false;
        return  !_dsets.empty();
    }
    void    FEMaterial::appDynamicState(CMDPtr cmd,EPrimitive pri)
    {
        cmd->setPrimitiveTopology(pri);
        /// 设置动态光栅化状态 (验证层要求: bindPipeline 后必须设置所有启用的动态状态)
        cmd->setCullMode(pri == PRI_LINES || pri == PRI_LINE_STRIP ? CullMode::CM_NULL : CullMode::CM_BACK);
        cmd->setDepthTest(true);
        if (pri == PRI_LINES || pri == PRI_LINE_STRIP)
            cmd->setLineWidth(1.0f);
        auto    pl  =   _pipelines[uint(pri)];
        if (pushConstantSize() && pushConstantData() != nullptr && pl)
        {
            cmd->pushConstants(  pl
                                ,pl->cInfo()._pushConstantStage.data()
                                ,0
                                ,pushConstantSize()
                                ,pushConstantData());
        }
    }
    DSet    FEMaterial::query(uint16 set)
    {
        for (auto& var: _dsets)
        {
            if (var->cInfo()._set != set)
                continue;
            else
                return  var;
        }
        return  nullptr;
    }

    bool    FEMaterial::bind(uint16 set,uint16 bind,const Objects& objects,const uint64s& ranges,const uint64s& offsets)
    {
        return  bindTo(_dsets,set,bind,objects,ranges,offsets);
    }
    bool    FEMaterial::bindTo(DSets& dsets,uint16 set,uint16 bind,const Objects& objects,const uint64s& ranges,const uint64s& offsets)
    {
        /// 描述符写入(vkUpdateDescriptorSets)不能与渲染线程并发
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        if (dsets.empty())
            return  false;
        for (auto& dset : dsets)
        {
            if (dset == nullptr || dset->cInfo()._set != set)
                continue;
            return  dset->setBinding(bind,objects,ranges,offsets);
        }
        return  false;
    }
    bool    FEMaterial::bindTexture(uint16 set,uint16 slot,TexPtr texture,
                                    const uint64s& ranges,const uint64s& offsets)
    {
        if (texture == nullptr)
            return  false;
        if (!bind(set,slot,{texture.get()},ranges,offsets))
            return  false;
        watchTexture(texture,set,slot,ranges,offsets);
        return  true;
    }
    bool    FEMaterial::bindTextureTo(DSets& dsets,uint16 set,uint16 slot,TexPtr texture,
                                      const uint64s& ranges,const uint64s& offsets)
    {
        if (texture == nullptr)
            return  false;
        if (!bindTo(dsets,set,slot,{texture.get()},ranges,offsets))
            return  false;
        watchTexture(texture,set,slot,ranges,offsets);
        return  true;
    }
    void    FEMaterial::watchTexture(TexPtr texture,uint16 set,uint16 slot,
                                     const uint64s& ranges,const uint64s& offsets)
    {
        if (texture == nullptr)
            return;
        /// 同一纹理同一槽位只订阅一次(bindAllTextures 会被反复调用)
        for (auto& rec : _texBindings)
        {
            if (rec._texture == texture.get() && rec._set == set && rec._bind == slot)
                return;
        }
        TexBinding  rec;
        rec._texture    =   texture.get();
        rec._set        =   set;
        rec._bind       =   slot;
        rec._ranges     =   ranges;
        rec._offsets    =   offsets;
        _texBindings.push_back(rec);
        /// 用 {this, lambda} 注册对象跟踪,换贴图/析构时可按 this 退订
        texture->notify()   +=  {this,[this,set,slot,ranges,offsets](Object sender)
        {
            /// 纹理重建(create 参数变化)后按原槽位重绑
            if (sender != nullptr)
                bind(set,slot,{sender},ranges,offsets);
        }};
    }
    void    FEMaterial::unwatchTexture(FETexture* texture)
    {
        if (texture == nullptr)
            return;
        texture->notify()   -=  this;
        auto    itr =   std::remove_if(_texBindings.begin(),_texBindings.end(),
                                       [texture](const TexBinding& rec)
        {
            return  rec._texture == texture;
        });
        _texBindings.erase(itr,_texBindings.end());
    }
    void    FEMaterial::unwatchAllTextures()
    {
        for (auto& rec : _texBindings)
        {
            if (rec._texture != nullptr)
                rec._texture->notify()  -=  this;
        }
        _texBindings.clear();
    }
    void    FEMaterial::update()
    {
        /// 描述符集更新会立即提交到设备,需与渲染线程互斥
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        /// push constant 数据由 cmd->pushConstants 在 draw 前直接下发
        /// (WebGPU 走 wgpuRenderPassEncoderSetImmediates),无需 UBO 中转。
        for (auto& var : _dsets)
        {
            var->update();
        }
    }

    void    FEMaterial::autoAttach()
    {
        autoAttachTo(_dsets);
    }
    void    FEMaterial::autoAttachTo(DSets& dsets)
    {
        /// 查询设备级 UBO 缓存并写描述符,缓存与描述符都需要与主线程互斥
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        /// push constant 数据由 cmd->pushConstants 在 draw 前直接下发:
        ///   - Vulkan: vkCmdPushConstants
        ///   - WebGPU: wgpuRenderPassEncoderSetImmediates(var<immediate>)
        /// 因此 _point 不再作为描述符 binding,此处只处理 ubo/texture 的自动关联。
        for (auto& dset: dsets)
        {
            auto&   binds   =   dset->cInfo()._binds;
            for (auto& bind: binds)
            {
                switch(bind._type)
                {
                case DT_UNIFORM_BUFFER:
                    {
                        if (bind._name == "_camera")
                        {
                            auto    object  =   _ctx.device().queryCache(FEConstUuid::CameraUBOId);
                            dset->setBinding(bind._binding,{object});
                        }
                        else if (bind._binding == SB_Global)
                        {
                            /// 引擎全局 UBO:天空环境 + 选中高亮,按槽位匹配(块名因着色而异)
                            auto    object  =   _ctx.device().queryCache(FEConstUuid::GlobalUBOId);
                            dset->setBinding(bind._binding,{object});
                        }
                    }
                    break;
                case DT_STORAGE_BUFFER:
                    {
                        if (bind._name == "_lights")
                        {
                            auto    object  =   _ctx.device().queryCache(FEConstUuid::LightsId);
                            dset->setBinding(bind._binding,{object});
                        }
                    }
                    break;
                }
            }
        }
    }
    Pipeline    FEMaterial::pipelineForPass(EPrimitive pri,const FEPassDesc& pass)
    {
        const   FEPassState&    state       =   pass._state;
        const   String&         passName    =   state._shaderPass;
        const   bool            swapFs      =   !(passName.empty() || passName == "base");
        /// 材质可拒绝某一趟(如文本没有 selection 着色器)
        if (swapFs && !supportsPass(passName))
            return  nullptr;
        /// 与母版完全一致时直接复用,标准趟不额外克隆管线
        if (!swapFs && state._pipeline.empty() && state._extraLayouts.empty() && state._sampleCount == 0
            && state._colorAttachmentCount == 1 && state._depthTest
            && state._depthWrite && !state._blend && state._cullMode < 0
            && state._colorFormat == FMT_NONE && state._depthCompare == FEDC_INHERIT
            && !state._depthBias && !state._premultipliedAlpha && !state._stencil._enable)
            return  pipeline(pri);

        PassPipelineKey key;
        key._pass          =   swapFs ? passName : String("state");
        key._template      =   state._pipeline;
        key._pri           =   pri;
        key._sampleCount   =   state._sampleCount;
        key._colorCount    =   state._colorAttachmentCount;
        key._depthTest     =   state._depthTest;
        key._depthWrite    =   state._depthWrite;
        key._blend         =   state._blend;
        key._premultipliedAlpha =   state._premultipliedAlpha;
        key._cullMode      =   state._cullMode;
        key._colorFormat   =   int(state._colorFormat);
        key._depthFormat   =   int(state._depthFormat);
        key._depthCompare  =   state._depthCompare;
        key._depthBias     =   state._depthBias;
        key._biasConst     =   int(state._depthBiasConstant * 100000.0f);
        key._biasSlope     =   int(state._depthBiasSlope * 100000.0f);
        key._biasClamp     =   int(state._depthBiasClamp * 100000.0f);
        key._stencilEnable =   state._stencil._enable;
        key._stencilCompare=   state._stencil._compare;
        key._stencilFail   =   state._stencil._failOp;
        key._stencilDepthFail = state._stencil._depthFailOp;
        key._stencilPass   =   state._stencil._passOp;

        {
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            auto    it  =   _passPipelines.find(key);
            if (it != _passPipelines.end())
                return  it->second;
        }

        Pipeline    basePl  =   pipeline(pri);
        if (basePl == nullptr)
            return  nullptr;

        /// 加载趟着色器可能访问设备缓存,必须在锁外执行。
        /// 顶点着色器可选:缺失时沿用母版(如 selection/oit 只替换片元阶段)
        Shader  vs  =   nullptr;
        Shader  fs  =   nullptr;
        if (swapFs)
        {
            vs  =   passShader(passName,ST_VERTEX_BIT);
            fs  =   passShader(passName,ST_FRAGMENT_BIT);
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

        FEPipeline::CreateInfo  cInfo   =   basePl->cInfo();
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
        /// 复用母版描述符集布局(set 0),再追加趟级全局布局(如 OIT 的 set 1):
        /// 趟着色器不声明全部材质绑定,不能按反射重建,否则与母版 dsets 不兼容
        cInfo._dsLayouts    =   basePl->cInfo()._dsLayouts;
        for (auto& layout : state._extraLayouts)
        {
            if (layout != nullptr)
                cInfo._dsLayouts.push_back(layout);
        }
        cInfo._colorAttachmentCount =   state._colorAttachmentCount;
        if (state._sampleCount > 0)
            cInfo._sampleCount      =   state._sampleCount;
        cInfo._enableDepthTest      =   state._depthTest;
        cInfo._enableDepthWrite     =   state._depthWrite;
        cInfo._enableColorBlend     =   state._blend;
        cInfo._premultipliedAlpha   =   state._premultipliedAlpha;
        if (state._cullMode >= 0)
            cInfo._cullModeOverride =   state._cullMode;
        if (state._colorFormat != FMT_NONE)
        {
            cInfo._colorFormat          =   state._colorFormat;
            cInfo._colorFormatOverride  =   true;
        }
        if (state._depthFormat != FMT_NONE)
        {
            cInfo._depthFormat          =   state._depthFormat;
            cInfo._depthFormatOverride  =   true;
        }
        cInfo._depthCompare     =   state._depthCompare;
        cInfo._depthBiasEnable  =   state._depthBias;
        cInfo._depthBiasConstant=   state._depthBiasConstant;
        cInfo._depthBiasSlope   =   state._depthBiasSlope;
        cInfo._depthBiasClamp   =   state._depthBiasClamp;
        cInfo._stencil          =   state._stencil;

        auto    pl  =   _ctx.device().createGPipeline();
        if (pl == nullptr || !pl->create(cInfo))
            return  nullptr;

        pl->setName(basePl->name() + "." + key._pass);
        /// 复用同一控制块:GPipeline → Pipeline 上转,不能从裸指针重建
        Pipeline    result  =   pl;
        _passPipelines.emplace(key,result);
        return  result;
    }
    void    FEMaterial::bind(CMDPtr cmd,const FEPassBindings* bindings,FEGPipeline* pl)
    {
        if (cmd == nullptr || pl == nullptr)
            return;
        FECmdBuffer::DSetBind   binds   =   {};
        /// set 0 是材质资源,其后是趟声明的全局描述符集
        binds.dSets         =   dsets();
        if (bindings != nullptr)
            binds.dSets.insert(binds.dSets.end(),
                               bindings->globalDSets().begin(),
                               bindings->globalDSets().end());
        if (binds.dSets.empty())
            return;
        binds.firstSet      =   0;
        binds.offsetCount   =   0;
        binds.offsets       =   nullptr;
        binds.plBindPoint   =   PL_GRAPIC;
        binds.plLayout      =   pl->nativeLayout();
        cmd->bindDescriptors(binds);
    }
    Shader  FEMaterial::passShader(const String& pass,ShaderTypes stage) const
    {
        if (pass.empty())
            return  nullptr;

        const   String  program =   passShaderProgram(pass);
        if (program.empty())
            return  nullptr;

        const   bool    isVertex    =   (stage == ST_VERTEX_BIT);
        const   String  cacheKey    =   pass + (isVertex ? ".vert" : ".frag");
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
