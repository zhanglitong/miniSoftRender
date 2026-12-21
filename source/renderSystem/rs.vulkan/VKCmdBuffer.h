#pragma     once

#include    "graphic/FECmdBuffer.h"
#include    "FEVulkan.h"

namespace   FE
{
    class   VKCmdBuffer :public TRSObject<VkCommandBuffer,FECmdBuffer>
    {
    public:
        VKCmdBuffer(FEContext& ctx)
            :TRSObject<VkCommandBuffer,FECmdBuffer>(ctx)
        {
        }
        VKCmdBuffer(const VKCmdBuffer& other)
            :TRSObject<VkCommandBuffer,FECmdBuffer>(other)
        {}

        virtual ~VKCmdBuffer();

        virtual bool        create(const CreateInfo& cInf)  override;
        virtual FEResult    reset()                         override;
        virtual FEResult    begin(bool oneTimeSubmit)       override;
        virtual FEResult    setViewport(uint first,uint cnt,const Viewport*)    override;
        virtual FEResult    setScissor(uint first,uint cnt,const RectU32*)      override;
        virtual FEResult    setLineWidth(float width)       override;
        virtual FEResult    setCullMode(CullMode m)         override;
        virtual FEResult    setDepthTest(bool bEnabled)     override;
        virtual FEResult    setDepthWrite(bool bEnabled)    override;
        virtual FEResult    setDepthCompare(int compare)    override;
        virtual FEResult    setDepthBias(bool bEnabled,float constant,float slope,float clamp) override;
        virtual FEResult    setDepthBounds(bool bEnabled,float minDepth,float maxDepth) override;
        virtual FEResult    setStencil(const FEStencilState& state) override;
        virtual FEResult    setBlendConstants(const float4& constants) override;
        virtual FEResult    setFrontFace(int face)          override;
        virtual FEResult    setFillMode(int mode)           override;
        virtual FEResult    beginRenderPass(BeginInfo& rs)  ;
        virtual FEResult    endRenderPass()                 ;

        virtual FEResult    beginRender(const RenderInfo& rs)   override;
        virtual FEResult    endRender(const RenderInfo& rs) override;
         
        virtual FEResult    bindPipeline(Pipeline  pl)      override;
        virtual FEResult    bindDescriptors(const DSetBind&)override;
        virtual FEResult    bindVBO(uint first,uint cnt,const VBOs& vbos,const uint64s& offset)    override;
        virtual FEResult    bindVBO(uint first,const VBO&  vbo,uint64 offset)  override;

        virtual FEResult    bindIBO(IBO ibo,uint64 offset,FEIndexType typpe) override;
        
        virtual FEResult    pushBindings    (FEPipeline* pl,uint16_t set,uint16_t binding,const Bindings& binds) override;
        virtual FEResult    pushTexture     (FEPipeline* pl,uint16_t set,uint16_t binding,TexPtr    ptr) override;
        virtual FEResult    pushDescriptor  (FEPipeline* pl,uint16_t set,uint16_t binding,DSet      ptr) override;
        virtual FEResult    pushBuffer      (FEPipeline* pl,uint16_t set,uint16_t binding,BufferPtr ptr) override;
        virtual FEResult    pushConstants   (FEPipeline* pl,uint32_t shaderBits,uint32_t offset,uint32_t size,const void* data)  override;

        virtual FEResult    copyBuffer(GPUBuffer srcBuf,GPUBuffer dstBuf,uint64 length,uint64 srcOff,uint64 dstOff)    override;
        virtual FEResult    copyBuffer(GPUBuffer srcBuf,GPUBuffer dstBuf,const BufferCopys& ranges) override;

        virtual FEResult    updateBuffer(GPUBuffer,const void* src,uint64 length,uint64 dstOff) override;

        virtual FEResult    fillBuffer(GPUBuffer buf, uint64 dstOff, uint64 size, uint32 value) override;
        virtual FEResult    pipelineBarrier(uint32 srcStageMask, uint32 dstStageMask,
                                             uint32 srcAccessMask, uint32 dstAccessMask) override;
        virtual FEResult    generateMips(GImgView view) override;
        virtual FEResult    copyImage(GImage src,GImage dst,const ImageCopys& regions) override;
       
        virtual FEResult    draw  (   uint32_t firstVertex  
                                    , uint32_t vertexCount
                                    , uint32_t firstInstance
                                    , uint32_t instanceCount) override;

       

        virtual FEResult    drawIndex  (  uint32_t firstIndex
                                        , uint32_t indexCount
                                        , int32_t  vertexOffset
                                        , uint32_t firstInstance
                                        , uint32_t instanceCount
                                        ) override;
        virtual FEResult    drawArrayIndirect(      ITO         buffer,
                                                    uint64      offset,
                                                    uint32_t    drawCount,
                                                    uint32_t    stride) override;
        virtual FEResult    drawIndexedIndirect(    ITO         buffer,
                                                    uint64      offset,
                                                    uint32_t    drawCount,
                                                    uint32_t    stride) override;
        virtual FEResult    drawArrayIndirectCount( ITO         buffer,
                                                    uint64      offset,
                                                    ITO         countBuffer,
                                                    uint64      countOffset,
                                                    uint32_t    maxDrawCount,
                                                    uint32_t    stride) override;
        virtual FEResult    drawIndexedIndirectCount(   ITO         buffer,
                                                        uint64      offset,
                                                        ITO         countBuffer,
                                                        uint64      countOffset,
                                                        uint32_t    maxDrawCount,
                                                        uint32_t    stride) override;

        /// <summary>
        /// 开启 Vulkan 调试标签分组（VK_EXT_debug_utils）
        /// </summary>
        /// <param name="name">标签文本</param>
        /// <param name="color">标签颜色</param>
        /// <returns>命令缓冲或标签非法时返回失败</returns>
        virtual FEResult    beginDebugLabel(const char* name,const float4& color) override;
        /// <summary>
        /// 结束 Vulkan 调试标签分组
        /// </summary>
        /// <returns>命令缓冲非法时返回失败</returns>
        virtual FEResult    endDebugLabel() override;
        /// <summary>
        /// 插入一个独立的 Vulkan 调试标记
        /// </summary>
        /// <param name="name">标记文本</param>
        /// <param name="color">标记颜色</param>
        /// <returns>命令缓冲或标记非法时返回失败</returns>
        virtual FEResult    insertDebugMarker(const char* name,const float4& color) override;

        virtual FEResult    setPrimitiveTopology(EPrimitive pri)  override;

        virtual FEResult    dispatch(uint x,uint y,uint z) override;

        virtual FEResult    end() override;
        virtual FEResult    submit(Queue) override;
    protected:
        VkImage     _colorImage =   nullptr;
        /// <summary>
        /// 当前绑定的图形管线:动态状态设置前用于查询是否已启用
        /// </summary>
        Pipeline    _boundPipeline  =   nullptr;
        /// <summary>
        /// 当前渲染趟区域:图形管线绑定时按动态状态自动下发视口/裁剪
        /// </summary>
        RectU32     _renderRect     =   {};
        /// <summary>
        /// _renderRect 是否已由 beginRender 设置
        /// </summary>
        bool        _hasRenderRect  =   false;
        /// <summary>
        /// 当前绑定管线是否启用了指定动态状态
        /// </summary>
        /// <param name="state">待查询的动态状态</param>
        /// <returns>true 表示可安全下发该动态状态</returns>
        bool        hasDynamic(DynamicState state) const;
        /// <summary>
        /// 图形管线绑定后按当前渲染趟区域下发视口与裁剪矩形
        /// </summary>
        void        applyRenderRect();
    };
}
