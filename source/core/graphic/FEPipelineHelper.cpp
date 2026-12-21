
#include    "../../inc/FEStringHelper.hpp"
#include    "../../inc/FEFileInfor.hpp"
#include    "../../inc/graphic/FEPipelineHelper.h"
#include    "../../inc/mesh/FEPrimitive.hpp"
namespace   FE
{
    Pipelines   FEPipelineHelper::create(FEContext& ctx,FEDevice& device,RenderPass renderPass,const char* fileName,uint sampleCount,FEFormat colorFormat)
    {
        auto        buffer  =   FEBuffer::loadFile(ctx,fileName); 
        if (buffer == nullptr)
            return  {};
        String      data;
        String      prefix  =   FEFileInfor::fileStem(fileName);

        data.resize(buffer->length() + 1);
        memcpy(data.data(),buffer->data(),buffer->length());

        std::shared_ptr<XMLDoc> doc =   std::make_shared<XMLDoc>();
        try
        {
            doc->parse<0>(data.data());
            XMLNode*    root    = doc->first_node("root");
            if (root == nullptr)
                return  {};
            else
                return  create(ctx,device,renderPass,root,prefix,sampleCount,colorFormat);
        }
        catch (...)
        {
            return  {};
        }
    }
    Pipelines   FEPipelineHelper::create(FEContext& _ctx,FEDevice& device,RenderPass renderPass,XMLNode* root,const String& prefix,uint sampleCount,FEFormat colorFormat)
    {
        auto    xmlShaders  =   root->first_node("shaders");
        auto    xmlBinds    =   root->first_node("bindings");
        auto    xmlStates   =   root->first_node("dynamicStates");
        auto    xmlMats     =   root->first_node("materials");
        auto    attrType    =   root->first_attribute("type");

        auto    plType      =   attrType ? attrType->value() : "graphic";

        auto    aUsingDef   =   root->first_attribute("using_defult");
      
        if (xmlShaders == nullptr)
            return  {};
        FEPipeline::CreateInfo  cInfo;
        cInfo._renderPass   =   renderPass;
        cInfo._sampleCount  =   sampleCount;

        /// 可选渲染状态覆盖(未在 xml 中指定时保持三态默认值 -1):
        /// 例如文本等透明叠加层管线需要开启 alpha 混合
        auto    aColorBlend =   root->first_attribute("enableColorBlend");
        if (aColorBlend != nullptr)
            cInfo._state._blend =   int8(atoi(aColorBlend->value()) != 0 ? 1 : 0);
        auto    aPreMulA    =   root->first_attribute("premultipliedAlpha");
        if (aPreMulA != nullptr)
            cInfo._state._premultipliedAlpha = int8(atoi(aPreMulA->value()) != 0 ? 1 : 0);
        auto    aDepthTest  =   root->first_attribute("enableDepthTest");
        if (aDepthTest != nullptr)
            cInfo._state._depthTest =   int8(atoi(aDepthTest->value()) != 0 ? 1 : 0);
        auto    aDepthWrite =   root->first_attribute("enableDepthWrite");
        if (aDepthWrite != nullptr)
            cInfo._state._depthWrite =  int8(atoi(aDepthWrite->value()) != 0 ? 1 : 0);
        /// 剔除模式覆盖:-1=默认BACK, 0=NULL(双面), 1=FRONT, 2=BACK, 3=FRONT_AND_BACK
        auto    aCullMode   =   root->first_attribute("cullMode");
        if (aCullMode != nullptr)
            cInfo._state._cullMode =    int8(atoi(aCullMode->value()));
        /// 填充模式/正面朝向/颜色写入掩码/混合因子/深度边界/线宽覆盖
        auto    aFillMode   =   root->first_attribute("fillMode");
        if (aFillMode != nullptr)
            cInfo._state._fillMode =    int8(atoi(aFillMode->value()));
        auto    aFrontFace  =   root->first_attribute("frontFace");
        if (aFrontFace != nullptr)
            cInfo._state._frontFace =   int8(atoi(aFrontFace->value()));
        auto    aWriteMask  =   root->first_attribute("colorWriteMask");
        if (aWriteMask != nullptr)
            cInfo._state._colorWriteMask = int8(strtoul(aWriteMask->value(),nullptr,0));
        auto    aLineWidth  =   root->first_attribute("lineWidth");
        if (aLineWidth != nullptr)
            cInfo._state._lineWidth =   float(atof(aLineWidth->value()));
        auto    aBounds     =   root->first_attribute("depthBounds");
        if (aBounds != nullptr)
        {
            cInfo._state._depthBounds   =   int8(atoi(aBounds->value()) != 0 ? 1 : 0);
            auto    aBoundsMin  =   root->first_attribute("depthBoundsMin");
            auto    aBoundsMax  =   root->first_attribute("depthBoundsMax");
            if (aBoundsMin != nullptr)
                cInfo._state._depthBoundsMin    =   float(atof(aBoundsMin->value()));
            if (aBoundsMax != nullptr)
                cInfo._state._depthBoundsMax    =   float(atof(aBoundsMax->value()));
        }
        auto    aBlendSrcC  =   root->first_attribute("blendSrcColor");
        auto    aBlendDstC  =   root->first_attribute("blendDstColor");
        auto    aBlendOpC   =   root->first_attribute("blendColorOp");
        auto    aBlendSrcA  =   root->first_attribute("blendSrcAlpha");
        auto    aBlendDstA  =   root->first_attribute("blendDstAlpha");
        auto    aBlendOpA   =   root->first_attribute("blendAlphaOp");
        if (aBlendSrcC != nullptr)  cInfo._state._blendSrcColor   =   int8(atoi(aBlendSrcC->value()));
        if (aBlendDstC != nullptr)  cInfo._state._blendDstColor   =   int8(atoi(aBlendDstC->value()));
        if (aBlendOpC  != nullptr)  cInfo._state._blendColorOp    =   int8(atoi(aBlendOpC->value()));
        if (aBlendSrcA != nullptr)  cInfo._state._blendSrcAlpha   =   int8(atoi(aBlendSrcA->value()));
        if (aBlendDstA != nullptr)  cInfo._state._blendDstAlpha   =   int8(atoi(aBlendDstA->value()));
        if (aBlendOpA  != nullptr)  cInfo._state._blendAlphaOp    =   int8(atoi(aBlendOpA->value()));
        auto    aDepthCmp   =   root->first_attribute("depthCompare");
        if (aDepthCmp != nullptr)
            cInfo._state._depthCompare =    int8(atoi(aDepthCmp->value()));
        auto    aDepthBias  =   root->first_attribute("depthBias");
        if (aDepthBias != nullptr)
        {
            cInfo._state._depthBias     =   int8(atoi(aDepthBias->value()) != 0 ? 1 : 0);
            auto    aBiasConst  =   root->first_attribute("depthBiasConstant");
            auto    aBiasSlope  =   root->first_attribute("depthBiasSlope");
            auto    aBiasClamp  =   root->first_attribute("depthBiasClamp");
            if (aBiasConst != nullptr)
                cInfo._state._depthBiasConstant =   float(atof(aBiasConst->value()));
            if (aBiasSlope != nullptr)
                cInfo._state._depthBiasSlope    =   float(atof(aBiasSlope->value()));
            if (aBiasClamp != nullptr)
                cInfo._state._depthBiasClamp    =   float(atof(aBiasClamp->value()));
        }
        /// 颜色附件格式覆盖:动态渲染要求管线在创建时声明与目标一致的格式
        auto    aColorFmt   =   root->first_attribute("colorFormat");
        if (aColorFmt != nullptr)
        {
            cInfo._colorFormat          =   FEFormatHelper::formatFromName(aColorFmt->value());
            cInfo._colorFormatOverride  =   true;
        }
        /// xml 未指定时跟随调用方传入的渲染目标格式(通常是交换链颜色格式),
        /// 使管线与实际的 sRGB/UNORM 附件保持一致
        else if (colorFormat != FMT_NONE)
        {
            cInfo._colorFormat          =   colorFormat;
            cInfo._colorFormatOverride  =   true;
        }

        if (xmlStates)
        {
            for (auto xmlState = xmlStates->first_node(); xmlState ; xmlState = xmlState->next_sibling())
            {
                cInfo._dynamicStates.push_back(stateFromName(xmlState->name()));
            }
        }
        if (cInfo._dynamicStates.empty())
        {
            cInfo._dynamicStates.push_back(VIEWPORT);
            cInfo._dynamicStates.push_back(SCISSOR);
        }

        auto    xmlShader   =   xmlShaders->first_node("shader");
        for ( ; xmlShader ; xmlShader = xmlShader->next_sibling())
        {
            auto    aPath   =   xmlShader->first_attribute("url");
            if (aPath == nullptr)
                continue;
            String  absPath =   _ctx.resourcePath();
            if (aPath->value()[0] == ':')
                absPath +=  (aPath->value() + 1);
            else
                absPath =   aPath->value();
            auto    shader  =   createShader(_ctx,device,absPath);
            if (shader == nullptr)
            {
                LOG_ERR("createShader(%s) return nullptr!",absPath.c_str());
                continue;
            }
            else
            {
                cInfo._shaders.emplace_back(shader);
            }
        }
        if (xmlBinds)
        {
            auto    xmlBind     =   xmlBinds->first_node("binding");
            for (; xmlBind ; xmlBind = xmlBind->next_sibling())
            {
                FEInputBindDesc desc    =   {};
                XMLAttr*        pBind   =   xmlBind->first_attribute("binding");
                XMLAttr*        pRate   =   xmlBind->first_attribute("inputRate");
                desc.binding            =   uint16(pBind ? atoi(pBind->value()) : 0);
                desc.inputRate          =   FEInputRate(pRate ? atoi(pRate->value()) : 0);
                desc.stride             =   0;
                auto            xmlInput=   xmlBind->first_node("input");
                for ( ; xmlInput; xmlInput = xmlInput->next_sibling() )
                {
                    FEInputDesc input   =   {};

                    XMLAttr*    aLoc    =   xmlInput->first_attribute("location");
                    XMLAttr*    aSlot   =   xmlInput->first_attribute("slots");
                    XMLAttr*    aFormat =   xmlInput->first_attribute("formats");
                    XMLAttr*    aOffset =   xmlInput->first_attribute("offsets");

                    input.binding       =   desc.binding;
                    input.location      =   uint16(aLoc ? atoi(aLoc->value()) : 0);

                    String      valSlot =   (aSlot   ? aSlot->value()   : "");
                    String      valFmt  =   (aFormat ? aFormat->value() : "");
                    String      valOff  =   (aOffset ? aOffset->value() : "");

                    Strings     slots   =   FEStringHelper::split(valSlot);
                    Strings     fmts    =   FEStringHelper::split(valFmt);
                    Strings     offsets =   FEStringHelper::split(valOff);
                    assert(slots.size() > 0 && fmts.size() > 0);
                    if (slots.size() == 1)
                    {
                        input.slot      =   FEInputSlotHelper::enumFromName(slots.front().c_str());
                        input.format    =   FEFormatHelper::formatFromName(fmts.front().c_str());
                        if (!offsets.empty())
                            input.offset    =   atoi(offsets.front().c_str());
                        else
                            input.offset    =   desc.stride;
                        desc.inputs.emplace_back(input);
                        desc.stride         +=  FEFormatHelper::sizeOf(input.format);
                    }
                    else if(!slots.empty())
                    {
                        auto    baseLoc =   input.location;

                        for (size_t i = 0 ;i < slots.size(); ++ i )
                        {
                            input.slot          =   FEInputSlotHelper::enumFromName(slots[i].c_str());
                            input.format        =   FEFormatHelper::formatFromName(fmts[i].c_str());
                            input.location      =   baseLoc + uint(i);
                            /// 
                            if (!offsets.empty())
                                input.offset    =   atoi(offsets[i].c_str());
                            else
                                input.offset    =   desc.stride;
                            desc.inputs.emplace_back(input);
                            desc.stride         +=  FEFormatHelper::sizeOf(input.format);
                        }
                    }
                }
                /// 显式 offsets 可能声明间隙或非紧密顺序:记录跨度取布局末端最大值,
                /// 保证 GPU 顶点步进与顶点缓冲打包跨度一致
                uint32  extent  =   desc.stride;
                for (auto& input : desc.inputs)
                {
                    const   uint32  end =   input.offset + FEFormatHelper::sizeOf(input.format);
                    if (end > extent)
                        extent  =   end;
                }
                desc.stride             =   extent;
                cInfo._binds.emplace_back(desc);
            }
        }
        /// 材质参数表 schema:同一着色器程序的所有材质实例共用一块参数 storage buffer,
        /// 以实例 matId 作数组下标。xml 未声明时该管线不建立参数表
        if (xmlMats != nullptr)
        {
            FEMaterialSchema&   schema  =   cInfo._materials;
            XMLAttr*    aBlock      =   xmlMats->first_attribute("block");
            XMLAttr*    aSet        =   xmlMats->first_attribute("set");
            XMLAttr*    aBinding    =   xmlMats->first_attribute("binding");
            XMLAttr*    aStride     =   xmlMats->first_attribute("stride");
            XMLAttr*    aCapacity   =   xmlMats->first_attribute("capacity");
            if (aBlock != nullptr)
                schema._block   =   aBlock->value();
            schema._set         =   uint16(aSet      ? atoi(aSet->value())      : 0);
            schema._binding     =   uint16(aBinding  ? atoi(aBinding->value())  : 0);
            schema._stride      =   uint32(aStride   ? atoi(aStride->value())   : 0);
            schema._capacity    =   uint32(aCapacity ? atoi(aCapacity->value()) : 0);

            for (auto xmlParam = xmlMats->first_node("param") ; xmlParam ; xmlParam = xmlParam->next_sibling("param"))
            {
                FEMaterialSchemaParam   param;
                XMLAttr*    aName   =   xmlParam->first_attribute("name");
                XMLAttr*    aFormat =   xmlParam->first_attribute("format");
                XMLAttr*    aOffset =   xmlParam->first_attribute("offset");
                XMLAttr*    aCount  =   xmlParam->first_attribute("count");
                if (aName != nullptr)
                    param._name     =   aName->value();
                if (aFormat != nullptr)
                    param._format   =   FEFormatHelper::formatFromName(aFormat->value());
                param._offset       =   uint32(aOffset ? atoi(aOffset->value()) : 0);
                param._count        =   uint32(aCount  ? atoi(aCount->value())  : 1);
                if (param._format == FMT_NONE)
                {
                    LOG_ERR("materials: param(%s) format invalid!",param._name.c_str());
                    continue;
                }
                schema._params.emplace_back(param);
            }
            /// 参数越界检查:越界说明 xml 的 offset/count/stride 与着色器布局不一致,
            /// 这种错误只会在运行时表现为整块参数错位,放在加载期直接报出来
            for (auto& param : schema._params)
            {
                if (param._offset + param.size() > schema._stride)
                {
                    LOG_ERR(   "materials: param(%s) out of block (offset=%u size=%u stride=%u)"
                           ,   param._name.c_str()
                           ,   param._offset
                           ,   param.size()
                           ,   schema._stride);
                }
            }
            if (!schema.valid())
            {
                LOG_ERR("materials: schema invalid (stride=%u params=%u)",schema._stride,uint(schema._params.size()));
            }
        }
        
        /// 
        XMLNode*    xmlPL   =   root->first_node("pipeline");
        Pipelines   result;
        for ( ; xmlPL ; xmlPL = xmlPL->next_sibling())
        {
            auto    pileline    =   createPipeline(_ctx,device,renderPass,cInfo,xmlPL,prefix,plType);
            if(pileline == nullptr)
            {
                LOG_ERR("createPipeline(%s) return nullptr!",prefix.c_str());
                continue;
            }
               
            result.emplace_back(pileline.get());
        }
        
        if (aUsingDef && atoi(aUsingDef->value()))
        {
            for (uint8_t i = 0; i < EPrimitive::PRI_MAX; ++i)
            {
                switch(i)
                {
                case PRI_POINTS        :    cInfo._inputAssemblyState._primitive    =   PRI_POINTS;         break;
                case PRI_LINES         :    cInfo._inputAssemblyState._primitive    =   PRI_LINES;          break;
                case PRI_LINE_STRIP    :    cInfo._inputAssemblyState._primitive    =   PRI_LINE_STRIP;     break;
                case PRI_TRIANGLES     :    cInfo._inputAssemblyState._primitive    =   PRI_TRIANGLES;      break;
                case PRI_TRIANGLE_STRIP:    cInfo._inputAssemblyState._primitive    =   PRI_TRIANGLE_STRIP; break;
                case PRI_TRIANGLE_FAN  :    cInfo._inputAssemblyState._primitive    =   PRI_TRIANGLE_FAN;   break;
                }

                String  name        =   prefix + "/" + nameOfEnum(cInfo._inputAssemblyState._primitive);
                /// 
                auto    itr         =   std::find_if(result.begin(),result.end(),[&](Pipeline pl)
                {
                    return  pl->name() == name;
                });
                if (itr != result.end())
                    continue;
                auto    pileline    =   device.createPipeline(plType);
                pileline->setName(name);
                if(!pileline->create(cInfo))
                {   
                    LOG_ERR("pileline->create(%s) return nullptr!",name.c_str());
                    continue;
                }
                result.emplace_back(pileline.get());
            }
        }
        return  result;
    }


