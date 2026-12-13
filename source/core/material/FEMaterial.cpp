
#include    "../inc/material/FEMaterial.hpp"
#include    "../inc/FEBuffer.hpp"
#include    "../inc/graphic/FEGPipeline.h"
#include    "../inc/graphic/FEDevice.h"
#include    "../inc/graphic/FEConstUuid.h"
#include    "../inc/graphic/FEPassBindings.h"
#include    "../inc/graphic/FECmdBuffer.h"

namespace   FE
{
    /// <summary>
    /// 用材质级渲染状态覆盖管线创建参数:三态字段为 -1 时保持原值
    /// </summary>
    static  void    applyMaterialState(const FEMaterialState& st,FEPipeline::CreateInfo& ci)
    {
        if (st._cullMode >= 0)
            ci._cullModeOverride        =   st._cullMode;
        if (st._depthTest >= 0)
            ci._enableDepthTest         =   st._depthTest != 0;
        if (st._depthWrite >= 0)
            ci._enableDepthWrite        =   st._depthWrite != 0;
        if (st._blend >= 0)
            ci._enableColorBlend        =   st._blend != 0;
        if (st._premultipliedAlpha >= 0)
            ci._premultipliedAlpha      =   st._premultipliedAlpha != 0;
        if (st._depthCompare != FEDC_INHERIT)
            ci._depthCompare            =   st._depthCompare;
        if (st._depthBias >= 0)
        {
            ci._depthBiasEnable         =   st._depthBias != 0;
            ci._depthBiasConstant       =   st._depthBiasConstant;
            ci._depthBiasSlope          =   st._depthBiasSlope;
            ci._depthBiasClamp          =   st._depthBiasClamp;
        }
        if (st._depthBounds >= 0)
        {
            ci._depthBoundsEnable       =   st._depthBounds != 0;
            ci._depthBoundsMin          =   st._depthBoundsMin;
            ci._depthBoundsMax          =   st._depthBoundsMax;
        }
        if (st._stencilEnable >= 0)
        {
            ci._stencil                 =   st._stencil;
            ci._stencil._enable         =   st._stencilEnable != 0;
        }
        if (st._blendSrcColor >= 0)
            ci._blendSrcColor           =   st._blendSrcColor;
        if (st._blendDstColor >= 0)
            ci._blendDstColor           =   st._blendDstColor;
        if (st._blendColorOp >= 0)
            ci._blendColorOp            =   st._blendColorOp;
        if (st._blendSrcAlpha >= 0)
            ci._blendSrcAlpha           =   st._blendSrcAlpha;
        if (st._blendDstAlpha >= 0)
            ci._blendDstAlpha           =   st._blendDstAlpha;
        if (st._blendAlphaOp >= 0)
            ci._blendAlphaOp            =   st._blendAlphaOp;
        if (st._fillMode >= 0)
            ci._fillMode                =   st._fillMode;
        if (st._frontFace >= 0)
            ci._frontFace               =   st._frontFace;
        if (st._lineWidth > 0.0f)
            ci._lineWidth               =   st._lineWidth;
        if (st._colorWriteMask >= 0)
            ci._colorWriteMask          =   uint32(st._colorWriteMask);
    }

