#pragma     once

#include    "../FEXML.hpp"
#include    "FEPipeline.h"
#include    "FEDevice.h"

namespace   FE
{

    class   FEPipelineHelper :public RSObject
    {
    public:
        /// <summary>
        /// 从 xml 文件加载管线。sampleCount 为渲染目标采样数(MSAA),
        /// 需与 FEScene 当前渲染目标一致,否则动态渲染验证失败。
        /// colorFormat 为渲染目标颜色格式:xml 未显式指定 colorFormat 时以它覆盖,
        /// 动态渲染要求管线声明的格式与实际附件格式完全一致。
        /// </summary>
        static  Pipelines   create(FEContext& ctx,FEDevice& device,RenderPass renderPass,const char* fileName,uint sampleCount = 1,FEFormat colorFormat = FMT_NONE);
        static  Pipelines   create(FEContext& ctx,FEDevice& device,RenderPass renderPass,XMLNode* node,const String& prefix,uint sampleCount = 1,FEFormat colorFormat = FMT_NONE);
    protected:
        static  Pipeline    createPipeline(FEContext& ctx,FEDevice& device,RenderPass renderPass,FEPipeline::CreateInfo& cInfo,XMLNode* node,const String& prefix,const char* plType);

        static  Shader      createShader(FEContext& ctx,FEDevice& device,const String& path);


    };
}
