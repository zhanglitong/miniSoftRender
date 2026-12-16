#pragma     once

#include    "../FEObject.h"
#include    "FECmdBuffer.h"
#include    "FEGraphicEnums.h"
#include    "FETexture.h"
#include    "FEGImage.h"
#include    "FEGPUBuffer.h"
#include    "FEPipeline.h"
#include    "FEDSet.h"

namespace   FE
{
    class   FEScene;

    /// <summary>
    /// 选中描边:场景级 feature,负责描边遮罩趟与全屏边缘合成。
    ///
    /// 资源:
    ///   - 遮罩颜色纹理(单采样,与交换链同格式):遮罩趟颜色附件 + 合成趟采样源
    ///   - 遮罩深度目标(单采样,FMT_D32_S8_UNORM):只服务遮罩趟的遮挡测试
    ///   - 合成管线/描述符集/参数 UBO:outline 全屏三角形
    ///
    /// 趟:
    ///   - recordMask:只录制遮罩绘制,由渲染图作为图内 pass 在 Scene 之后调用
    ///   - recordComposite:只录制合成绘制,写回主颜色目标(不负责 begin/endRender)
    ///   - renderMask/composite:OIT、transmission 旧路径使用,自带 begin/endRender
    /// </summary>
    class   FE_API  FESelectionOutline   :public FEObject
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="scene">所属场景,提供设备/查看器/趟描述</param>
        explicit FESelectionOutline(FEScene& scene);
        /// <summary>
        /// 析构函数:GPU 资源由 destroy 显式释放(设备销毁前调用),这里不重复释放
        /// </summary>
        virtual ~FESelectionOutline()   =   default;

        /// <summary>
        /// 重建描边遮罩颜色/深度目标(resize 时调用,与窗口同尺寸,单采样)
        /// </summary>
        /// <param name="width">宽度</param>
        /// <param name="height">高度</param>
        void    resize(uint width,uint height);
        /// <summary>
        /// 创建描边合成管线、描述符集与参数 UBO(loadPipelines 之后调用)
        /// </summary>
        void    createComposite();
        /// <summary>
        /// 释放全部 GPU 资源(必须在设备销毁前调用,可重复调用)
        /// </summary>
        void    destroy();

        /// <summary>
        /// 遮罩颜色/深度目标是否可用
        /// </summary>
        /// <returns>true 表示两趟描边可以执行</returns>
        bool    hasTargets() const
        {
            return  _colorView != nullptr && _depthView != nullptr;
        }
        /// <summary>
        /// 遮罩颜色附件视图
        /// </summary>
        /// <returns>颜色附件;未创建时为空</returns>
        GImgView    colorView() const   {   return  _colorView;     }
        /// <summary>
        /// 遮罩深度附件视图
        /// </summary>
        /// <returns>深度附件;未创建时为空</returns>
        GImgView    depthView() const   {   return  _depthView;     }
        /// <summary>
        /// 节点树中是否存在选中节点(无选中时跳过描边两趟)。
        /// 结果带缓存:首次或选中状态变化后扫描一次全树,
        /// 避免大场景(几十万节点)每帧递归扫描造成的 CPU 开销
        /// </summary>
        /// <returns>true 表示至少有一个选中节点</returns>
        bool    anySelected() const;
        /// <summary>
        /// 失效选中状态缓存:选中标记(FLAG_SELECTED)变化后调用,
        /// 下一次 anySelected 会重新扫描节点树
        /// </summary>
        void    invalidateSelection() const
        {
            _selectionDirty =   true;
        }

        /// <summary>
        /// 只录制遮罩绘制,不负责 begin/endRender(RDG 图内 pass 使用)
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        void    recordMask(CMDPtr cmd);
        /// <summary>
        /// 只录制合成绘制,不负责 begin/endRender(RDG 图内 pass 使用)
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="info">RDG 编译期构造的合成趟渲染目标信息</param>
        void    recordComposite(CMDPtr cmd,const FECmdBuffer::RenderInfo& info);
        /// <summary>
        /// 遮罩趟:自动 begin/endRender 并录制选中对象(旧路径,OIT/transmission 使用)
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <returns>true 表示遮罩已绘制,可继续合成</returns>
        bool    renderMask(CMDPtr cmd);
        /// <summary>
        /// 合成趟:自动 begin/endRender,把描边色写回当前帧颜色目标
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="rsInfo">主趟渲染目标信息(含 MSAA/解析目标)</param>
        void    composite(CMDPtr cmd,const FECmdBuffer::RenderInfo& info);

        /// <summary>
        /// 设置描边颜色(线性空间 RGBA,alpha 同时控制描边强度)
        /// </summary>
        /// <param name="color">描边颜色</param>
        void    setColor(const float4& color)   {   _color  =   color;  }
        /// <summary>
        /// 当前描边颜色
        /// </summary>
        /// <returns>描边颜色常量引用</returns>
        const   float4& color() const           {   return  _color;     }
        /// <summary>
        /// 设置描边宽度(像素,钳制在 1~8;默认 2)。
        /// 宽度以整数像素半径在合成着色器里做邻域膨胀
        /// </summary>
        /// <param name="width">像素宽度</param>
        void    setWidth(float width);
        /// <summary>
        /// 当前描边宽度(像素)
        /// </summary>
        /// <returns>像素宽度</returns>
        float   width() const                   {   return  _width;     }

    private:
        /// <summary>
        /// 绑定合成用的遮罩纹理与参数 UBO(遮罩重建后需重绑)
        /// </summary>
        void    bindResources();

    private:
        FEScene*    _scene      =   nullptr;    ///< 所属场景
        TexPtr      _maskTex    =   nullptr;    ///< 遮罩纹理(颜色附件 + 采样源)
        GImgView    _sampleView =   nullptr;    ///< 合成趟采样视图
        GImgView    _colorView  =   nullptr;    ///< 遮罩趟颜色附件视图
        GImage      _depth      =   nullptr;    ///< 遮罩趟深度目标
        GImgView    _depthView  =   nullptr;    ///< 遮罩趟深度附件视图
        Pipeline    _pipeline   =   nullptr;    ///< 描边合成管线
        DSets       _dsets;                     ///< 描边合成描述符集
        UBO         _ubo        =   nullptr;    ///< 描边参数 UBO
        uint2       _size       =   uint2(0,0); ///< 遮罩/合成目标尺寸
        float4      _color      =   float4(1.0f,0.85f,0.0f,1.0f);  ///< 描边颜色
        float       _width      =   2.0f;       ///< 描边像素宽度
        mutable bool    _anySelected    =   false;  ///< 缓存的选中状态(anySelected 的结果)
        mutable bool    _selectionDirty =   true;   ///< 缓存是否失效,true 表示需要重新扫描
    };
}
