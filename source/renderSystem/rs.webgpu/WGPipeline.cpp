#include    "WGPipeline.h"
#include    "WGDevice.h"
#include    "WGShader.h"
#include    "WGDSet.h"
#include    "FEWebgpu.hpp"

namespace   FE
{
    WGPipeline::~WGPipeline()
    {
        if (_native)
        {
            wgpuRenderPipelineRelease(_native);
            _native =   nullptr;
        }
        if (_layout)
        {
            wgpuPipelineLayoutRelease(_layout);
            _layout =   nullptr;
        }
    }

    bool    WGPipeline::create(const CreateInfo& info)
    {
        _cInfo =   info;
        auto&   wgDevice    =   static_cast<const WGDevice&>(_ctx.device());

        /// 与 Vulkan 后端 (VKGPipeline / createDSLayoutFromShaders) 对齐:
        /// 按 shader 中的 group 号分组,同组内 VS/FS 的 binding 合并、stage flags 取并集,
        /// 每组生成一个 bind group layout,按 group 序号排列成 pipeline layout 的数组。
        /// (OIT 的透明层 SSBO 使用 group 1,与材质的 group 0 解耦)
        auto&   wgDeviceRef =   const_cast<WGDevice&>(static_cast<const WGDevice&>(_ctx.device()));
        _dsLayouts  =   info._dsLayouts.empty()
                    ?   wgDeviceRef.createDSLayoutFromShaders(info._shaders)
                    :   info._dsLayouts;
        /// 记录实际使用的布局,供只替换阶段着色器的 pass 变体复用
        _cInfo._dsLayouts   =   _dsLayouts;

        std::vector<WGPUBindGroupLayout>    bindGroupLayouts;
        bindGroupLayouts.reserve(_dsLayouts.size());
        for (auto& var : _dsLayouts)
        {
            auto    wgLayout    =   var ? const_cast<WGDSetLayout*>(static_cast<const WGDSetLayout*>(var.get())) : nullptr;
            bindGroupLayouts.push_back(wgLayout ? (WGPUBindGroupLayout)wgLayout->native() : nullptr);
        }

        /// 汇总各 shader stage 的 var<immediate> 结构体大小,取最大值作为
        /// pipeline layout 的 immediateSize(对应 Vulkan 的 pushConstantRange size)。
        /// 仅 WebGPU Immediates 特性启用时有意义;为 0 时布局不带 immediate 区间。
        uint32_t    immediateSize  =   0;
        for (const auto& shader : info._shaders)
        {
            if (!shader) continue;
            const auto* wgShader =   static_cast<const WGShader*>(shader.get());
            if (!wgShader) continue;
            const auto& imm = wgShader->reflectData()._immediateSize;
            if (imm > immediateSize) immediateSize = imm;
        }

        WGPUPipelineLayoutDescriptor layoutDesc = {};
        layoutDesc.nextInChain          =   nullptr;
        layoutDesc.bindGroupLayoutCount =   (uint32_t)bindGroupLayouts.size();
        layoutDesc.bindGroupLayouts     =   bindGroupLayouts.empty() ? nullptr : bindGroupLayouts.data();
        layoutDesc.immediateSize        =   immediateSize;

        _layout =   wgpuDeviceCreatePipelineLayout(wgDevice.device(),&layoutDesc);
        if (!_layout)
        {
            LOG_ERR("WGPipeline.create: failed to create pipeline layout");
            return false;
        }

        WGPUShaderModule vsModule =   nullptr;
        WGPUShaderModule fsModule =   nullptr;
        /// 入口点名称由 WGSL 反射得到;SPIR-V 路径(glslc 编译的 void main)与分 stage
        /// 的 WGSL 文件都叫 "main",故反射为空时回退到 "main"。
        std::string vsEntry   =   "main";
        std::string fsEntry   =   "main";
        for (const auto& shader : info._shaders)
        {
            if (shader == nullptr)
                continue;
            auto    wgShader =  static_cast<const WGShader*>(shader.get());
            if (wgShader == nullptr)
                continue;
            if (shader->cInfo()._shaderType.hasFlag(ST_VERTEX_BIT))
            {
                vsModule =   (WGPUShaderModule)wgShader->native();
                const auto& ep  =   wgShader->reflectData()._entryPointVert;
                if (!ep.empty())    vsEntry =   ep;
            }
            if (shader->cInfo()._shaderType.hasFlag(ST_FRAGMENT_BIT))
            {
                fsModule =   (WGPUShaderModule)wgShader->native();
                const auto& ep  =   wgShader->reflectData()._entryPointFrag;
                if (!ep.empty())    fsEntry =   ep;
            }
        }

        if (!vsModule || !fsModule)
        {
            LOG_ERR("WGPipeline.create: missing vertex or fragment shader");
            return false;
        }

        WGPURenderPipelineDescriptor pipelineDesc = {};
        pipelineDesc.nextInChain    =   nullptr;
        pipelineDesc.layout         =   _layout;

        WGPUVertexState vertexState =   {};
        vertexState.module          =   vsModule;
        /// 入口点名称来自 WGSL 反射(默认 "main");naga 要求名称与模块内函数一致。
        vertexState.entryPoint      =   { vsEntry.c_str(),vsEntry.size() };

        /// 从 info._binds 构建顶点缓冲布局(WGPUVertexBufferLayout)。
        /// 每个 FEInputBindDesc 对应一个 vertex buffer binding,
        /// 其中的 inputs(向量 FEInputDesc) 为该 binding 下的属性列表。
        /// 与 Vulkan VKGPipeline 的 vertexInputBindings/vertexInputAttributs 对齐。
        std::vector<WGPUVertexBufferLayout>    vbLayouts;
        std::vector<std::vector<WGPUVertexAttribute>>  vbAttrs;
        vbLayouts.reserve(_cInfo._binds.size());
        vbAttrs.resize(_cInfo._binds.size());
        for (size_t i = 0; i < _cInfo._binds.size(); i++)
        {
            const auto& sysBind =   _cInfo._binds[i];
            WGPUVertexBufferLayout vbLayout  =   {};
            vbLayout.arrayStride            =   sysBind.stride;
            vbLayout.stepMode                =   (sysBind.inputRate == V_INPUT_INSTANCE)
                                                ? WGPUVertexStepMode_Instance
                                                : WGPUVertexStepMode_Vertex;

            vbAttrs[i].reserve(sysBind.inputs.size());
            for (const auto& var : sysBind.inputs)
            {
                WGPUVertexAttribute attr    =   {};
                attr.shaderLocation         =   var.location;
                attr.format                 =   vertexFormat2Native(var.format);
                if (attr.format == VERTEX_FORMAT_INVALID)
                {
                    /// WebGPU 没有对应顶点格式(如 3 通道 16 位、*_SCALED):
                    /// 整条管线无法创建,记录后跳过,避免断言崩溃拖垮整个后端
                    LOG_ERR("WGPipeline.create: unsupported vertex format %d (binding %d), pipeline skipped",
                            (int)var.format,(int)sysBind.binding);
                    return  false;
                }
                attr.offset                =   var.offset;
                vbAttrs[i].push_back(attr);
            }
            vbLayout.attributeCount     =   (uint32_t)vbAttrs[i].size();
            vbLayout.attributes         =   vbAttrs[i].empty() ? nullptr : vbAttrs[i].data();
            vbLayouts.push_back(vbLayout);
        }

        vertexState.bufferCount =   (uint32_t)vbLayouts.size();
        vertexState.buffers     =   vbLayouts.empty() ? nullptr : vbLayouts.data();
        pipelineDesc.vertex     =   vertexState;

        WGPUPrimitiveState primitiveState = {};
        primitiveState.nextInChain      =   nullptr;
        primitiveState.topology         =   system2Native(info._inputAssemblyState._primitive);
        primitiveState.frontFace        =   (info._frontFace == FEFF_CLOCKWISE)
                                            ?   WGPUFrontFace_CW
                                            :   WGPUFrontFace_CCW;
        /// _cullModeOverride: -1=默认(保持 None), 0=None, 1=Front, 2=Back
        /// (wgpu 枚举无 FrontAndBack,3 按回退 None 处理;本项目管线仅用 0/2)
        primitiveState.cullMode         =   WGPUCullMode_None;
        if (info._cullModeOverride == 1)
            primitiveState.cullMode     =   WGPUCullMode_Front;
        else if (info._cullModeOverride == 2)
            primitiveState.cullMode     =   WGPUCullMode_Back;
        primitiveState.unclippedDepth   =   false;

        pipelineDesc.primitive =   primitiveState;

        WGPUMultisampleState multisampleState = {};
        /// WebGPU 仅支持 1x/4x
        multisampleState.count                  =   info._sampleCount > 1 ? 4 : 1;
        multisampleState.mask                   =   0xFFFFFFFF;
        multisampleState.alphaToCoverageEnabled =   false;
        pipelineDesc.multisample                =   multisampleState;

        WGPUFragmentState fragmentState         =   {};
        fragmentState.module                    =   fsModule;
        fragmentState.entryPoint                =   { fsEntry.c_str(),fsEntry.size() };

        WGPUBlendState blendState   =   {};
        /// 混合因子:显式指定时按材质状态映射,否则沿用预乘/标准 alpha 的默认组合
        auto    toBlendFactor   =   [](int value,WGPUBlendFactor def) -> WGPUBlendFactor
        {
            switch  (value)
            {
            case    FEBF_ZERO:                      return  WGPUBlendFactor_Zero;
            case    FEBF_ONE:                       return  WGPUBlendFactor_One;
            case    FEBF_SRC_COLOR:                 return  WGPUBlendFactor_Src;
            case    FEBF_ONE_MINUS_SRC_COLOR:       return  WGPUBlendFactor_OneMinusSrc;
            case    FEBF_DST_COLOR:                 return  WGPUBlendFactor_Dst;
            case    FEBF_ONE_MINUS_DST_COLOR:       return  WGPUBlendFactor_OneMinusDst;
            case    FEBF_SRC_ALPHA:                 return  WGPUBlendFactor_SrcAlpha;
            case    FEBF_ONE_MINUS_SRC_ALPHA:       return  WGPUBlendFactor_OneMinusSrcAlpha;
            case    FEBF_DST_ALPHA:                 return  WGPUBlendFactor_DstAlpha;
            case    FEBF_ONE_MINUS_DST_ALPHA:       return  WGPUBlendFactor_OneMinusDstAlpha;
            case    FEBF_CONSTANT_COLOR:            return  WGPUBlendFactor_Constant;
            case    FEBF_ONE_MINUS_CONSTANT_COLOR:  return  WGPUBlendFactor_OneMinusConstant;
            case    FEBF_CONSTANT_ALPHA:            return  WGPUBlendFactor_Constant;
            case    FEBF_ONE_MINUS_CONSTANT_ALPHA:  return  WGPUBlendFactor_OneMinusConstant;
            case    FEBF_SRC_ALPHA_SATURATE:        return  WGPUBlendFactor_SrcAlphaSaturated;
            default:                                return  def;
            }
        };
        auto    toBlendOp   =   [](int value,WGPUBlendOperation def) -> WGPUBlendOperation
        {
            switch  (value)
            {
            case    FEBO_ADD:               return  WGPUBlendOperation_Add;
            case    FEBO_SUBTRACT:          return  WGPUBlendOperation_Subtract;
            case    FEBO_REVERSE_SUBTRACT:  return  WGPUBlendOperation_ReverseSubtract;
            case    FEBO_MIN:               return  WGPUBlendOperation_Min;
            case    FEBO_MAX:               return  WGPUBlendOperation_Max;
            default:                        return  def;
            }
        };
        blendState.color.srcFactor  =   toBlendFactor(info._blendSrcColor
                                                    ,info._premultipliedAlpha
                                                        ? WGPUBlendFactor_One
                                                        : WGPUBlendFactor_SrcAlpha);
        blendState.color.dstFactor  =   toBlendFactor(info._blendDstColor,WGPUBlendFactor_OneMinusSrcAlpha);
        blendState.color.operation  =   toBlendOp(info._blendColorOp,WGPUBlendOperation_Add);
        blendState.alpha.srcFactor  =   toBlendFactor(info._blendSrcAlpha,WGPUBlendFactor_One);
        blendState.alpha.dstFactor  =   toBlendFactor(info._blendDstAlpha,WGPUBlendFactor_Zero);
        blendState.alpha.operation  =   toBlendOp(info._blendAlphaOp,WGPUBlendOperation_Add);

        WGPUColorTargetState colorTarget = {};
        /// 与实际的渲染目标格式一致:未显式覆盖时跟随交换链格式
        /// (无窗口/离屏时为 RGBA8Unorm)。WebGPU 要求管线颜色目标格式与
        /// render pass 附件格式完全相同,硬编码任一格式都会在另一种目标上失效。
        colorTarget.format          =   info._colorFormatOverride
                                        ? system2Native(info._colorFormat)
                                        : wgDevice.surfaceFormat();
        colorTarget.blend           =   &blendState;
        /// 颜色写入掩码:Vulkan 位序 R=1/G=2/B=4/A=8
        colorTarget.writeMask       =   WGPUColorWriteMask_None;
        if ((info._colorWriteMask & 0x1) != 0)
            colorTarget.writeMask   |=  WGPUColorWriteMask_Red;
        if ((info._colorWriteMask & 0x2) != 0)
            colorTarget.writeMask   |=  WGPUColorWriteMask_Green;
        if ((info._colorWriteMask & 0x4) != 0)
            colorTarget.writeMask   |=  WGPUColorWriteMask_Blue;
        if ((info._colorWriteMask & 0x8) != 0)
            colorTarget.writeMask   |=  WGPUColorWriteMask_Alpha;

        fragmentState.targetCount   =   1;
        fragmentState.targets       =   &colorTarget;
        pipelineDesc.fragment       =   &fragmentState;

        WGPUDepthStencilState depthStencilState     =   {};
        depthStencilState.nextInChain               =   nullptr;
        /// 与渲染目标深度格式对齐:FMT_D32_S8_UNORM -> Depth32FloatStencil8。
        /// 若与渲染 pass 中实际深度附件格式不一致,会触发验证错误:
        /// "Incompatible depth-stencil attachment format"。
        depthStencilState.format                    =   WGPUTextureFormat_Depth32FloatStencil8;
        depthStencilState.depthWriteEnabled         =   info._enableDepthWrite ? WGPUOptionalBool_True
                                                                               : WGPUOptionalBool_False;
        auto    toCompare   =   [](int value)
        {
            /// WebGPU 的 Undefined=0,Never=1...Always=8;本工程枚举与 Vulkan 对齐(Never=0)
            return  (value < 0) ? WGPUCompareFunction_LessEqual
                                : WGPUCompareFunction(value + 1);
        };
        auto    toStencilOp =   [](int value)
        {
            switch (value)
            {
            case    FESO_ZERO               :   return  WGPUStencilOperation_Zero;
            case    FESO_REPLACE            :   return  WGPUStencilOperation_Replace;
            case    FESO_INCREMENT_CLAMP    :   return  WGPUStencilOperation_IncrementClamp;
            case    FESO_DECREMENT_CLAMP    :   return  WGPUStencilOperation_DecrementClamp;
            case    FESO_INVERT             :   return  WGPUStencilOperation_Invert;
            case    FESO_INCREMENT_WRAP     :   return  WGPUStencilOperation_IncrementWrap;
            case    FESO_DECREMENT_WRAP     :   return  WGPUStencilOperation_DecrementWrap;
            default                         :   return  WGPUStencilOperation_Keep;
            }
        };
        depthStencilState.depthCompare              =   toCompare(info._depthCompare);
        depthStencilState.depthBias                 =   info._depthBiasEnable ? int32_t(info._depthBiasConstant) : 0;
        depthStencilState.depthBiasSlopeScale       =   info._depthBiasEnable ? info._depthBiasSlope : 0.0f;
        depthStencilState.depthBiasClamp            =   info._depthBiasEnable ? info._depthBiasClamp : 0.0f;
        depthStencilState.stencilFront.compare      =   toCompare(info._stencil._compare);
        depthStencilState.stencilFront.failOp       =   toStencilOp(info._stencil._failOp);
        depthStencilState.stencilFront.depthFailOp  =   toStencilOp(info._stencil._depthFailOp);
        depthStencilState.stencilFront.passOp       =   toStencilOp(info._stencil._passOp);
        depthStencilState.stencilWriteMask          =   info._stencil._writeMask;
        depthStencilState.stencilReadMask           =   info._stencil._readMask;
        depthStencilState.stencilBack               =   depthStencilState.stencilFront;

        pipelineDesc.depthStencil                   =   &depthStencilState;

        _native =   wgpuDeviceCreateRenderPipeline(wgDevice.device(),&pipelineDesc);
        assert(_native != nullptr);
        return _native != nullptr;
    }

    DSets   WGPipeline::createDSets()
    {
        DSets dSets;
        if (_dsLayouts.empty())
            return dSets;

        auto pool = _ctx.device().createDSetPool();
        if (pool)
        {
            _pools.push_back(pool);
        }

        for (auto layout : _dsLayouts)
        {
            auto dSet = layout->createDSet();
            if (dSet)
            {
                dSets.push_back(dSet);
            }
        }

        return dSets;
    }
}
