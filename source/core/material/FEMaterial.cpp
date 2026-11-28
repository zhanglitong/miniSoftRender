
#include    "../inc/material/FEMaterial.hpp"
#include    "../inc/FEBuffer.hpp"
#include    "../inc/graphic/FEGPipeline.h"
#include    "../inc/graphic/FEDevice.h"
#include    "../inc/graphic/FEConstUuid.h"

namespace   FE
{
    bool    FEMaterial::setup(const String& prefix)
    {
        /// 后台加载线程会与主线程同时创建材质:管线查询与描述符集分配必须互斥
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
    Shader  FEMaterial::passFragmentShader(const String& pass) const
    {
        if (pass.empty())
            return  nullptr;

        const   String  program =   shaderProgram();
        if (program.empty())
            return  nullptr;

        FEContext&  ctx =   const_cast<FEContext&>(_ctx);

        {
            FEMutex::ScopeLock  lock(ctx.device().gpuMutex());
            auto    it  =   _passShaders.find(pass);
            if (it != _passShaders.end())
                return  it->second;
        }

        String  absPath =   _ctx.resourcePath();
        /// 资源根路径可能不带结尾分隔符(如 FEViewer 的 ".../bin"),
        /// 直接拼接会得到 "bindata/...",这里补齐分隔符
        if (!absPath.empty() && absPath.back() != '/' && absPath.back() != '\\')
            absPath +=  '/';
        absPath +=  "data/shader/cache/" + program + "/shader." + pass + ".frag.spv";

        auto    buf =   FEBuffer::loadFile(ctx,absPath.c_str());
        if (buf == nullptr)
            return  nullptr;

        auto    shader  =   ctx.device().createShader();
        FEShader::CreateInfo    sci;
        sci._shaderType =   ST_FRAGMENT_BIT;
        sci._buffer     =   buf;
        if (shader == nullptr || !shader->create(sci))
            return  nullptr;

        FEMutex::ScopeLock  lock(ctx.device().gpuMutex());
        auto    it  =   _passShaders.find(pass);
        if (it != _passShaders.end())
            return  it->second;
        _passShaders.emplace(pass,shader);
        return  shader;
    }
}