    Pipeline    FEPipelineHelper::createPipeline(FEContext& ctx,FEDevice& device,RenderPass renderPass,FEPipeline::CreateInfo& cInfo,XMLNode* node,const String& prefix,const char* plType)
    {
        UNUSED(renderPass);
        auto    xmlStates   =   node->first_node("dynamicStates");
        if (xmlStates)
        {
            for (auto xmlState = xmlStates->first_node(); xmlState ; xmlState = xmlState->next_sibling())
            {
                auto    state   =   stateFromName(xmlState->name());
                auto    itr     =   std::find(cInfo._dynamicStates.begin(),cInfo._dynamicStates.end(),state);
                if (itr == cInfo._dynamicStates.end())
                    cInfo._dynamicStates.push_back(state);
            }
        }
        auto    xmlIAState  =   node->first_node("inputAssemblyState");
        auto    aName       =   node->first_attribute("name");
        if (xmlIAState)
        {
            for (auto xmlState = xmlIAState->first_node(); xmlState ; xmlState = xmlState->next_sibling())
            {
                if (_stricmp(xmlState->name(),"primitive") == 0)
                {
                    cInfo._inputAssemblyState._primitive    =   primitiveFromName(xmlState->value());
                }
            }
        }
        String  name;
        if (aName != nullptr)
            name    =   aName->value();
        else if(xmlIAState)
            name    =   prefix + "/" + nameOfEnum(cInfo._inputAssemblyState._primitive);
        
        Pipeline    pileline    =   device.createPipeline(plType);
        if (pileline == nullptr)
        {
            ctx.log().error("createPipeline(%s) device.createPipeline(%s) return nullptr!",name.c_str(),plType);
            return  nullptr;
        }
        pileline->setName(name);
        if(!pileline->create(cInfo))
            return  nullptr;
        else
            return  pileline.get();
       
       
    }