    bool    FEMaterial::setup(const String& prefix)
    {
        /// 管线查询会访问引擎共享缓存,必须与渲染帧互斥。
        /// (描述符池分配由 VKGPipeline/VKCPipeline 内部 _poolMutex 保护)
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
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
        /// 重建描述符集前先撤掉旧绑定上的纹理订阅,避免旧纹理回调残留
        unwatchBoundTextures();
        _dsets.clear();
        _pushBindings.clear();
        _pushSetMask    =   0;
        if (validPL == nullptr)
            return  false;
        _pushSetMask    =   _pipelines[0]->cInfo()._pushSetMask;
        _dsets          =   _pipelines[0]->createDSets();
        /// createDSets 返回与布局等长的数组:下标即 set 号,push 集为 nullptr。
        /// 长度不符或非 push 集缺失都表示创建失败
        const   auto&   layouts =   _pipelines[0]->cInfo()._dsLayouts;
        if (_dsets.size() != layouts.size())
        {
            LOG_ERR(   "FEMaterial.setup: createDSets size mismatch, expect %u got %u"
                   ,   uint(layouts.size())
                   ,   uint(_dsets.size()));
            _dsets.clear();
            return  false;
        }
        for (size_t i = 0; i < layouts.size(); ++i)
        {
            if (_dsets[i] != nullptr)
                continue;
            if (i >= 32 || (_pushSetMask & (1u << i)) == 0 || layouts[i] == nullptr)
            {
                LOG_ERR("FEMaterial.setup: descriptor set[%u] missing",uint(i));
                _dsets.clear();
                _pushBindings.clear();
                return  false;
            }
            /// 依据布局建立 push 集的 CPU 绑定表(该 set 不分配描述符集)
            Bindings    binds;
            for (auto& lb : layouts[i]->cInfo()._bindings)
            {
                Binding b;
                b._binding  =   lb._binding;
                b._type     =   lb._descriptorType;
                b._name     =   lb._name;
                b._typeName =   lb._typeName;
                binds.push_back(b);
            }
            _pushBindings[uint16(i)]    =   std::move(binds);
        }
        return  true;
    }
    void    FEMaterial::appDynamicState(CMDPtr cmd,EPrimitive pri)
    {
        cmd->setPrimitiveTopology(pri);
        const   bool    isLine  =   (pri == PRI_LINES || pri == PRI_LINE_STRIP);
        auto    pl  =   _pipelines[uint(pri)];
        /// 以母版管线 XML 默认值为基线,再用材质状态覆盖(避免逐组拷贝 CreateInfo)
        const   FEPipeline::CreateInfo* ci  =   (pl != nullptr) ? &pl->cInfo() : nullptr;
        const   FEMaterialState& st =   _renderState;

        int     cull        =   st._cullMode;
        if (cull < 0)
            cull            =   (ci != nullptr) ? ci->_cullModeOverride : -1;
        if (cull < 0)
            cull            =   isLine ? int(CullMode::CM_NULL) : int(CullMode::CM_BACK);
        const   bool    depthTest   =   (st._depthTest >= 0)
                                    ?   (st._depthTest != 0)
                                    :   (ci != nullptr ? ci->_enableDepthTest : true);
        const   bool    depthWrite  =   (st._depthWrite >= 0)
                                    ?   (st._depthWrite != 0)
                                    :   (ci != nullptr ? ci->_enableDepthWrite : true);
        const   int     depthCmp    =   (st._depthCompare != FEDC_INHERIT)
                                    ?   st._depthCompare
                                    :   ((ci != nullptr && ci->_depthCompare >= 0)
                                        ? ci->_depthCompare : FEDC_LESS_EQUAL);
        const   bool    biasEnable  =   (st._depthBias >= 0)
                                    ?   (st._depthBias != 0)
                                    :   (ci != nullptr ? ci->_depthBiasEnable : false);
        const   float   biasConst   =   (st._depthBias >= 0)
                                    ?   st._depthBiasConstant
                                    :   (ci != nullptr ? ci->_depthBiasConstant : 0.0f);
        const   float   biasSlope   =   (st._depthBias >= 0)
                                    ?   st._depthBiasSlope
                                    :   (ci != nullptr ? ci->_depthBiasSlope : 0.0f);
        const   float   biasClamp   =   (st._depthBias >= 0)
                                    ?   st._depthBiasClamp
                                    :   (ci != nullptr ? ci->_depthBiasClamp : 0.0f);
        const   bool    bounds      =   (st._depthBounds >= 0)
                                    ?   (st._depthBounds != 0)
                                    :   (ci != nullptr ? ci->_depthBoundsEnable : false);
        const   float   boundsMin   =   (st._depthBounds >= 0)
                                    ?   st._depthBoundsMin
                                    :   (ci != nullptr ? ci->_depthBoundsMin : 0.0f);
        const   float   boundsMax   =   (st._depthBounds >= 0)
                                    ?   st._depthBoundsMax
                                    :   (ci != nullptr ? ci->_depthBoundsMax : 1.0f);
        FEStencilState  stencil;
        if (st._stencilEnable >= 0)
        {
            stencil =   st._stencil;
            stencil._enable =   st._stencilEnable != 0;
        }
        else if (ci != nullptr)
            stencil =   ci->_stencil;
        const   int     frontFace   =   (st._frontFace >= 0)
                                    ?   st._frontFace
                                    :   (ci != nullptr ? ci->_frontFace : int(FEFF_COUNTER_CLOCKWISE));
        const   int     fillMode    =   (st._fillMode >= 0)
                                    ?   st._fillMode
                                    :   (ci != nullptr ? ci->_fillMode : int(FEFM_FILL));
        const   float   lineWidth   =   (st._lineWidth > 0.0f)
                                    ?   st._lineWidth
                                    :   ((ci != nullptr && ci->_lineWidth > 0.0f) ? ci->_lineWidth : 1.0f);

        cmd->setCullMode(CullMode(cull));
        cmd->setDepthTest(depthTest);
        cmd->setDepthWrite(depthWrite);
        cmd->setDepthCompare(depthCmp);
        cmd->setDepthBias(biasEnable,biasConst,biasSlope,biasClamp);
        cmd->setDepthBounds(bounds,boundsMin,boundsMax);
        cmd->setStencil(stencil);
        cmd->setFrontFace(frontFace);
        cmd->setFillMode(fillMode);
        cmd->setBlendConstants(float4(st._blendConstants[0]
                                    ,st._blendConstants[1]
                                    ,st._blendConstants[2]
                                    ,st._blendConstants[3]));
        if (isLine || st._lineWidth > 0.0f)
            cmd->setLineWidth(lineWidth);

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
            if (var == nullptr || var->cInfo()._set != set)
                continue;
            else
                return  var;
        }
        return  nullptr;
    }

    /// <summary>
    /// 把一次绑定写入 CPU 绑定表(与 FEDSet::setBinding 语义一致)
    /// </summary>
    static  bool    setTableBinding(Bindings& binds,uint16 binding,const Objects& objects,const uint64s& ranges = {},const uint64s& offsets = {})
    {
        for (auto& var : binds)
        {
            if (var._binding != binding)
                continue;
            var._objects    =   objects;
            var._offsets    =   offsets;
            var._ranges     =   ranges;
            return  true;
        }
        return  false;
    }

    /// <summary>
    /// 在描述符集数组中查询指定 set/slot 绑定的纹理对象
    /// </summary>
    static  FETexture*  queryTextureIn(const DSets& dsets,uint16 set,uint16 slot)
    {
        for (auto& dset : dsets)
        {
            if (dset == nullptr || dset->cInfo()._set != set)
                continue;
            /// cInfo 以 const 暴露绑定表,这里与 VK 后端一致地去除只读限定
            for (auto& bind : const_cast<Bindings&>(dset->cInfo()._binds))
            {
                if (bind._binding != slot || bind._objects.empty())
                    continue;
                return  dynamic_cast<FETexture*>(bind._objects[0].get());
            }
            return  nullptr;
        }
        return  nullptr;
    }

    bool    FEMaterial::isPushSet(uint16 set) const
    {
        if (set >= _dsets.size() || set >= 32)
            return  false;
        return  _dsets[set] == nullptr && (_pushSetMask & (1u << set)) != 0;
    }

    bool    FEMaterial::bind(uint16 set,uint16 bind,const Objects& objects,const uint64s& ranges,const uint64s& offsets)
    {
        /// push 集没有描述符集,绑定数据写入 CPU 表,绘制时由命令缓冲推送
        if (isPushSet(set))
        {
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            auto    itr =   _pushBindings.find(set);
            if (itr == _pushBindings.end())
                return  false;
            return  setTableBinding(itr->second,bind,objects,ranges,offsets);
        }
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
    FETexture*  FEMaterial::queryBoundTexture(uint16 set,uint16 slot) const
    {
        if (isPushSet(set))
        {
            auto    itr =   _pushBindings.find(set);
            if (itr == _pushBindings.end())
                return  nullptr;
            for (auto& bind : const_cast<Bindings&>(itr->second))
            {
                if (bind._binding != slot || bind._objects.empty())
                    continue;
                return  dynamic_cast<FETexture*>(bind._objects[0].get());
            }
            return  nullptr;
        }
        return  queryTextureIn(_dsets,set,slot);
    }
    void    FEMaterial::collectBoundTextures(std::vector<FETexture*>& out) const
    {
        auto    append  =   [&out](const Bindings& binds)
        {
            for (auto& bind : const_cast<Bindings&>(binds))
            {
                for (auto& obj : bind._objects)
                {
                    FETexture*  tex =   dynamic_cast<FETexture*>(obj.get());
                    if (tex == nullptr)
                        continue;
                    bool    dup =   false;
                    for (auto* var : out)
                    {
                        if (var == tex)
                        {
                            dup =   true;
                            break;
                        }
                    }
                    if (!dup)
                        out.push_back(tex);
                }
            }
        };
        for (auto& dset : _dsets)
        {
            if (dset != nullptr)
                append(dset->cInfo()._binds);
        }
        for (auto& itr : _pushBindings)
            append(itr.second);
    }
    void    FEMaterial::unwatchSlot(FETexture* texture,uint16 set,uint16 slot)
    {
        if (texture == nullptr)
            return;
        const   uint64_t    token   =   (uint64_t(set) << 32) | uint64_t(slot);
        texture->notify().removeIf([this,token](void* obj,uint64_t tk)
        {
            return  obj == this && tk == token;
        });
    }
    void    FEMaterial::unwatchBoundTextures()
    {
        std::vector<FETexture*> textures;
        collectBoundTextures(textures);
        for (auto* var : textures)
        {
            if (var != nullptr)
                var->notify()   -=  this;
        }
    }
    bool    FEMaterial::bindTexture(uint16 set,uint16 slot,TexPtr texture,const uint64s& ranges,const uint64s& offsets)
    {
        if (texture == nullptr)
            return  false;
        /// 换绑前记录旧纹理,绑定成功后撤掉它在当前槽位的订阅,
        /// 避免旧纹理重建时把已替换的纹理又绑回来
        FETexture*  old =   queryBoundTexture(set,slot);
        if (!bind(set,slot,{texture.get()},ranges,offsets))
            return  false;
        if (old != nullptr && old != texture.get())
            unwatchSlot(old,set,slot);
        watchTexture(texture,set,slot,ranges,offsets);
        return  true;
    }
    bool    FEMaterial::bindTextureTo(DSets& dsets,uint16 set,uint16 slot,TexPtr texture,const uint64s& ranges,const uint64s& offsets)
    {
        if (texture == nullptr)
            return  false;
        /// 写入 _dsets 时走 bind(),push 集才会正确落到 CPU 绑定表
        const   bool        toSelf  =   (&dsets == &_dsets);
        FETexture*          old     =   toSelf ? queryBoundTexture(set,slot)
                                               : queryTextureIn(dsets,set,slot);
        const   bool        ok      =   toSelf ? bind(set,slot,{texture.get()},ranges,offsets)
                                               : bindTo(dsets,set,slot,{texture.get()},ranges,offsets);
        if (!ok)
            return  false;
        if (old != nullptr && old != texture.get())
            unwatchSlot(old,set,slot);
        watchTexture(texture,set,slot,ranges,offsets);
        return  true;
    }
    void    FEMaterial::watchTexture(TexPtr texture,uint16 set,uint16 slot,const uint64s& ranges,const uint64s& offsets)
    {
        if (texture == nullptr)
            return;
        /// 订阅标识:set + slot,用于按条件移除同一槽位的旧回调
        const   uint64_t    token   =   (uint64_t(set) << 32) | uint64_t(slot);
        /// 先移除同材质同槽位的旧条目,保证重复绑定幂等且可更新 ranges/offsets
        unwatchSlot(texture.get(),set,slot);
        /// 用 {this, lambda} 注册对象跟踪,换贴图/析构时可按 this 退订
        texture->notify()   +=  {this,[this,set,slot,ranges,offsets](Object sender)
        {
            /// 纹理重建(create 参数变化)后按原槽位重绑
            if (sender != nullptr)
                bind(set,slot,{sender},ranges,offsets);
        },token};
    }
    void    FEMaterial::unwatchTexture(FETexture* texture)
    {
        if (texture == nullptr)
            return;
        texture->notify()   -=  this;
    }
    void    FEMaterial::unwatchAllTextures()
    {
        unwatchBoundTextures();
    }
    void    FEMaterial::update()
    {
        /// 描述符集更新会立即提交到设备,需与渲染线程互斥
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        /// push constant 数据由 cmd->pushConstants 在 draw 前直接下发
        /// (WebGPU 走 wgpuRenderPassEncoderSetImmediates),无需 UBO 中转。
        for (auto& var : _dsets)
        {
            if (var != nullptr)
                var->update();
        }
    }

    namespace
    {
        /// <summary>
        /// 按绑定点类型/名称解析引擎级资源:命中时填充 objects
        /// </summary>
        bool    resolveEngineBinding(FEContext& ctx,const Binding& bind,Objects& objects)
        {
            switch(bind._type)
            {
            case DT_UNIFORM_BUFFER:
                if (bind._name == "_camera")
                {
                    objects =   {ctx.device().queryCache(FEConstUuid::CameraUBOId)};
                    return  true;
                }
                if (bind._binding == SB_Global)
                {
                    /// 引擎全局 UBO:天空环境 + 选中高亮,按槽位匹配(块名因着色而异)
                    objects =   {ctx.device().queryCache(FEConstUuid::GlobalUBOId)};
                    return  true;
                }
                break;
            case DT_STORAGE_BUFFER:
                if (bind._name == "_lights")
                {
                    objects =   {ctx.device().queryCache(FEConstUuid::LightsId)};
                    return  true;
                }
                break;
            default:
                break;
            }
            return  false;
        }
    }

    void    FEMaterial::autoAttach()
    {
        autoAttachTo(_dsets);
        autoAttachPush();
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
            if (dset == nullptr)
                continue;
            for (auto& bind: dset->cInfo()._binds)
            {
                Objects object;
                if (resolveEngineBinding(_ctx,bind,object))
                    dset->setBinding(bind._binding,object);
            }
        }
    }
    void    FEMaterial::autoAttachPush()
    {
        /// push 集没有描述符集,同样的自动关联作用到 CPU 绑定表
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        for (auto& kv : _pushBindings)
        {
            for (auto& bind : kv.second)
            {
                Objects object;
                if (resolveEngineBinding(_ctx,bind,object))
                    setTableBinding(kv.second,bind._binding,object);
            }
        }
    }
    void    FEMaterial::fillStateKey(const FEPipeline::CreateInfo& ci,PassPipelineKey& key) const
    {
        FEMaterialState&    st  =   key._state;
        st._depthTest           =   ci._enableDepthTest ? 1 : 0;
        st._depthWrite          =   ci._enableDepthWrite ? 1 : 0;
        st._blend               =   ci._enableColorBlend ? 1 : 0;
        st._premultipliedAlpha  =   ci._premultipliedAlpha ? 1 : 0;
        st._cullMode            =   ci._cullModeOverride;
        st._depthCompare        =   ci._depthCompare;
        st._depthBias           =   ci._depthBiasEnable ? 1 : 0;
        st._depthBiasConstant   =   ci._depthBiasConstant;
        st._depthBiasSlope      =   ci._depthBiasSlope;
        st._depthBiasClamp      =   ci._depthBiasClamp;
        st._stencil             =   ci._stencil;
        st._stencilEnable       =   ci._stencil._enable ? 1 : 0;
        st._fillMode            =   ci._fillMode;
        st._frontFace           =   ci._frontFace;
        st._colorWriteMask      =   int(ci._colorWriteMask);
        st._blendSrcColor       =   ci._blendSrcColor;
        st._blendDstColor       =   ci._blendDstColor;
        st._blendColorOp        =   ci._blendColorOp;
        st._blendSrcAlpha       =   ci._blendSrcAlpha;
        st._blendDstAlpha       =   ci._blendDstAlpha;
        st._blendAlphaOp        =   ci._blendAlphaOp;
        st._depthBounds         =   ci._depthBoundsEnable ? 1 : 0;
        st._depthBoundsMin      =   ci._depthBoundsMin;
        st._depthBoundsMax      =   ci._depthBoundsMax;
        st._lineWidth           =   ci._lineWidth;
    }
    Pipeline    FEMaterial::pipelineForState(EPrimitive pri)
    {
        Pipeline    basePl  =   pipeline(pri);
        /// 无状态覆盖时直接复用母版,避免每帧加锁与查表
        if (basePl == nullptr || _renderState.isDefault())
            return  basePl;

        FEPipeline::CreateInfo  cInfo   =   basePl->cInfo();
        applyMaterialState(_renderState,cInfo);

        PassPipelineKey key;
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
        Pipeline    result  =   pl;
        _passPipelines.emplace(key,result);
        return  result;
    }
    Pipeline    FEMaterial::pipelineForPass(EPrimitive pri,const FEPassDesc& pass)
    {
        const   FEPassState&    state       =   pass._state;
        const   String&         passName    =   state._shaderPass;
        const   bool            swapFs      =   !(passName.empty() || passName == "base");
        /// 材质可拒绝某一趟(如文本没有 selection 着色器)
        if (swapFs && !supportsPass(passName))
            return  nullptr;
        Pipeline    basePl  =   pipeline(pri);
        if (basePl == nullptr)
            return  nullptr;
        /// 与母版完全一致且材质无状态覆盖时直接复用,标准趟不额外克隆管线
        if (!swapFs && state._pipeline.empty() && state._extraLayouts.empty() && state._sampleCount == 0
            && state._colorAttachmentCount == 1 && state._depthTest
            && state._depthWrite && !state._blend && state._cullMode < 0
            && state._colorFormat == FMT_NONE && state._depthCompare == FEDC_INHERIT
            && !state._depthBias && !state._premultipliedAlpha && !state._stencil._enable
            && _renderState.isDefault())
            return  basePl;

        /// 生效状态:母版 XML 默认值 → 材质状态 → 趟状态
        FEPipeline::CreateInfo  cInfo   =   basePl->cInfo();
        applyMaterialState(_renderState,cInfo);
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
        if (state._depthCompare != FEDC_INHERIT)
            cInfo._depthCompare     =   state._depthCompare;
        /// 趟显式声明深度偏移/模板时覆盖,否则保留材质状态
        if (state._depthBias)
        {
            cInfo._depthBiasEnable  =   true;
            cInfo._depthBiasConstant=   state._depthBiasConstant;
            cInfo._depthBiasSlope   =   state._depthBiasSlope;
            cInfo._depthBiasClamp   =   state._depthBiasClamp;
        }
        if (state._stencil._enable)
            cInfo._stencil          =   state._stencil;
        /// 追加趟级全局布局(如 OIT 的 set 1)
        for (auto& layout : state._extraLayouts)
        {
            if (layout != nullptr)
                cInfo._dsLayouts.push_back(layout);
        }

        PassPipelineKey key;
        key._pass           =   swapFs ? passName : String("state");
        key._template       =   state._pipeline;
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
        Pipeline    result  =   pl;
        _passPipelines.emplace(key,result);
        return  result;
    }
    void    FEMaterial::bind(CMDPtr cmd,const FEPassBindings* bindings,FEGPipeline* pl)
    {
        if (cmd == nullptr || pl == nullptr)
            return;
        const   uint32  pushMask    =   pl->cInfo()._pushSetMask;
        /// 材质 set:push 集直接推送 CPU 绑定表,其余按连续段普通绑定。
        /// createDSets 保证数组按下标对应 set 号,push 位置为 nullptr
        uint32  set     =   0;
        size_t  idx     =   0;
        while (idx < _dsets.size())
        {
            if (_dsets[idx] == nullptr)
            {
                auto    itr =   _pushBindings.find(uint16(set));
                if (set < 32 && (pushMask & (1u << set)) != 0 && itr != _pushBindings.end())
                    cmd->pushBindings(pl,uint16(set),0xFFFF,itr->second);
                else
                    LOG_ERR("FEMaterial.bind: set[%u] has no descriptor set and is not push",set);
                ++set;
                ++idx;
                continue;
            }
            FECmdBuffer::DSetBind   binds   =   {};
            binds.firstSet      =   set;
            binds.offsetCount   =   0;
            binds.offsets       =   nullptr;
            binds.plBindPoint   =   PL_GRAPIC;
            binds.plLayout      =   pl->nativeLayout();
            while (idx < _dsets.size() && _dsets[idx] != nullptr)
            {
                binds.dSets.push_back(_dsets[idx]);
                ++set;
                ++idx;
            }
            cmd->bindDescriptors(binds);
        }
        /// 趟级全局描述符集:接在材质 set 之后
        if (bindings != nullptr && !bindings->globalDSets().empty())
        {
            FECmdBuffer::DSetBind   binds   =   {};
            binds.dSets         =   bindings->globalDSets();
            binds.firstSet      =   set;
            binds.offsetCount   =   0;
            binds.offsets       =   nullptr;
            binds.plBindPoint   =   PL_GRAPIC;
            binds.plLayout      =   pl->nativeLayout();
            cmd->bindDescriptors(binds);
        }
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
