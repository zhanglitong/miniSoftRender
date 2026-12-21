
#include    "VKGPipeline.h"
#include    "VKDevice.h"
#include    "VKShader.h"
#include    "FEVulkan.h"
namespace   FE
{
    VKGPipeline::~VKGPipeline()
    {
        _pools.clear();

        if (_native)
        {
            auto&   vkDevice    =   (VKDevice&)_ctx.device();
            auto    device      =   vkDevice.logicalDevice();
            vkDestroyPipeline(device, _native, nullptr);
            vkDestroyPipelineLayout(device, _layout, nullptr);
        }
    }

    /// <summary>
    /// 按 shader 反射结果生成描述符集布局:同一个 set 内的 VS/FS binding 合并,
    /// 不同 set 各自生成一套布局,返回的数组下标即 set 号(缺失的 set 补空布局),
    /// 供 VkPipelineLayout 的 pSetLayouts 直接按序号取用
    /// </summary>
    DSetLayouts createDSLayoutFromShaders(FEContext& ctx,FEDevice& device,const Shaders& shaders)
    {
        (void)device;
        /// set -> (binding -> 合并后的 binding)
        std::map<uint32_t,std::map<uint32_t,FEDSetBinding>> setMaps;

        for (const auto& shader : shaders)
        {
            if (!shader) continue;
            const auto* pShader      =   shader.get();
            const auto* vkShader     =   static_cast<const VKShader*>(pShader);
            const auto& reflectData  =   vkShader->reflectData();

            for (const auto& binding : reflectData._bindings)
            {
                auto&       bindingMap  =   setMaps[binding._set];
                uint32_t    key         =   binding._binding;
                auto        it          =   bindingMap.find(key);
                if (it != bindingMap.end())
                {
                    it->second._stageFlags =    (it->second._stageFlags | binding._stageFlags);
                }
                else
                {
                    bindingMap[key]         =   binding;
                }
            }
        }

        if (setMaps.empty())
            return {};

        DSetLayouts     layouts;
        const uint32_t  maxSet  =   setMaps.rbegin()->first;
        layouts.resize(maxSet + 1);
        for (auto& pair : setMaps)
        {
            std::vector<FEDSetBinding>  allBindings;
            for (auto& bindPair : pair.second)
            {
                /// 趟变体管线可能换成另一阶段的着色器读取同一描述符
                /// (如阴影趟顶点着色器读取母版只在片元阶段声明的全局 UBO),
                /// 而布局按母版反射结果只包含片元阶段,导致该阶段读不到数据;
                /// 这里统一放开全部图形阶段,保证复用母版布局的趟变体可访问
                bindPair.second._stageFlags =   bindPair.second._stageFlags
                                            |   ST_VERTEX_BIT
                                            |   ST_TESSELLATION_CONTROL_BIT
                                            |   ST_TESSELLATION_EVALUATION_BIT
                                            |   ST_GEOMETRY_BIT
                                            |   ST_FRAGMENT_BIT;
                allBindings.push_back(bindPair.second);
            }

            std::sort(allBindings.begin(), allBindings.end(), [](const FEDSetBinding& a, const FEDSetBinding& b)
            {
                return a._binding < b._binding;
            });

            FEDSetLayout::CreateInfo info;
            info._setNumber =   pair.first;
            info._bindings  =   allBindings;
            /// bindless 纹理描述符数组:反射出的定长数组元素数统一按容量对齐,
            /// 该 set 还必须按"更新后绑定"布局创建(材质运行期会改写单个槽位),
            /// 与设备侧全局 bindless 布局保持完全一致才能互相兼容
            for (auto& bind : info._bindings)
            {
                if (bind._name != BINDLESS_TEX_NAME || bind._descriptorType != DT_COMBINED_IMAGE_SAMPLER)
                    continue;
                bind._descriptorCount       =   uint16_t(BINDLESS_TEX_CAPACITY);
                info._descriptorIndexing    =   true;
            }

            auto layout = new VKDSetLayout(ctx);
            if (layout->create(info))
                layouts[pair.first] =   layout;
            else
                delete layout;
        }
        /// 空槽补空布局:shader 未声明某个 set 时,VkPipelineLayout 仍需该位置的布局对象
        for (uint32_t i = 0; i < layouts.size(); ++i)
        {
            if (layouts[i] != nullptr)
                continue;
            FEDSetLayout::CreateInfo info;
            info._setNumber =   i;
            auto layout = new VKDSetLayout(ctx);
            if (layout->create(info))
                layouts[i]  =   layout;
            else
                delete layout;
        }
        return layouts;
    }


