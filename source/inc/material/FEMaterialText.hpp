#pragma     once

#include    "../graphic/FEDevice.h"
#include    "../FELog.hpp"
#include    "../font/FEFont.hpp"
#include    "FEMaterial.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEMaterialText,"{8B4C1D2E-6A97-4E35-8F10-3C7D5B92A6E4}");
    /// <summary>
    /// 距离场文本材质:SDF 文本管线(text/*),
    /// 图集通过 combined image sampler 绑定到 SB_Material(4),
    /// 视口像素尺寸经 push constant 传入,顶点着色器据此完成像素->NDC 变换。
    /// 两种绘制模式(setBillboard 切换,经 push constant _sdf.z 传给顶点着色器):
    ///   屏幕叠加(默认):关闭深度测试与背面剔除,文本作为屏幕叠加层始终最前;
    ///   三维布告板:节点平移为世界锚点,文本始终面向相机且屏幕像素尺寸恒定,
    ///   开启深度测试(不写深度),可被场景几何遮挡。
    /// 均开启 alpha 混合。
    /// </summary>
    class   FE_API  FEMaterialText:public FEMaterial
    {
    public:
        IMPLEMENT_CLASS_REFLECT_MINI(FEMaterialText)
    public:

        /// <summary>
        /// push constant 布局,须与 text/shader.vert/.frag(及 .wgls)中的 TextPush 一致
        /// </summary>
        struct  TextData
        {
            /// <summary>
            /// xy = 视口像素尺寸, zw = 1/视口尺寸
            /// </summary>
            float4  _screen =   float4(1280.0f,720.0f,1.0f / 1280.0f,1.0f / 720.0f);
            /// <summary>
            /// x = 每个烘焙像素对应的 SDF 编码增量 = 1/(2*spread),
            /// 片元着色器据此换算恒定的抗锯齿宽度(须与字体实际 spread 一致)
            /// y = 渲染模式(0=SDF,1=位图)
            /// z = 绘制模式(0=屏幕叠加,1=三维布告板)
            /// </summary>
            float4  _sdf    =   float4(1.0f / 16.0f,0.0f,0.0f,0.0f);
            /// <summary>
            /// x = 描边宽度(屏幕像素,0=无描边); yzw = 描边颜色 RGB(归一化 0~1)
            /// </summary>
            float4  _stroke =   float4(0.0f,0.0f,0.0f,1.0f);
        };
    public:
        /// <summary>
        /// 以渲染上下文构造文本材质并完成管线初始化
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEMaterialText(FEContext& ctx)
            :FEMaterial(ctx)
        {
            /// 文本不剔除:字形轮廓正反面都会出现。
            /// 先声明材质渲染状态再创建管线,由基类统一下发剔除模式
            _renderState._cullMode  =   0;
            setup("text");
            autoAttach();
            /// 显式绑定相机 UBO:text 着色器的相机块经反射得到的块名为
            /// "CameraBlock" 而非 "_camera",autoAttach 的名称匹配覆盖不到,
            /// 缺少此绑定会导致布告板模式取不到相机 VP 矩阵(同 v3c4 的教训)
            auto    cameraUBO   =   ctx.device().queryCache(FEConstUuid::CameraUBOId);
            bind(0,SB_Camera,   {cameraUBO});

            if (_texture != nullptr)
                bindTexture(0,SB_Material,_texture);

            update();
        }

        /// <summary>
        /// 拷贝构造:复制字体/图集、描边与 push constant 状态
        /// </summary>
        /// <param name="other">源材质</param>
        FEMaterialText(const FEMaterialText& other)
            :FEMaterial(other)
        {
            _font           =   other._font;
            _texture        =   other._texture;
            _strokeWidth    =   other._strokeWidth;
            _strokeColor    =   other._strokeColor;
            _screenOverride =   other._screenOverride;
            _data           =   other._data;
            if (_texture != nullptr)
            {
                bindTexture(0,SB_Material,_texture);
                update();
            }
        }
        /// <summary>
        /// 析构:退订字体图集通知并释放字体引用
        /// </summary>
        virtual ~FEMaterialText()
        {
            /// 先退订字体图集的重建通知,再释放引用
            unwatchTexture(_texture.get());
            /// 成员析构发生在本体之后,先持锁释放字体图集引用
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            _texture    =   nullptr;
            _font       =   nullptr;
        }
        /// <summary>
        /// 设置字体(内部完成 SDF 图集绑定与上传)
        /// </summary>
        /// <param name="font">字体对象</param>
        inline  void    setFont(Font font)
        {
            TexPtr  old     =   _texture;
            _font      =   font;
            /// 取出图集引用(非 const 局部,以取得可用的裸指针)
            _texture   =   (_font != nullptr) ? _font->texture() : nullptr;
            /// 字体/图集变化时退订旧图集
            if (old.get() != _texture.get())
                unwatchTexture(old.get());
            /// 渲染模式:SDF 由 spread 推算编码梯度;位图直接用覆盖率
            const   bool    bitmap  =   (_font != nullptr) && _font->isBitmap();
            _data._sdf.x =  (bitmap) ? 0.0f
                          : ((_font != nullptr) ? 0.5f / (real)_font->sdfSpread() : 1.0f / 16.0f);
            /// .y = 渲染模式标志(0=SDF,1=位图)
            _data._sdf.y =  bitmap ? 1.0f : 0.0f;
            if (_texture != nullptr)
            {
                bindTexture(0,SB_Material,_texture);
                update();
            }
        }
        /// <summary>
        /// 获取字体
        /// </summary>
        inline  const   Font&   font() const
        {
            return  _font;
        }
        /// <summary>
        /// 设置绘制模式:false=屏幕叠加层(默认),true=三维布告板。
        /// 布告板模式下节点平移为世界锚点,文本面向相机且屏幕像素尺寸恒定,
        /// 可被场景几何深度遮挡;网格须以锚点为原点构建(createTextMesh origin 传 (0,0)
        /// 或按期望的对齐方式预偏移)。
        /// </summary>
        /// <param name="b">true=三维布告板,false=屏幕叠加层</param>
        inline  void    setBillboard(bool b)
        {
            _data._sdf.z    =   b ? 1.0f : 0.0f;
        }
        /// <summary>
        /// 当前是否为三维布告板模式
        /// </summary>
        inline  bool    isBillboard() const
        {
            return  _data._sdf.z > 0.5f;
        }
        /// <summary>
        /// 覆盖屏幕像素尺寸(0 表示恢复为取窗口尺寸)。
        /// 离屏/无头渲染时窗口尺寸不可用(ctx.windowsWidth 返回极大值),
        /// 屏幕叠加模式必须显式传入渲染目标尺寸,否则像素->NDC 变换会按
        /// 1280x720 的兜底值计算,文本位置与字号全部错位。
        /// </summary>
        /// <param name="w">渲染目标像素宽度</param>
        /// <param name="h">渲染目标像素高度</param>
        inline  void    setScreenSize(uint32 w,uint32 h)
        {
            _screenOverride =   uint2(w,h);
        }
        /// <summary>
        /// 清除屏幕尺寸覆盖,恢复使用窗口尺寸
        /// </summary>
        inline  void    clearScreenSize()
        {
            _screenOverride =   uint2(0);
        }
        /// <summary>
        /// 设置描边宽度(屏幕像素)。
        /// 0 表示无描边(默认),此时渲染与未开启描边完全一致。
        /// 描边位于字形轮廓外侧,宽度在屏幕空间恒定(缩放/布告板下粗细不变)。
        /// 仅 SDF 模式生效;位图模式(hinting 灰度)下描边为 no-op。
        /// </summary>
        /// <param name="widthPx">描边宽度(屏幕像素),<=0 表示无描边</param>
        inline  void    setStrokeWidth(float widthPx)
        {
            _strokeWidth    =   widthPx > 0.0f ? widthPx : 0.0f;
            _data._stroke.x =   _strokeWidth;
        }
        /// <summary>
        /// 当前描边宽度(屏幕像素)
        /// </summary>
        inline  float   strokeWidth() const
        {
            return  _strokeWidth;
        }
        /// <summary>
        /// 设置描边颜色(RGB,alpha 复用节点颜色的 alpha)。
        /// </summary>
        /// <param name="color">描边颜色</param>
        inline  void    setStrokeColor(const Rgba8& color)
        {
            _strokeColor    =   color;
            const   auto&   v   =   color.value();
            _data._stroke.y =   (float)v.x / 255.0f;
            _data._stroke.z =   (float)v.y / 255.0f;
            _data._stroke.w =   (float)v.z / 255.0f;
        }
        /// <summary>
        /// 当前描边颜色
        /// </summary>
        inline  Rgba8   strokeColor() const
        {
            return  _strokeColor;
        }
        /// <summary>
        /// text 管线开启了 alpha 混合(enableColorBlend=1),属于透明材质。
        /// 必须返回 true,否则工厂的不透明/透明两遍分组与渲染层排序会把文本
        /// 当作不透明物体先画,被后续不透明几何整体覆盖(commit 18c5b40 引入
        /// isTransparent 排序后暴露的问题)。
        /// </summary>
        virtual bool        isTransparent() const override
        {
            return  true;
        }
        /// <summary>
        /// 着色器程序名:pass shader 路径为 text/shader.&lt;pass&gt;.frag.spv
        /// </summary>
        String  shaderProgram() const override
        {
            return  "text";
        }
        /// <summary>
        /// 显式关闭 OIT 的文本不参与收集趟
        /// </summary>
        bool    supportsPass(const String& pass) const override
        {
            /// 文本不参与选中描边:没有 text/shader.selection.frag
            if (pass == "selection")
                return  false;
            return  pass != "oit" || !_skipOit;
        }
        /// <summary>
        /// 关闭本材质的 OIT 变体:几何(LIST)趟不再把它写入透明层,
        /// 由使用方在需要的位置(如叠加 UI 趟)显式绘制
        /// </summary>
        /// <param name="skip">true 表示跳过 OIT 变体</param>
        inline  void        setSkipOit(bool skip)
        {
            _skipOit    =   skip;
        }
        /// <summary>
        /// 当前是否跳过 OIT 变体
        /// </summary>
        /// <returns>true 表示几何趟不写入透明层</returns>
        inline  bool        skipOit() const
        {
            return  _skipOit;
        }
        /// <summary>
        /// push constant 字节数(TextData 大小)
        /// </summary>
        /// <returns>push constant 字节数</returns>
        virtual uint    pushConstantSize() const override
        {
            return  (uint)sizeof(TextData);
        }
        /// <summary>
        /// 返回文本 push constant 数据指针
        /// </summary>
        /// <returns>TextData 数据地址</returns>
        virtual PCVOID  pushConstantData() const override
        {
            return  (PCVOID)&_data;
        }
        /// <summary>
        /// 应用动态设置:按当前视口尺寸刷新 push constant,
        /// 并按绘制模式切换深度测试与剔除
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="pri">当前绘制的图元类型</param>
        virtual void    appDynamicState(CMDPtr cmd,EPrimitive pri) override
        {
            /// 屏幕像素尺寸用于顶点着色器的像素->NDC 变换(优先使用显式覆盖值)
            uint32  w   =   _screenOverride.x != 0 ? _screenOverride.x : _ctx.windowsWidth();
            uint32  h   =   _screenOverride.y != 0 ? _screenOverride.y : _ctx.windowsHeight();
            if (w == 0 || h == 0 || w > 100000 || h > 100000)
            {
                w   =   1280;
                h   =   720;
            }
            _data._screen   =   float4((real)w,(real)h,1.0f / (real)w,1.0f / (real)h);

            FEMaterial::appDynamicState(cmd,pri);

            /// 文本深度按模式区分(剔除模式已由 _renderState 声明):
            ///   屏幕叠加:关闭深度测试(同时避免深度写入),始终绘制在最前
            ///   三维布告板:开启深度测试(管线侧已关闭写入),可被场景几何遮挡
            cmd->setDepthTest(isBillboard());
        }
    protected:
        /// <summary>
        /// 字体对象(图集来源)
        /// </summary>
        Font        _font      =   nullptr;
        /// <summary>
        /// SDF 图集(与 _font 同步,单独持有便于绑定描述符)
        /// </summary>
        TexPtr      _texture   =   nullptr;
        /// <summary>
        /// 描边宽度(屏幕像素),0=无描边;与 _data._stroke.x 同步
        /// </summary>
        float       _strokeWidth  =   0.0f;
        /// <summary>
        /// 描边颜色;与 _data._stroke.yzw 同步
        /// </summary>
        Rgba8       _strokeColor  =   Rgba8(0,0,0,255);
        /// <summary>
        /// 屏幕尺寸覆盖(0,0=使用窗口尺寸),离屏渲染由使用方设置
        /// </summary>
        uint2       _screenOverride =   uint2(0);
        /// <summary>
        /// push constant 缓存(视口尺寸/SDF/描边)
        /// </summary>
        mutable TextData    _data;
        /// <summary>
        /// 跳过 OIT 变体(几何趟不写透明层),由使用方显式绘制
        /// </summary>
        bool        _skipOit                =   false;
    };
}
