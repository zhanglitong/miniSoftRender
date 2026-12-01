#pragma     once

#include    "../FEXML.hpp"
#include    "FEPipeline.h"
#include    "FEDevice.h"

namespace   FE
{

    /// <summary>
    /// 管线加载辅助类,负责从 XML 配置构建着色器与管线
    /// </summary>
    class   FEPipelineHelper :public RSObject
    {
    public:
        /// <summary>
        /// 从 xml 文件加载管线。sampleCount 为渲染目标采样数(MSAA),
        /// 需与 FEScene 当前渲染目标一致,否则动态渲染验证失败。
        /// colorFormat 为渲染目标颜色格式:xml 未显式指定 colorFormat 时以它覆盖,
        /// 动态渲染要求管线声明的格式与实际附件格式完全一致。
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="device">渲染设备</param>
        /// <param name="renderPass">关联渲染通道</param>
        /// <param name="fileName">xml 配置文件路径</param>
        /// <param name="sampleCount">渲染目标采样数</param>
        /// <param name="colorFormat">渲染目标颜色格式</param>
        /// <returns>创建出的管线列表</returns>
        static  Pipelines   create(FEContext& ctx,FEDevice& device,RenderPass renderPass,const char* fileName,uint sampleCount = 1,FEFormat colorFormat = FMT_NONE);
        /// <summary>
        /// 从已解析的 XML 节点加载管线
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="device">渲染设备</param>
        /// <param name="renderPass">关联渲染通道</param>
        /// <param name="node">xml 节点</param>
        /// <param name="prefix">资源路径前缀</param>
        /// <param name="sampleCount">渲染目标采样数</param>
        /// <param name="colorFormat">渲染目标颜色格式</param>
        /// <returns>创建出的管线列表</returns>
        static  Pipelines   create(FEContext& ctx,FEDevice& device,RenderPass renderPass,XMLNode* node,const String& prefix,uint sampleCount = 1,FEFormat colorFormat = FMT_NONE);
    protected:
        /// <summary>
        /// 按 xml 节点创建单个管线
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="device">渲染设备</param>
        /// <param name="renderPass">关联渲染通道</param>
        /// <param name="cInfo">管线创建参数</param>
        /// <param name="node">xml 节点</param>
        /// <param name="prefix">资源路径前缀</param>
        /// <param name="plType">管线类型名</param>
        /// <returns>创建出的管线</returns>
        static  Pipeline    createPipeline(FEContext& ctx,FEDevice& device,RenderPass renderPass,FEPipeline::CreateInfo& cInfo,XMLNode* node,const String& prefix,const char* plType);

        /// <summary>
        /// 从文件创建着色器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="device">渲染设备</param>
        /// <param name="path">着色器文件路径</param>
        /// <returns>创建出的着色器</returns>
        static  Shader      createShader(FEContext& ctx,FEDevice& device,const String& path);


    };
}