    Shader      FEPipelineHelper::createShader(FEContext& ctx,FEDevice& device,const String& path)
    {
        Buffer  vsData;
        /// 当后端支持 WGSL(WebGPU)时,优先查找 .wgls 文件作为 shader 源
        /// SPIR-V 在 cache/ 目录,文件名为 shader.<stage>.spv (如 shader.comp.spv)
        /// WGSL 查找顺序:
        ///   1) shader.<stage>.wgls  (stage-preserved,vert/frag 各自独立文件,单 main 入口)
        ///   2) shader.wgls          (stripped,vert+frag+compute 合一,用于 computeCull 等)
        if (device.supportWGSLShaders())
        {
            /// 构造 source/ 路径(cache/ -> source/)。
            /// 注意 /cache/(7字符) -> /source/(8字符) 长度变化,
            /// 因此 spvPos 必须在 sourcePath 上重新计算,否则会偏移 1 字符,
            /// 导致 stage-preserved 路径被破坏(如 "shader.frag.wgls" 变成 "shader.fra.wglsv")。
            String  sourcePath =   path;
            auto    cachePos    =   sourcePath.find("/cache/");
            if (cachePos != String::npos)
                sourcePath.replace(cachePos,7,"/source/");

            auto    spvPos  =   sourcePath.rfind(".spv");
            if (spvPos != String::npos)
            {
                /// 1) 先尝试 stage-preserved: shader.<stage>.spv -> shader.<stage>.wgls
                ///    将末尾的 ".spv" 直接替换为 ".wgls",保留中间的 stage 后缀
                String  stageWgls =   sourcePath;
                stageWgls.replace(spvPos,4,".wgls");
                ctx.log().infor("createShader: try stage-preserved WGSL: %s (spvPos=%zu cachePos=%d)",
                                stageWgls.c_str(),spvPos,(int)cachePos);
                vsData  =   FEBuffer::loadFile(ctx,stageWgls.c_str());
                if (vsData)
                    ctx.log().infor("createShader: prefer WGSL %s over SPIR-V",stageWgls.c_str());

                /// 2) 回退到 stripped: shader.<stage>.spv -> shader.wgls
                ///    (用于 vert+frag 合一的旧式 .wgls 文件)
                if (vsData == nullptr)
                {
                    String  strippedWgls =   sourcePath;
                    auto    fnameStart =   strippedWgls.rfind('/');
                    if (fnameStart == String::npos)
                        fnameStart = 0;
                    else
                        fnameStart += 1;
                    auto    dotPos   =   strippedWgls.find('.',fnameStart);
                    if (dotPos != String::npos)
                        strippedWgls.resize(dotPos + 1);
                    else
                        strippedWgls.resize(spvPos);
                    strippedWgls.append("wgls");
                    vsData  =   FEBuffer::loadFile(ctx,strippedWgls.c_str());
                    if (vsData)
                        ctx.log().infor("createShader: prefer WGSL %s over SPIR-V",strippedWgls.c_str());
                }
            }
        }
        if (vsData == nullptr)
            vsData  =   FEBuffer::loadFile(ctx,path.c_str());
        if (vsData == nullptr)
            return  nullptr;
        auto    shader     =   device.createShader();
        if(shader->create({vsData}))
            return  shader;
        else
            return  nullptr;

    }
}
