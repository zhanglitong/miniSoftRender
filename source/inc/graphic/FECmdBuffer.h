#pragma     once
#include    <variant>
#include    "../FEBuffer.hpp"
#include    "FERenderPass.h"
#include    "FEFrameBuffer.h"
#include    "FEPipeline.h"
#include    "FEDSet.h"
#include    "FETexture.h"
#include    "FEGPUBuffer.h"
#include    "FECmdPool.h"
#include    "../mesh/FEPrimitive.hpp"


namespace   FE
{
    enum    CullMode : uint32_t
    {
        CM_NULL             =   0,      ///< 不丢弃所有面
        CM_FRONT            =   1,      ///< 丢弃正面
        CM_BACK             =   2,      ///< 丢弃背面
        CM_FRONT_AND_BACK   =   3,      ///< 丢弃正反面，即丢弃所有面，与rasterizerDiscardEnable不同，它会执行fs
    };

    class   FEQueue;
    using   Queue       =   SharedPtr<FEQueue>;

    /// <summary>
    /// 渲染目标最多支持的颜色附件数
    /// </summary>
    constexpr   uint32  FERENDER_TARGET_MAX_COLORS =   8;

    /// <summary>
    /// 渲染目标键:只由附件数量、格式、采样数与输出位派生,
    /// 不持有任何视图。可用于跨帧的管线/策略缓存
    /// </summary>
    struct  FERenderTargetKey
    {
        uint32      _colorCount     =   0;                                          ///< 颜色附件数
        FEFormat    _colorFormats[FERENDER_TARGET_MAX_COLORS] = {};                 ///< 各颜色附件格式
        FEFormat    _depthFormat    =   FMT_NONE;                                   ///< 深度格式
        FEFormat    _stencilFormat  =   FMT_NONE;                                   ///< 模板格式
        uint32      _sampleCount    =   1;                                          ///< 采样数
        uint32      _outputs        =   0;                                          ///< 输出位(FEPipelineOutput)

        /// <summary>
        /// 判断两个渲染目标键是否相同
        /// </summary>
        /// <param name="rhs">比较对象</param>
        /// <returns>全部字段一致时返回 true</returns>
        bool    operator==(const FERenderTargetKey& rhs) const
        {
            if (_colorCount != rhs._colorCount
            ||  _depthFormat != rhs._depthFormat
            ||  _stencilFormat != rhs._stencilFormat
            ||  _sampleCount != rhs._sampleCount
            ||  _outputs != rhs._outputs)
            {
                return  false;
            }
            for (uint32 i = 0; i < _colorCount && i < FERENDER_TARGET_MAX_COLORS; ++i)
            {
                if (_colorFormats[i] != rhs._colorFormats[i])
                    return  false;
            }
            return  true;
        }
        /// <summary>
        /// 判断两个渲染目标键是否不同
        /// </summary>
        /// <param name="rhs">比较对象</param>
        /// <returns>任一字段不同时返回 true</returns>
        bool    operator!=(const FERenderTargetKey& rhs) const
        {
            return  !(*this == rhs);
        }
    };
    /// <summary>
    /// 命令缓冲抽象基类,封装渲染/计算/拷贝命令的录制与提交
    /// </summary>
    class   FE_API  FECmdBuffer :public RSObject
    {
    public:
        /// <summary>
        /// 命令缓冲创建参数
        /// </summary>
        struct  CreateInfo
        {
            CMDPool _pool;      ///< 所属命令池
        };

        /// <summary>
        /// 开始渲染帧参数
        /// </summary>
        struct  BeginInfo
        {
            FrameBuffer _frameBuffer;       ///< 目标帧缓冲
            RenderPass  _renderPass;        ///< 关联渲染通道
            RectU32     _rect;              ///< 渲染区域
            float4      _clearColor     =   float4(0,0,0,1);    ///< 清屏颜色
            float       _clearDepth     =   1.0f;               ///< 清屏深度
            uint        _clearStencil   =   0;                  ///< 清屏模板值
        };