    bool    VKGPipeline::create(const FEGPipeline::CreateInfo& info) 
    {
        using   PushConsts  =   std::vector<VkPushConstantRange>;
        auto&   vkDevice    =   (VKDevice&)_ctx.device();
        auto    device      =   vkDevice.logicalDevice();
        _cInfo  =   info;
        /// 三态状态解析为实际值,-1 回落到引擎默认值
        const   FERenderStateValue  rs  =   resolveRenderState(info._state);
        VkPipelineLayoutCreateInfo pipelineLayoutCI{};

        Shaders     shaders;
        PushConsts  pushConsts;

        for (auto& shader : info._shaders)
        {
            if (shader == nullptr)  
                continue;
            shaders.emplace_back(shader);
            auto    vkShader    =   shader->as<VKShader>();
            auto    refect      =   vkShader->reflectData();
            pushConsts.insert(pushConsts.end(),refect._pushConstants.begin(),refect._pushConstants.end());
            if (!refect._pushConstants.empty())
                _cInfo._pushConstantStage  |=  refect._stage;
        }
        _dsLayouts  =   info._dsLayouts.empty()
                    ?   createDSLayoutFromShaders(_ctx,_ctx.device(),shaders)
                    :   info._dsLayouts;
        /// 指定 set 重建为 push descriptor 布局:该 set 不绑定描述符集,
        /// 由命令缓冲在绘制前用 vkCmdPushDescriptorSetKHR 直接推送。
        /// 注意:_cInfo._dsLayouts 仍保留普通布局,材质照常创建描述符集(只作绑定数据源),
        /// 这样 push 与普通路径的写入内容完全一致,关闭时可直接回退。
        DSetLayouts pipelineLayouts    =   _dsLayouts;
        for (uint32 set = 0; set < uint32(pipelineLayouts.size()) && set < 32; ++set)
        {
            if ((info._pushSetMask & (1u << set)) == 0 || pipelineLayouts[set] == nullptr)
                continue;
            FEDSetLayout::CreateInfo    li  =   pipelineLayouts[set]->cInfo();
            li._pushDescriptor      =   true;
            DSetLayout  pushLayout  =   _ctx.device().createDSLayout();
            if (pushLayout != nullptr && pushLayout->create(li))
                pipelineLayouts[set]    =   pushLayout;
            else
                /// 布局没换成 push,必须收回掩码:否则绘制期会对着普通布局推送
                _cInfo._pushSetMask &=  ~(1u << set);
        }
        /// 记录实际使用的布局,供只替换阶段着色器的 pass 变体复用
        _cInfo._dsLayouts   =   _dsLayouts;
        /// push 布局必须活到管线销毁:vkCmdPushDescriptorSetKHR 记录时要用它校验绑定
        _pushLayouts    =   pipelineLayouts;
        std::vector<VkDescriptorSetLayout>  vkLayouts;
        vkLayouts.reserve(pipelineLayouts.size());
        for (auto& var : pipelineLayouts)
            vkLayouts.push_back(var ? (VkDescriptorSetLayout)var->native() : nullptr);

        pipelineLayoutCI.sType                  =    VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        pipelineLayoutCI.pNext                  =    nullptr;
        pipelineLayoutCI.setLayoutCount         =    (uint)vkLayouts.size();
        pipelineLayoutCI.pSetLayouts            =    vkLayouts.empty() ? nullptr : vkLayouts.data();
        pipelineLayoutCI.pushConstantRangeCount =    (uint)pushConsts.size();
        pipelineLayoutCI.pPushConstantRanges    =    pushConsts.data();
        VK_CHECK_RESULT(vkCreatePipelineLayout(device, &pipelineLayoutCI, nullptr, &_layout));

        /// 锟解部锟斤拷询使锟斤拷
        _cInfo._pushConstant   =   !pushConsts.empty();

        VkGraphicsPipelineCreateInfo pipelineCI{};
        pipelineCI.sType                =   VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineCI.layout               =  _layout;
        pipelineCI.renderPass           =   (VkRenderPass)(info._renderPass ? info._renderPass->native():nullptr);

        VkPipelineInputAssemblyStateCreateInfo inputAssemblyStateCI{};
        inputAssemblyStateCI.sType      =   VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        inputAssemblyStateCI.topology   =   system2Native(_cInfo._inputAssemblyState._primitive);

        // Rasterization state
        VkPipelineRasterizationStateCreateInfo rasterizationStateCI{};
        rasterizationStateCI.sType                      =   VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterizationStateCI.polygonMode                =   (rs._fillMode == FEFM_LINE)
                                                        ?   VK_POLYGON_MODE_LINE
                                                        :   ((rs._fillMode == FEFM_POINT)
                                                            ?   VK_POLYGON_MODE_POINT
                                                            :   VK_POLYGON_MODE_FILL);
        // cullMode: 0=NONE, 1=FRONT, 2=BACK, 3=FRONT_AND_BACK
        {
            VkCullModeFlagBits cullMode =   VK_CULL_MODE_BACK_BIT;
            switch (rs._cullMode)
            {
            case 0: cullMode = VK_CULL_MODE_NONE; break;
            case 1: cullMode = VK_CULL_MODE_FRONT_BIT; break;
            case 2: cullMode = VK_CULL_MODE_BACK_BIT; break;
            case 3: cullMode = VK_CULL_MODE_FRONT_AND_BACK; break;
            }
            rasterizationStateCI.cullMode               =   cullMode;
        }
        rasterizationStateCI.frontFace                  =   (rs._frontFace == FEFF_CLOCKWISE)
                                                        ?   VK_FRONT_FACE_CLOCKWISE
                                                        :   VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rasterizationStateCI.depthClampEnable           =   VK_FALSE;
        rasterizationStateCI.rasterizerDiscardEnable    =   VK_FALSE;
        rasterizationStateCI.depthBiasEnable            =   rs._depthBias ? VK_TRUE : VK_FALSE;
        rasterizationStateCI.depthBiasConstantFactor    =   rs._depthBiasConstant;
        rasterizationStateCI.depthBiasSlopeFactor       =   rs._depthBiasSlope;
        rasterizationStateCI.depthBiasClamp             =   rs._depthBiasClamp;
        rasterizationStateCI.lineWidth                  =   rs._lineWidth;

        VkPipelineColorBlendAttachmentState blendAttachmentState{};
        blendAttachmentState.colorWriteMask             =   uint32(rs._colorWriteMask);
        blendAttachmentState.blendEnable                =   rs._blend ? VK_TRUE : VK_FALSE;
        if (rs._blend)
        {
            blendAttachmentState.srcColorBlendFactor    =   VkBlendFactor(rs._blendSrcColor);
            blendAttachmentState.dstColorBlendFactor    =   VkBlendFactor(rs._blendDstColor);
            blendAttachmentState.colorBlendOp           =   VkBlendOp(rs._blendColorOp);
            blendAttachmentState.srcAlphaBlendFactor    =   VkBlendFactor(rs._blendSrcAlpha);
            blendAttachmentState.dstAlphaBlendFactor    =   VkBlendFactor(rs._blendDstAlpha);
            blendAttachmentState.alphaBlendOp           =   VkBlendOp(rs._blendAlphaOp);
        }
        VkPipelineColorBlendStateCreateInfo colorBlendStateCI{};
        colorBlendStateCI.sType                         =   VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        colorBlendStateCI.attachmentCount               =   info._colorAttachmentCount;
        colorBlendStateCI.pAttachments                  =   (info._colorAttachmentCount > 0) ? &blendAttachmentState : nullptr;

        VkPipelineViewportStateCreateInfo viewportStateCI{};
        viewportStateCI.sType                           =   VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewportStateCI.viewportCount                   =   1;
        viewportStateCI.scissorCount                    =   1;

        std::vector<VkDynamicState> dynamicStateEnables;
        for (auto& var: _cInfo._dynamicStates)
        {
            auto    state   =   system2Native(var);
            dynamicStateEnables.push_back(state);
        }
        /// 确保光栅化动态状态始终启用 (appDynamicState 会设置这些状态);
        /// 自动追加的状态同步写回创建参数,供命令缓冲在设置前查询
        auto    fnHas   =   [&](VkDynamicState s)
        {
            return  std::find(dynamicStateEnables.begin(), dynamicStateEnables.end(), s) != dynamicStateEnables.end();
        };
        auto    fnEnsure    =   [&](DynamicState state,VkDynamicState nativeState)
        {
            if (fnHas(nativeState))
                return;
            dynamicStateEnables.push_back(nativeState);
            _cInfo._dynamicStates.push_back(state);
        };
        fnEnsure(CULL_MODE,                             VK_DYNAMIC_STATE_CULL_MODE);
        fnEnsure(DEPTH_TEST_ENABLE,                     VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE);
        fnEnsure(LINE_WIDTH,                            VK_DYNAMIC_STATE_LINE_WIDTH);
        /// 材质状态需要在绘制前动态下发:深度写入/比较/偏移/边界、模板掩码、
        /// 正面朝向与混合常量(填充模式由管线变体固化)
        fnEnsure(DEPTH_WRITE_ENABLE,                    VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE);
        fnEnsure(DEPTH_COMPARE_OP,                      VK_DYNAMIC_STATE_DEPTH_COMPARE_OP);
        fnEnsure(DEPTH_BIAS,                            VK_DYNAMIC_STATE_DEPTH_BIAS);
        fnEnsure(DEPTH_BIAS_ENABLE,                     VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE);
        fnEnsure(DEPTH_BOUNDS,                          VK_DYNAMIC_STATE_DEPTH_BOUNDS);
        fnEnsure(DEPTH_BOUNDS_TEST_ENABLE,              VK_DYNAMIC_STATE_DEPTH_BOUNDS_TEST_ENABLE);
        fnEnsure(STENCIL_COMPARE_MASK,                  VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK);
        fnEnsure(STENCIL_WRITE_MASK,                    VK_DYNAMIC_STATE_STENCIL_WRITE_MASK);
        fnEnsure(STENCIL_REFERENCE,                     VK_DYNAMIC_STATE_STENCIL_REFERENCE);
        fnEnsure(FRONT_FACE,                            VK_DYNAMIC_STATE_FRONT_FACE);
        fnEnsure(BLEND_CONSTANTS,                       VK_DYNAMIC_STATE_BLEND_CONSTANTS);

        VkPipelineDynamicStateCreateInfo dynamicStateCI{};
        dynamicStateCI.sType                            =   VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamicStateCI.pDynamicStates                   =   dynamicStateEnables.data();
        dynamicStateCI.dynamicStateCount                =   static_cast<uint32_t>(dynamicStateEnables.size());

        VkPipelineDepthStencilStateCreateInfo depthStencilStateCI{};
        depthStencilStateCI.sType                       =   VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depthStencilStateCI.depthTestEnable             =   rs._depthTest ? VK_TRUE : VK_FALSE;
        depthStencilStateCI.depthWriteEnable            =   rs._depthWrite ? VK_TRUE : VK_FALSE;
        depthStencilStateCI.depthCompareOp              =   VkCompareOp(rs._depthCompare);
        depthStencilStateCI.depthBoundsTestEnable       =   rs._depthBounds ? VK_TRUE : VK_FALSE;
        depthStencilStateCI.minDepthBounds              =   rs._depthBoundsMin;
        depthStencilStateCI.maxDepthBounds              =   rs._depthBoundsMax;
        depthStencilStateCI.back.failOp                 =   VkStencilOp(rs._stencil._failOp);
        depthStencilStateCI.back.passOp                 =   VkStencilOp(rs._stencil._passOp);
        depthStencilStateCI.back.depthFailOp            =   VkStencilOp(rs._stencil._depthFailOp);
        depthStencilStateCI.back.compareOp              =   VkCompareOp(rs._stencil._compare);
        depthStencilStateCI.back.compareMask            =   rs._stencil._readMask;
        depthStencilStateCI.back.writeMask              =   rs._stencil._writeMask;
        depthStencilStateCI.back.reference              =   rs._stencil._reference;
        depthStencilStateCI.stencilTestEnable           =   rs._stencilEnable ? VK_TRUE : VK_FALSE;
        depthStencilStateCI.front                       =   depthStencilStateCI.back;

        VkPipelineMultisampleStateCreateInfo multisampleStateCI{};
        multisampleStateCI.sType                        =   VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisampleStateCI.rasterizationSamples         =   sampleCount2Native(info._sampleCount);
        multisampleStateCI.pSampleMask                  =   nullptr;
        // 无 color attachment 的管线（如 OIT geometry pass）alpha-to-coverage 无意义且会触发 VUID-08891
        multisampleStateCI.alphaToCoverageEnable        =   (info._colorAttachmentCount > 0) ? VK_TRUE : VK_FALSE;

        std::vector<VkVertexInputBindingDescription>    vertexInputBindings; 
        std::vector<VkVertexInputAttributeDescription>  vertexInputAttributs;
        vertexInputBindings.resize(_cInfo._binds.size());

        for (size_t i = 0; i < _cInfo._binds.size(); i++)
        {
            auto&   sysBind                     =   _cInfo._binds[i];
            vertexInputBindings[i].binding      =   sysBind.binding;
            vertexInputBindings[i].stride       =   sysBind.stride;
            vertexInputBindings[i].inputRate    =   (VkVertexInputRate)sysBind.inputRate;

            for (auto& var: sysBind.inputs)
            {
                VkVertexInputAttributeDescription   attr    =   {};
                attr.binding     =   sysBind.binding;
                attr.location    =   var.location;
                attr.format      =   system2Native(var.format);
                attr.offset      =   var.offset;
                vertexInputAttributs.emplace_back(attr);
            }
        }
        // Vertex input state used for pipeline creation
        VkPipelineVertexInputStateCreateInfo vsState{};
        vsState.sType                            =   VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vsState.vertexBindingDescriptionCount    =   (uint)vertexInputBindings.size();
        vsState.pVertexBindingDescriptions       =   vertexInputBindings.data();
        vsState.vertexAttributeDescriptionCount  =   (uint)vertexInputAttributs.size();
        vsState.pVertexAttributeDescriptions     =   vertexInputAttributs.data();

        // Shaders
        std::vector<VkPipelineShaderStageCreateInfo> shaderStages;
        shaderStages.resize(shaders.size());
        for (size_t i = 0; i < shaders.size(); i++)
        {
            shaderStages[i]                 =   {};
            shaderStages[i].sType           =   VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            shaderStages[i].stage           =   (VkShaderStageFlagBits)system2Native(shaders[i]->cInfo()._shaderType);
            shaderStages[i].module          =   (VkShaderModule)(shaders[i]->native());
            shaderStages[i].pName           =   "main";
        }

        // Set pipeline shader stage info
        pipelineCI.stageCount           =   static_cast<uint32_t>(shaderStages.size());
        pipelineCI.pStages              =   shaderStages.data();

        // Assign the pipeline states to the pipeline creation info structure
        pipelineCI.pVertexInputState    =   &vsState;
        pipelineCI.pInputAssemblyState  =   &inputAssemblyStateCI;
        pipelineCI.pRasterizationState  =   &rasterizationStateCI;
        pipelineCI.pColorBlendState     =   &colorBlendStateCI;
        pipelineCI.pMultisampleState    =   &multisampleStateCI;
        pipelineCI.pViewportState       =   &viewportStateCI;
        pipelineCI.pDepthStencilState   =   &depthStencilStateCI;
        pipelineCI.pDynamicState        =   &dynamicStateCI;

        // New create info to define color, depth and stencil attachments at pipeline create time
        VkPipelineRenderingCreateInfoKHR    pRenderingCreateInfo    =   {};
        /// 动态渲染要求管线声明的颜色格式与实际附件一致;
        /// 未覆盖时沿用引擎默认(R8G8B8A8_UNORM,与交换链/离屏目标一致)
        VkFormat    colorAttrFormats[]                  =   {info._colorFormatOverride
                                                            ? system2Native(info._colorFormat)
                                                            : VK_FORMAT_R8G8B8A8_UNORM};
        pRenderingCreateInfo.sType                      =   VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR;
        pRenderingCreateInfo.colorAttachmentCount       =   info._colorAttachmentCount;
        pRenderingCreateInfo.pColorAttachmentFormats    =   (info._colorAttachmentCount > 0) ? colorAttrFormats : nullptr;
        pRenderingCreateInfo.depthAttachmentFormat      =   info._depthFormatOverride
                                                            ? system2Native(info._depthFormat)
                                                            : VK_FORMAT_D32_SFLOAT_S8_UINT;
        /// 模板格式只在深度格式自带模板位时声明,否则必须为 UNDEFINED
        if (info._depthFormatOverride && info._depthFormat == FMT_D32_UNORM)
            pRenderingCreateInfo.stencilAttachmentFormat =   VK_FORMAT_UNDEFINED;
        else
            pRenderingCreateInfo.stencilAttachmentFormat =   pRenderingCreateInfo.depthAttachmentFormat;

        pipelineCI.pNext    =   &pRenderingCreateInfo;
        

        // Create rendering pipeline using the specified states
        (void)vkCreateGraphicsPipelines(device, nullptr, 1, &pipelineCI, nullptr, &_native);

        return  _native != nullptr;
    }

