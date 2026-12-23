
#include    "../../inc/material/FEMaterial.hpp"
#include    "../../inc/material/FEMaterialSystem.hpp"
#include    "../../inc/FEBuffer.hpp"
#include    "../../inc/graphic/FEGPipeline.h"
#include    "../../inc/graphic/FEDevice.h"
#include    "../../inc/graphic/FEConstUuid.h"
#include    "../../inc/graphic/FEPassBindings.h"
#include    "../../inc/graphic/FECmdBuffer.h"
#include    "../../inc/graphic/FETextureSys.hpp"

namespace   FE
{
    bool    FEMaterial::setup(const String& prefix)
    {
        /// 1. 材质类型按着色器程序懒创建:同程序的实例共享母版管线,
        ///    不提供趟着色器的材质以管线前缀作为类型标识
        String  program =   shaderProgram();
        if (program.empty())
            program =   prefix;
        SharedPtr<FEMaterialType>   type    =   _ctx.materialSystem().type(program);
        /// 2. 类型按前缀保证母版管线就绪(幂等):手工配置了部分图元管线时,
        ///    未覆盖的图元沿用已命中的管线,避免个别缺失导致不可用
        const   FEMaterialType::Variant*    variant =   (type != nullptr)
                                                    ?   type->ensureVariant(prefix)
                                                    :   nullptr;
        /// 重建描述符集前先撤掉旧绑定上的纹理订阅,避免旧纹理回调残留
        {
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            unwatchBoundTextures();
            _dsets.clear();
            _pushBindings.clear();
        }
        if (variant == nullptr)
            return  false;
        /// 材质实例槽位只在类型变化时重新申请:同类型重复 setup(重建描述符集)
        /// 沿用原下标,避免实例下标随重建膨胀
        if (_matType != type)
        {
            if (_matType != nullptr && _matId >= 0)
                _matType->freeInstance(uint32(_matId));
            _matId  =   -1;
            _matType    =   type;
            if (_matType != nullptr)
                _matId  =   int(_matType->allocInstance());
        }
        _variant    =   variant;
        _prefix     =   prefix;
        /// 描述符集是实例资源(绑定各自的参数与贴图),仍由材质自己分配
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        Pipeline    basePl  =   variant->_pipelines[0];
        if (basePl == nullptr)
            return  false;
        _dsets  =   basePl->createDSets();
        /// createDSets 返回与布局等长的数组:下标即 set 号,push 集为 nullptr。
        /// 长度不符或非 push 集缺失都表示创建失败
        const   auto&   layouts =   basePl->cInfo()._dsLayouts;
        if (_dsets.size() != layouts.size())
        {
            LOG_ERR(   "FEMaterial.setup(%s/%s): createDSets size mismatch, expect %u got %u"
                   ,   _prefix.c_str()
                   ,   basePl->name().c_str()
                   ,   uint(layouts.size())
                   ,   uint(_dsets.size()));
            _dsets.clear();
            return  false;
        }
        for (size_t i = 0; i < layouts.size(); ++i)
        {
            if (_dsets[i] != nullptr)
                continue;
            if (layouts[i] != nullptr)
            {
                const   auto&   layoutCI    =   layouts[i]->cInfo();
                /// descriptor index 纹理描述符数组由设备全局持有,材质不自建
                if (layoutCI._descriptorIndexing)
                    continue;
                /// 空布局(着色器在该 set 未声明绑定)无需描述符集
                if (layoutCI._bindings.empty())
                    continue;
            }
            if (i >= 32 || (variant->_pushSetMask & (1u << i)) == 0 || layouts[i] == nullptr)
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
        Pipeline    pl  =   pipeline(pri);
        /// 以实际绑定管线的状态为基线(变体已含材质/趟覆盖),再叠加材质状态
        FERenderState   state   =   (pl != nullptr) ? pl->cInfo()._state : FERenderState();
        mergeRenderState(state,_renderState);
        const   FERenderStateValue  rs  =   resolveRenderState(state);
        /// 线图元未显式声明剔除模式时按双面处理,避免线段被背面剔除
        const   int     cull    =   (state._cullMode >= 0)
                                ?   int(state._cullMode)
                                :   int(isLine ? CullMode::CM_NULL : CullMode::CM_BACK);

        cmd->setCullMode(CullMode(cull));
        cmd->setDepthTest(rs._depthTest);
        cmd->setDepthWrite(rs._depthWrite);
        cmd->setDepthCompare(rs._depthCompare);
        cmd->setDepthBias(rs._depthBias,rs._depthBiasConstant,rs._depthBiasSlope,rs._depthBiasClamp);
        cmd->setDepthBounds(rs._depthBounds,rs._depthBoundsMin,rs._depthBoundsMax);
        cmd->setStencil(rs._stencil);
        cmd->setFrontFace(rs._frontFace);
        cmd->setFillMode(rs._fillMode);
        cmd->setBlendConstants(float4(_renderState._blendConstants[0]
                                    ,_renderState._blendConstants[1]
                                    ,_renderState._blendConstants[2]
                                    ,_renderState._blendConstants[3]));
        if (isLine || _renderState._lineWidth > 0.0f)
            cmd->setLineWidth(rs._lineWidth);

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
        if (_variant == nullptr || set >= _dsets.size() || set >= 32)
            return  false;
        return  _dsets[set] == nullptr && (_variant->_pushSetMask & (1u << set)) != 0;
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
    void    FEMaterial::collectBoundTextures(Textures& out) const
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
        Textures    textures;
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
    Pipeline    FEMaterial::pipelineForState(EPrimitive pri)
    {
        if (_matType == nullptr || _variant == nullptr)
            return  nullptr;
        return  _matType->pipelineForState(_prefix,*_variant,pri,_renderState);
    }
    Pipeline    FEMaterial::pipelineForPass(EPrimitive pri,const FEPassDesc& pass)
    {
        if (_matType == nullptr || _variant == nullptr)
            return  nullptr;
        const   String& passName    =   pass._state._shaderPass;
        const   bool    swapFs      =   !(passName.empty() || passName == "base");
        /// 材质可拒绝某一趟(如文本没有 selection 着色器)
        if (swapFs && !supportsPass(passName))
            return  nullptr;
        return  _matType->pipelineForPass( _prefix
                                    ,   *_variant
                                    ,   pri
                                    ,   pass
                                    ,   swapFs
                                    ,   passShaderProgram(passName)
                                    ,   _renderState);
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
        const   DSetLayouts&    layouts =   pl->cInfo()._dsLayouts;
        bool    globalsBound    =   false;
        /// 绑定趟级全局描述符集(从指定 set 号起连续绑定),一次绘制只绑一次
        auto    bindGlobalSets  =   [&](uint32 firstSet)
        {
            if (globalsBound || bindings == nullptr || bindings->globalDSets().empty())
                return;
            FECmdBuffer::DSetBind   binds   =   {};
            binds.dSets         =   bindings->globalDSets();
            binds.firstSet      =   firstSet;
            binds.offsetCount   =   0;
            binds.offsets       =   nullptr;
            binds.plBindPoint   =   PL_GRAPIC;
            binds.plLayout      =   pl->nativeLayout();
            cmd->bindDescriptors(binds);
            globalsBound    =   true;
        };
        while (idx < _dsets.size() && idx < layouts.size())
        {
            if (_dsets[idx] == nullptr)
            {
                const   DSetLayout  layout  =   (set < layouts.size()) ? layouts[set] : nullptr;
                auto    itr =   _pushBindings.find(uint16(set));
                if (set < 32 && (pushMask & (1u << set)) != 0 && itr != _pushBindings.end())
                {
                    cmd->pushBindings(pl,uint16(set),0xFFFF,itr->second);
                }
                else if (layout != nullptr && layout->cInfo()._descriptorIndexing)
                {
                    /// descriptor index 纹理描述符数组:材质不持有它,绑定索引表按
                    /// 2D 类型桶提供的数组(本轮每类型桶单段,shader 仅声明 sampler2D)
                    TexIndexs   array   =   _ctx.textureTable().arrayOf(TEX_2D);
                    if (array != nullptr)
                    {
                        FECmdBuffer::DSetBind   binds   =   {};
                        binds.firstSet      =   set;
                        binds.offsetCount   =   0;
                        binds.offsets       =   nullptr;
                        binds.plBindPoint   =   PL_GRAPIC;
                        binds.plLayout      =   pl->nativeLayout();
                        binds.dSets.push_back(array->dset());
                        cmd->bindDescriptors(binds);
                    }
                }
                else if (layout != nullptr && layout->cInfo()._bindings.empty())
                {
                    /// 空布局:着色器在该 set 未声明任何绑定,无需绑定描述符集
                }
                else if (!globalsBound && bindings != nullptr && !bindings->globalDSets().empty())
                {
                    /// 该 set 由建趟方提供(如 OIT 透明层 SSBO 的共享 set)
                    bindGlobalSets(set);
                }
                else
                {
                    LOG_ERR("FEMaterial.bind: set[%u] has no descriptor set and is not push",set);
                }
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
            while (idx < _dsets.size() && idx < layouts.size() && _dsets[idx] != nullptr)
            {
                binds.dSets.push_back(_dsets[idx]);
                ++set;
                ++idx;
            }
            cmd->bindDescriptors(binds);
        }
        /// 趟级全局描述符集:接在材质 set 之后(未在材质 set 间隙中绑定时)
        bindGlobalSets(set);
    }
    void    FEMaterial::retainByGroup(const void* group)
    {
        if (group == nullptr)
            return;
        /// 材质与组必须 1:1:第二个组来占用说明调用方共享了材质,
        /// 这里只报错(不克隆),并靠计数保证不会提前归还段
        if (_groupOwner == nullptr)
            _groupOwner =   group;
        else if (_groupOwner != group)
        {
            _ctx.log().error("FEMaterial: material(0x%p) is shared by multiple render groups, material and group must be 1:1, clone the material for each group",(const void*)this);
        }
        ++ _groupRefs;
        /// 首个占用者才真正申请 GPU 段
        if (_groupRefs == 1)
            retainSegments();
    }

    void    FEMaterial::releaseByGroup(const void* group)
    {
        if (_groupRefs == 0)
            return;
        UNUSED(group);
        -- _groupRefs;
        /// 最后一个组也不再使用:立即归还 SSBO 段与纹理描述符段
        if (_groupRefs == 0)
        {
            _groupOwner =   nullptr;
            releaseSegments();
        }
    }

    void    FEMaterial::releaseSegments()
    {
        /// 未 setup(matId 尚未分配)或设备已销毁时没有可归还的段
        if (_matId < 0 || _matType == nullptr)
            return;
        if (!_ctx.hasDevice())
            return;
        /// 段归还涉及纹理描述符句柄与参数表槽位,与渲染线程互斥
        {
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            /// 先让子类放开段引用(纹理句柄/参数块绑定),再交还槽位
            onReleaseSegments();
            _matType->freeInstance(uint32(_matId));
            _matId  =   -1;
        }
        /// 按需收缩参数表:收缩内部按"参数锁 → 设备锁"加锁,
        /// 必须在设备锁之外调用,否则会与参数写的加锁顺序成环
        _matType->shrinkParams();
    }

    void    FEMaterial::retainSegments()
    {
        if (_matId >= 0 || _matType == nullptr)
            return;
        if (!_ctx.hasDevice())
            return;
        FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
        _matId  =   int(_matType->allocInstance());
        onRetainSegments();
    }

    Shader  FEMaterial::passShader(const String& pass,ShaderTypes stage) const
    {
        if (_matType == nullptr)
            return  nullptr;
        return  _matType->passShader(passShaderProgram(pass),pass,stage);
    }
}