        /// <summary>
        /// 渲染通道参数:由建趟方(通常是 RDG)在编译后、执行前构造好的只读契约。
        /// _colorCount 与 _depthFormat 同时表达"是否有颜色/深度附件":
        /// 颜色数 0 表示本趟无颜色输出,深度格式 FMT_NONE 表示无深度附件
        /// </summary>
        struct  RenderInfo
        {
            GImgView    _depth          =   nullptr;    ///< 深度附件视图
            GImgViews   _colors;                        ///< 颜色附件视图列表
            /// <summary>
            /// 多采样解析目标:与 _colors 一一对应,为空表示不解析(直接渲染到 _colors)
            /// </summary>
            GImgViews   _resolveColors;
            uint32      _colorCount     =   0;          ///< 颜色附件数,0 表示无颜色输出
            FEFormat    _colorFormats[FERENDER_TARGET_MAX_COLORS] = {};    ///< 各颜色附件格式
            FEFormat    _depthFormat    =   FMT_NONE;   ///< 深度格式,FMT_NONE 表示无深度附件
            FEFormat    _stencilFormat  =   FMT_NONE;   ///< 模板格式,FMT_NONE 表示无模板附件
            uint32      _sampleCount    =   1;          ///< 采样数(MSAA)
            uint32      _outputs        =   FEPipelineOutput::FE_PO_COLOR | FEPipelineOutput::FE_PO_DEPTH;    ///< 输出位
            RectU32     _rect;                          ///< 渲染区域
            float4      _clearColor     =   float4(0,0,0,1);    ///< 清屏颜色
            float       _clearDepth     =   1.0f;               ///< 清屏深度
            uint        _clearStencil   =   0;                  ///< 清屏模板值
            /// <summary>
            /// color attachment 用 LOAD 而非 CLEAR（OIT 合成趟保留主趟已画内容）
            /// </summary>
            bool        _loadColor      =   false;
            /// <summary>
            /// depth attachment 用 LOAD 而非 CLEAR（OIT Geometry Pass 需保留不透明物体深度做遮挡测试）
            /// </summary>
            bool        _loadDepth      =   false;