    DSets   VKGPipeline::createDSets() 
    {
        std::lock_guard<std::mutex> lock(_poolMutex);
        /// 返回数组与布局等长:下标即 set 号,push 集占位 nullptr。
        /// 调用方据此区分"push 集按设计没有描述符集"与"创建失败"(返回空数组)
        DSets       result(_dsLayouts.size());
        DSetPoolVK  pool    =   nullptr;
        for (size_t i = 0; i < _dsLayouts.size(); i++)
        {
            if (_dsLayouts[i] == nullptr)
                continue;
            /// bindless 纹理描述符数组由设备全局持有,材质不再分配自己的描述符集
            if (_dsLayouts[i]->cInfo()._descriptorIndexing)
                continue;
            /// 空布局(着色器在该 set 未声明任何绑定)无需分配
            if (_dsLayouts[i]->cInfo()._bindings.empty())
                continue;
            /// push 集不分配描述符集,绑定数据由材质侧 CPU 表提供
            if (i < 32 && (_cInfo._pushSetMask & (1u << i)) != 0)
                continue;
            if (pool == nullptr)
            {
                for (auto& var : _pools)
                {
                    if (!var->hasFree() )
                        continue;
                    pool    =   var;
                    break;
                }
                if (pool == nullptr)
                {
                    pool    =   new VKDSetPool(_ctx);
                    FEDSetPool::CreateInfo  info;
                    info._layouts   =   _dsLayouts;
                    info._maxSets   =   64;
                    if(!pool->create(info))
                        return  {};
                    _pools.emplace_back(pool);
                }
            }

            DSet    dset    =   _ctx.device().createDSet();
            FEDSet::CreateInfo  cInfo;
            cInfo._layout   =   _dsLayouts[i];
            cInfo._pool     =   pool;
            /// 记录 set 号,材质层按 set 过滤/覆盖绑定时依赖该值
            cInfo._set      =   (uint)i;
            
            if(!dset->create(cInfo))
                return  {};
            result[i]   =   dset;
        }
        return  result;
    }

    
}