            /// <summary>
            /// 颜色附件数
            /// </summary>
            inline  uint32      colorCount() const              { return  _colorCount;    }
            /// <summary>
            /// 指定颜色附件视图
            /// </summary>
            /// <param name="index">附件下标</param>
            /// <returns>视图;下标越界时返回 nullptr</returns>
            inline  GImgView    color(uint32 index) const       { return  index < _colors.size() ? _colors[index] : nullptr; }
            /// <summary>
            /// 全部颜色附件视图
            /// </summary>
            inline  const   GImgViews&  colors() const          { return  _colors;    }
            /// <summary>
            /// 深度附件视图
            /// </summary>
            inline  GImgView    depth() const                   { return  _depth;     }
            /// <summary>
            /// 全部多采样解析目标
            /// </summary>
            inline  const   GImgViews&  resolves() const        { return  _resolveColors;  }
            /// <summary>
            /// 指定颜色附件格式
            /// </summary>
            /// <param name="index">附件下标</param>
            /// <returns>格式;下标越界时返回 FMT_NONE</returns>
            inline  FEFormat    colorFormat(uint32 index) const
            {
                return  index < FERENDER_TARGET_MAX_COLORS ? _colorFormats[index] : FMT_NONE;
            }
            /// <summary>
            /// 深度格式
            /// </summary>
            inline  FEFormat    depthFormat() const             { return  _depthFormat;   }
            /// <summary>
            /// 模板格式
            /// </summary>
            inline  FEFormat    stencilFormat() const           { return  _stencilFormat; }
            /// <summary>
            /// 采样数
            /// </summary>
            inline  uint32      sampleCount() const             { return  _sampleCount;   }
            /// <summary>
            /// 渲染区域
            /// </summary>
            inline  const   RectU32&    rect() const            { return  _rect;          }
            /// <summary>
            /// 输出位(FEPipelineOutput)
            /// </summary>
            inline  uint32      outputs() const                 { return  _outputs;       }
            /// <summary>
            /// 颜色附件是否用 LOAD
            /// </summary>
            inline  bool        loadColor() const               { return  _loadColor;     }
            /// <summary>
            /// 深度附件是否用 LOAD
            /// </summary>
            inline  bool        loadDepth() const               { return  _loadDepth;     }
            /// <summary>
            /// 清屏颜色
            /// </summary>
            inline  const   float4& clearColor() const          { return  _clearColor;    }
            /// <summary>
            /// 清屏深度
            /// </summary>
            inline  float       clearDepth() const              { return  _clearDepth;    }
            /// <summary>
            /// 清屏模板值
            /// </summary>
            inline  uint        clearStencil() const            { return  _clearStencil;  }
            /// <summary>
            /// 是否包含至少一个附件
            /// </summary>
            inline  bool        valid() const
            {
                return  _colorCount > 0 || _depthFormat != FMT_NONE || _depth != nullptr;
            }
            /// <summary>
            /// 派生只读渲染目标键,供跨帧管线/策略缓存使用
            /// </summary>
            /// <returns>不持有视图的纯 POD 键</returns>
            inline  FERenderTargetKey   targetKey() const
            {
                FERenderTargetKey   key;
                key._colorCount     =   _colorCount;
                key._depthFormat    =   _depthFormat;
                key._stencilFormat  =   _stencilFormat;
                key._sampleCount    =   _sampleCount;
                key._outputs        =   _outputs;
                const   uint32  count   =   (_colorCount < FERENDER_TARGET_MAX_COLORS)
                                        ?   _colorCount : FERENDER_TARGET_MAX_COLORS;
                for (uint32 i = 0; i < count; ++i)
                    key._colorFormats[i]    =   _colorFormats[i];
                return  key;
            }
        };
        /// <summary>
        /// 视口参数
        /// </summary>
        struct  Viewport
        {
            float    x;             ///< 视口左上角 X
            float    y;             ///< 视口左上角 Y
            float    width;         ///< 视口宽
            float    height;        ///< 视口高
            float    minDepth;      ///< 最小深度
            float    maxDepth;      ///< 最大深度
        };

        /// <summary>
        /// 描述符集绑定参数
        /// </summary>
        struct  DSetBind
        {
            PLType      plBindPoint     =   PL_GRAPIC;  ///< 管线绑定阶段
            Handle      plLayout        =   nullptr;    ///< 管线布局句柄
            uint        firstSet        =   0;          ///< 起始描述符集编号
            DSets       dSets           =   {};         ///< 描述符集列表
            uint        offsetCount     =   0;          ///< 动态偏移数量
            uint*       offsets         =   nullptr;    ///< 动态偏移数组
        };
        /// <summary>
        /// 缓冲拷贝区间
        /// </summary>
        struct  BufferCopy
        {
            uint64_t    srcOffset;      ///< 源偏移
            uint64_t    dstOffset;      ///< 目标偏移
            uint64_t    size;           ///< 拷贝字节数
        };
        /// <summary>
        /// 单缓冲拷贝区间列表
        /// </summary>
        using   BufferCopys     =   std::vector<BufferCopy>;
        /// <summary>
        /// 多缓冲拷贝区间列表
        /// </summary>
        using   BufferCopyss    =   std::vector<BufferCopys>;
        /// <summary>
        /// 图像子资源拷贝区域: 源/目标格式必须一致
        /// </summary>
        struct  ImageCopy
        {
            /// <summary>
            /// 源 mip 级
            /// </summary>
            uint32  _srcMip     =   0;
            /// <summary>
            /// 源层索引
            /// </summary>
            uint32  _srcLayer   =   0;
            /// <summary>
            /// 目标 mip 级
            /// </summary>
            uint32  _dstMip     =   0;
            /// <summary>
            /// 目标层索引
            /// </summary>
            uint32  _dstLayer   =   0;
            /// <summary>
            /// 拷贝偏移
            /// </summary>
            uint3   _offset     =   {};
            /// <summary>
            /// 拷贝尺寸
            /// </summary>
            uint3   _extent     =   {};
        };
        /// <summary>
        /// 图像拷贝区域列表
        /// </summary>
        using   ImageCopys  =   std::vector<ImageCopy>;
    protected:
        CreateInfo  _cInfo;     ///< 命令缓冲创建参数
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FECmdBuffer(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源命令缓冲</param>
        FECmdBuffer(const FECmdBuffer& other)
            :RSObject(other)
        {}

        /// <summary>
        /// 创建命令缓冲
        /// </summary>
        /// <param name="cInf">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool        create(const CreateInfo& cInf)      =   0;
        /// <summary>
        /// 重置命令缓冲,准备重新录制
        /// </summary>
        /// <returns>执行结果</returns>
        virtual FEResult    reset()                             =   0;
        /// <summary>
        /// 开始录制命令
        /// </summary>
        /// <param name="oneTimeSubmit">是否为一次性提交</param>
        /// <returns>执行结果</returns>
        virtual FEResult    begin(bool oneTimeSubmit = false)   =   0;

        /// <summary>
        /// 设置视口
        /// </summary>
        /// <param name="first">起始视口索引</param>
        /// <param name="cnt">视口数量</param>
        /// <param name="pViewports">视口数组</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setViewport(uint first,uint cnt,const Viewport*)    =   0;
        /// <summary>
        /// 设置裁剪矩形
        /// </summary>
        /// <param name="first">起始矩形索引</param>
        /// <param name="cnt">矩形数量</param>
        /// <param name="pRects">矩形数组</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setScissor(uint first,uint cnt,const RectU32*)      =   0;
        /// <summary>
        /// 设置线宽
        /// </summary>
        /// <param name="width">线宽</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setLineWidth(float width)           =   0;
        /// <summary>
        /// 设置面剔除模式
        /// </summary>
        /// <param name="m">剔除模式</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setCullMode(CullMode m)             =   0;
        /// <summary>
        /// 设置深度测试开关
        /// </summary>
        /// <param name="bEnabled">是否开启深度测试</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setDepthTest(bool bEnabled)         =   0;
        /// <summary>
        /// 设置深度写入开关。不支持动态写入的后端保持空实现,
        /// 该状态由管线变体固化
        /// </summary>
        /// <param name="bEnabled">是否写入深度</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setDepthWrite(bool bEnabled)
        {
            (void)bEnabled;
            return  FEResult::ER_SUCCESS;
        }
        /// <summary>
        /// 设置深度比较函数
        /// </summary>
        /// <param name="compare">比较函数(FEDepthCompare)</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setDepthCompare(int compare)
        {
            (void)compare;
            return  FEResult::ER_SUCCESS;
        }
        /// <summary>
        /// 设置深度偏移
        /// </summary>
        /// <param name="bEnabled">是否开启深度偏移</param>
        /// <param name="constant">常量项</param>
        /// <param name="slope">斜率因子</param>
        /// <param name="clamp">最大值钳制</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setDepthBias(bool bEnabled,float constant,float slope,float clamp)
        {
            (void)bEnabled;
            (void)constant;
            (void)slope;
            (void)clamp;
            return  FEResult::ER_SUCCESS;
        }
        /// <summary>
        /// 设置深度边界测试
        /// </summary>
        /// <param name="bEnabled">是否开启</param>
        /// <param name="minDepth">最小深度</param>
        /// <param name="maxDepth">最大深度</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setDepthBounds(bool bEnabled,float minDepth,float maxDepth)
        {
            (void)bEnabled;
            (void)minDepth;
            (void)maxDepth;
            return  FEResult::ER_SUCCESS;
        }
        /// <summary>
        /// 设置模板测试的掩码与参考值。模板运算与比较函数由管线变体固化,
        /// 这里只下发可动态修改的部分
        /// </summary>
        /// <param name="state">模板状态</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setStencil(const FEStencilState& state)
        {
            (void)state;
            return  FEResult::ER_SUCCESS;
        }
        /// <summary>
        /// 设置混合常量(供 CONSTANT_COLOR/CONSTANT_ALPHA 因子使用)
        /// </summary>
        /// <param name="constants">RGBA 常量</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setBlendConstants(const float4& constants)
        {
            (void)constants;
            return  FEResult::ER_SUCCESS;
        }
        /// <summary>
        /// 设置正面朝向
        /// </summary>
        /// <param name="face">正面朝向(FEFrontFace)</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setFrontFace(int face)
        {
            (void)face;
            return  FEResult::ER_SUCCESS;
        }
        /// <summary>
        /// 设置光栅化填充模式
        /// </summary>
        /// <param name="mode">填充模式(FEFillMode)</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setFillMode(int mode)
        {
            (void)mode;
            return  FEResult::ER_SUCCESS;
        }
        /// <summary>
        /// 开始渲染通道
        /// </summary>
        /// <param name="rs">渲染参数</param>
        /// <returns>执行结果</returns>
        virtual FEResult    beginRender(const RenderInfo& rs)   =   0;
        /// <summary>
        /// 结束渲染通道
        /// </summary>
        /// <param name="rs">渲染参数</param>
        /// <returns>执行结果</returns>
        virtual FEResult    endRender(const RenderInfo& rs)     =   0;

        /// <summary>
        /// 绑定管线
        /// </summary>
        /// <param name="pl">管线对象</param>
        /// <returns>执行结果</returns>
        virtual FEResult    bindPipeline(Pipeline  pl)          =   0;
        /// <summary>
        /// 绑定描述符集
        /// </summary>
        /// <param name="dss">描述符集绑定参数</param>
        /// <returns>执行结果</returns>
        virtual FEResult    bindDescriptors(const DSetBind& dss)=   0;
        /// <summary>
        /// 批量绑定顶点缓冲
        /// </summary>
        /// <param name="first">起始绑定槽位</param>
        /// <param name="cnt">缓冲数量</param>
        /// <param name="vbos">顶点缓冲列表</param>
        /// <param name="offset">偏移数组</param>
        /// <returns>执行结果</returns>
        virtual FEResult    bindVBO(uint first,uint cnt,const VBOs& vbos,const uint64s& offset)      =   0;
        /// <summary>
        /// 绑定单个顶点缓冲
        /// </summary>
        /// <param name="first">起始绑定槽位</param>
        /// <param name="vbo">顶点缓冲</param>
        /// <param name="offset">偏移</param>
        /// <returns>执行结果</returns>
        virtual FEResult    bindVBO(uint first,const VBO&  vbo, uint64 offset)  =   0;
        /// <summary>
        /// 绑定索引缓冲
        /// </summary>
        /// <param name="ibo">索引缓冲</param>
        /// <param name="offset">偏移</param>
        /// <param name="typpe">索引类型</param>
        /// <returns>执行结果</returns>
        virtual FEResult    bindIBO(IBO ibo,uint64 offset,FEIndexType typpe)   =   0;

        /// <summary>
        /// virtual FEResult    pushPrimitive   (PrimitiveTopology pri) =   0;
        /// </summary>
        /// <summary>
        /// 推送一组绑定数据(不依赖描述符集对象):用于 push descriptor 集。
        /// 该 set 不分配描述符集,绑定数据由材质侧的 CPU 表提供
        /// </summary>
        /// <param name="pl">目标管线</param>
        /// <param name="set">描述符集编号</param>
        /// <param name="binding">绑定位置;0xFFFF 表示整个 set</param>
        /// <param name="binds">绑定数据列表</param>
        /// <returns>执行结果</returns>
        virtual FEResult    pushBindings    (FEPipeline* pl,uint16_t set,uint16_t binding,const Bindings& binds)    =   0;
        /// <summary>
        /// 推送纹理描述符
        /// </summary>
        /// <param name="pl">目标管线</param>
        /// <param name="set">描述符集编号</param>
        /// <param name="binding">绑定位置</param>
        /// <param name="ptr">纹理对象</param>
        /// <returns>执行结果</returns>
        virtual FEResult    pushTexture     (FEPipeline* pl,uint16_t set,uint16_t binding,TexPtr    ptr)    =   0;
        /// <summary>
        /// 推送描述符集
        /// </summary>
        /// <param name="pl">目标管线</param>
        /// <param name="set">描述符集编号</param>
        /// <param name="binding">绑定位置</param>
        /// <param name="ptr">描述符集对象</param>
        /// <returns>执行结果</returns>
        virtual FEResult    pushDescriptor  (FEPipeline* pl,uint16_t set,uint16_t binding,DSet      ptr)    =   0;
        /// <summary>
        /// 推送缓冲描述符
        /// </summary>
        /// <param name="pl">目标管线</param>
        /// <param name="set">描述符集编号</param>
        /// <param name="binding">绑定位置</param>
        /// <param name="ptr">缓冲对象</param>
        /// <returns>执行结果</returns>
        virtual FEResult    pushBuffer      (FEPipeline* pl,uint16_t set,uint16_t binding,BufferPtr ptr)    =   0;
        /// <summary>
        /// 推送常量数据
        /// </summary>
        /// <param name="pl">目标管线</param>
        /// <param name="shaderBits">着色器阶段位掩码</param>
        /// <param name="offset">常量偏移</param>
        /// <param name="size">数据大小</param>
        /// <param name="data">数据指针</param>
        /// <returns>执行结果</returns>
        virtual FEResult    pushConstants   (FEPipeline* pl,uint32_t shaderBits,uint32_t offset,uint32_t size,const void* data) =   0;

        /// <summary>
        /// 拷贝缓冲数据
        /// </summary>
        /// <param name="srcBuf">源缓冲</param>
        /// <param name="dstBuf">目标缓冲</param>
        /// <param name="length">拷贝长度</param>
        /// <param name="srcOff">源偏移</param>
        /// <param name="dstOff">目标偏移</param>
        /// <returns>执行结果</returns>
        virtual FEResult    copyBuffer(GPUBuffer srcBuf,GPUBuffer dstBuf,uint64 length,uint64 srcOff,uint64 dstOff) =   0;

        /// <summary>
        /// 按区间列表拷贝缓冲数据
        /// </summary>
        /// <param name="srcBuf">源缓冲</param>
        /// <param name="dstBuf">目标缓冲</param>
        /// <param name="ranges">拷贝区间列表</param>
        /// <returns>执行结果</returns>
        virtual FEResult    copyBuffer(GPUBuffer srcBuf,GPUBuffer dstBuf,const BufferCopys& ranges) =   0;
        /// <summary>
        /// 图像到图像拷贝(逐层/逐 mip): 内部完成布局切换,
        /// 源恢复 SHADER_READ_ONLY, 目标转为 SHADER_READ_ONLY。
        /// 默认实现返回失败, 不支持的后端(如 WebGPU)由调用方回退 CPU 路径
        /// </summary>
        /// <param name="src">源图像</param>
        /// <param name="dst">目标图像</param>
        /// <param name="regions">拷贝区域列表</param>
        /// <returns>执行结果</returns>
        virtual FEResult    copyImage(GImage src,GImage dst,const ImageCopys& regions)
        {
            UNUSED(src,dst,regions);
            return  FEResult::ER_FAILED;
        }
        /// <summary>
        /// 更新缓冲数据
        /// </summary>
        /// <param name="">目标缓冲</param>
        /// <param name="src">源数据指针</param>
        /// <param name="length">数据长度</param>
        /// <param name="dstOff">目标偏移</param>
        /// <returns>执行结果</returns>
        virtual FEResult    updateBuffer(GPUBuffer,const void* src,uint64 length,uint64 dstOff) =   0;

        /// <summary>
        /// 用 32-bit 常量填充 buffer 的一个区间（OIT 每帧清空 counter / headIndex 用）
        /// </summary>
        /// <param name="buf">目标缓冲</param>
        /// <param name="dstOff">目标偏移</param>
        /// <param name="size">填充字节数</param>
        /// <param name="value">填充值</param>
        /// <returns>执行结果</returns>
        virtual FEResult    fillBuffer(GPUBuffer buf, uint64 dstOff, uint64 size, uint32 value) =   0;
        /// <summary>
        /// 插入 pipeline barrier（OIT Geometry→Color 之间保证 SSBO 写入可见）
        /// </summary>
        /// <param name="srcStageMask">源阶段掩码</param>
        /// <param name="dstStageMask">目标阶段掩码</param>
        /// <param name="srcAccessMask">源访问掩码</param>
        /// <param name="dstAccessMask">目标访问掩码</param>
        /// <returns>执行结果</returns>
        virtual FEResult    pipelineBarrier(uint32 srcStageMask, uint32 dstStageMask,
                                             uint32 srcAccessMask, uint32 dstAccessMask) =   0;

        /// <summary>
        /// 开启一个 GPU 调试标签分组：Vulkan 走 VK_EXT_debug_utils，WebGPU 走 pushDebugGroup。
        /// 默认空实现，不支持调试标记的后端无需覆盖
        /// </summary>
        /// <param name="name">标签文本，通常包含帧号与 pass 名</param>
        /// <param name="color">标签颜色，仅 Vulkan 生效</param>
        /// <returns>后端不支持或标签非法时返回失败，默认实现始终返回成功</returns>
        virtual FEResult    beginDebugLabel(const char* name,const float4& color = float4(1,1,1,1))
        {
            (void)name;
            (void)color;
            return  FEResult::ER_SUCCESS;
        }
        /// <summary>
        /// 结束最近一次 beginDebugLabel 开启的调试标签分组。
        /// 默认空实现，不支持调试标记的后端无需覆盖
        /// </summary>
        /// <returns>后端不支持时返回失败，默认实现始终返回成功</returns>
        virtual FEResult    endDebugLabel()
        {
            return  FEResult::ER_SUCCESS;
        }
        /// <summary>
        /// 插入一个独立的调试标记（不形成分组）。
        /// 默认空实现，不支持调试标记的后端无需覆盖
        /// </summary>
        /// <param name="name">标记文本</param>
        /// <param name="color">标记颜色，仅 Vulkan 生效</param>
        /// <returns>后端不支持或标记非法时返回失败，默认实现始终返回成功</returns>
        virtual FEResult    insertDebugMarker(const char* name,const float4& color = float4(1,1,1,1))
        {
            (void)name;
            (void)color;
            return  FEResult::ER_SUCCESS;
        }

        /// <summary>
        /// 生成离屏渲染目标纹理的 mip 链(如 transmission 场景折射纹理:
        /// pass1 渲到 mip0 后,逐级 blit downsample 填满其余 mip,
        /// 供 shader 按 roughness 选 lod 采样,实现磨砂玻璃模糊折射)。
        /// 默认空实现:不支持的后端(WebGPU 暂不处理)直接返回成功。
        /// </summary>
        virtual FEResult    generateMips(GImgView /*view*/)
        {
            return  FEResult::ER_SUCCESS;
        }

        /// <summary>
        /// 绘制
        /// </summary>
        /// <param name="firstVertex">起始顶点索引</param>
        /// <param name="vertexCount">顶点数量</param>
        /// <param name="firstInstance">起始实例索引</param>
        /// <param name="instanceCount">实例数量</param>
        /// <returns>执行结果</returns>
        virtual FEResult    draw  (   uint32_t firstVertex
                                    , uint32_t vertexCount
                                    , uint32_t firstInstance
                                    , uint32_t instanceCount)   =   0;

        /// <summary>
        /// 带索引绘制
        /// </summary>
        /// <param name="firstIndex">起始索引</param>
        /// <param name="indexCount">索引数量</param>
        /// <param name="vertexOffset">顶点偏移</param>
        /// <param name="firstInstance">起始实例索引</param>
        /// <param name="instanceCount">实例数量</param>
        /// <returns>执行结果</returns>
        virtual FEResult    drawIndex  (  uint32_t firstIndex
                                        , uint32_t indexCount
                                        , int32_t  vertexOffset
                                        , uint32_t firstInstance
                                        , uint32_t instanceCount
                                        )   =   0;
        /// <summary>
        /// 非索引间接绘制
        /// </summary>
        /// <param name="buffer">间接绘制命令缓冲</param>
        /// <param name="offset">命令缓冲区偏移</param>
        /// <param name="cullCount">预剔除后的绘制条数</param>
        /// <param name="stride">单条命令步长</param>
        /// <returns>执行结果</returns>
        virtual FEResult    drawArrayIndirect(      ITO         buffer,
                                                    uint64      offset,
                                                    uint32_t    cullCount,
                                                    uint32_t    stride) =   0;
        /// <summary>
        /// 带索引间接绘制
        /// </summary>
        /// <param name="buffer">间接绘制命令缓冲</param>
        /// <param name="offset">命令缓冲区偏移</param>
        /// <param name="cullCount">预剔除后的绘制条数</param>
        /// <param name="stride">单条命令步长</param>
        /// <returns>执行结果</returns>
        virtual FEResult    drawIndexedIndirect(    ITO         buffer,
                                                    uint64      offset,
                                                    uint32_t    cullCount,
                                                    uint32_t    stride) =   0;
        /// <summary>
        /// 间接绘制,实际绘制条数由 GPU 缓冲区给出(vkCmdDrawIndirectCount):
        /// 从 countBuffer 的 countOffset 处读取条数,maxDrawCount 为上限,stride 为命令步长
        /// </summary>
        /// <param name="buffer">间接绘制命令缓冲</param>
        /// <param name="offset">命令缓冲区偏移</param>
        /// <param name="countBuffer">存放绘制条数的缓冲</param>
        /// <param name="countOffset">条数在 countBuffer 中的偏移</param>
        /// <param name="maxDrawCount">最大绘制条数</param>
        /// <param name="stride">单条命令步长</param>
        /// <returns>执行结果</returns>
        virtual FEResult    drawArrayIndirectCount( ITO         buffer,
                                                    uint64      offset,
                                                    ITO         countBuffer,
                                                    uint64      countOffset,
                                                    uint32_t    maxDrawCount,
                                                    uint32_t    stride) =   0;
        /// <summary>
        /// 带索引的间接绘制,条数同样由 GPU 缓冲区给出(vkCmdDrawIndexedIndirectCount)
        /// </summary>
        /// <param name="buffer">间接绘制命令缓冲</param>
        /// <param name="offset">命令缓冲区偏移</param>
        /// <param name="countBuffer">存放绘制条数的缓冲</param>
        /// <param name="countOffset">条数在 countBuffer 中的偏移</param>
        /// <param name="maxDrawCount">最大绘制条数</param>
        /// <param name="stride">单条命令步长</param>
        /// <returns>执行结果</returns>
        virtual FEResult    drawIndexedIndirectCount(   ITO         buffer,
                                                        uint64      offset,
                                                        ITO         countBuffer,
                                                        uint64      countOffset,
                                                        uint32_t    maxDrawCount,
                                                        uint32_t    stride) =   0;


        /// <summary>
        /// 设置图元拓扑
        /// </summary>
        /// <param name="pri">图元拓扑类型</param>
        /// <returns>执行结果</returns>
        virtual FEResult    setPrimitiveTopology(EPrimitive pri)    =   0;
        /// <summary>
        /// 派发计算任务
        /// </summary>
        /// <param name="x">线程组数量 X</param>
        /// <param name="y">线程组数量 Y</param>
        /// <param name="z">线程组数量 Z</param>
        /// <returns>执行结果</returns>
        virtual FEResult    dispatch(uint x,uint y,uint z) =   0;
        /// <summary>
        /// 结束录制命令
        /// </summary>
        /// <returns>执行结果</returns>
        virtual FEResult    end()   =   0;
        /// <summary>
        /// 提交到指定队列
        /// </summary>
        /// <param name="">目标队列</param>
        /// <returns>执行结果</returns>
        virtual FEResult    submit(Queue)=   0;
    };

    /// <summary>
    /// 命令缓冲智能指针别名
    /// </summary>
    using   CMDPtr  =   SharedPtr<FECmdBuffer>;
    /// <summary>
    /// 命令缓冲指针列表
    /// </summary>
    using   CMDPtrs =   std::vector<CMDPtr>;
}
