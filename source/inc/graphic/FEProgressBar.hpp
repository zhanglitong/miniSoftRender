#pragma     once

#include    "FEFactoryRender.hpp"
#include    "../FEProgress.hpp"
#include    "../font/FEFont.hpp"
#include    "../node/FENode.hpp"

namespace   FE
{
    /// <summary>
    /// 不依赖 ImGui 的屏幕进度条(叠加层工厂):
    ///   - 背景/填充/边框由 progress 管线(全屏矩形 + push constant)绘制,
    ///     百分比文本复用 SDF 文本材质,窗口与离屏场景都可用;
    ///   - 归属 Overlay 层并在工厂排序中最后绘制,关闭深度测试,不参与剔除;
    ///   - 用法:
    ///       auto bar = new FEProgressBar(ctx);
    ///       scene->factoryMgr().addObject(bar);
    ///       bar->bindProgress(task.get());   // 或每帧 bar->setProgress(v)
    /// 注意:进度源须在工作线程或分帧任务中推进;同步阻塞的加载期间帧循环
    ///       不运行,进度条只会从 0 直接跳到 1。
    /// </summary>
    class   FE_API  FEProgressBar : public FEFactoryRender
    {
    public:
        /// <summary>
        /// 外观参数(默认:屏幕底部居中、60% 屏宽、10px 高、绿色填充)
        /// </summary>
        struct  Style
        {
            /// <summary>
            /// 背景色(RGBA)
            /// </summary>
            float4  _background     =   float4(0.1f,0.1f,0.1f,0.80f);
            /// <summary>
            /// 填充色(RGBA)
            /// </summary>
            float4  _fill           =   float4(0.20f,0.85f,0.35f,1.00f);
            /// <summary>
            /// 边框色(RGBA,alpha=0 表示不画边框)
            /// </summary>
            float4  _border         =   float4(1.0f,1.0f,1.0f,0.35f);
            /// <summary>
            /// 边框宽度(像素)
            /// </summary>
            float   _borderWidth    =   2.0f;
            /// <summary>
            /// 进度条宽度占屏幕宽度的比例
            /// </summary>
            float   _widthScale     =   0.6f;
            /// <summary>
            /// 进度条高度(像素)
            /// </summary>
            float   _height         =   16.0f;
            /// <summary>
            /// 距屏幕底部的边距(像素)
            /// </summary>
            float   _bottomMargin   =   32.0f;
            /// <summary>
            /// 是否在进度条上方显示百分比文本
            /// </summary>
            bool    _showText       =   true;
            /// <summary>
            /// 百分比文本字号(像素)
            /// </summary>
            float   _textSize       =   16.0f;
            /// <summary>
            /// 文本与进度条上沿的间距(像素)
            /// </summary>
            float   _textGap        =   6.0f;
            /// <summary>
            /// 文本颜色
            /// </summary>
            Rgba8   _textColor      =   Rgba8(255,255,255,255);
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        explicit    FEProgressBar(FEContext& ctx);
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual     ~FEProgressBar();
        /// <summary>
        /// 设置进度(自动钳制到 0~1)
        /// </summary>
        /// <param name="val">进度值</param>
        void        setProgress(real val);
        /// <summary>
        /// 当前进度
        /// </summary>
        /// <returns>进度值(0~1)</returns>
        real        progress() const;
        /// <summary>
        /// 绑定进度源:每帧轮询 source->progress()。绑定期间引用计数持有进度源,
        /// 其生命周期不短于进度条。传入 nullptr 取消绑定(保留当前进度值)
        /// </summary>
        /// <param name="source">进度源</param>
        void        bindProgress(const Progress& source);
        /// <summary>
        /// 修改外观参数(下一帧生效)
        /// </summary>
        /// <param name="style">新的外观参数</param>
        void        setStyle(const Style& style);
        /// <summary>
        /// 获取当前外观参数
        /// </summary>
        /// <returns>外观参数常量引用</returns>
        const   Style&  style() const;
        /// <summary>
        /// 显示/隐藏(隐藏时不绘制,也不重建文本)
        /// </summary>
        /// <param name="show">是否显示</param>
        void        setVisible(bool show);
        /// <summary>
        /// 是否可见
        /// </summary>
        /// <returns>当前可见状态</returns>
        bool        visible() const;
        /// <summary>
        /// 指定字体;不设置时首次绘制自动加载 data/fonts/consola.ttf
        /// </summary>
        /// <param name="font">字体对象</param>
        void        setFont(Font font);
        /// <summary>
        /// 获取当前字体
        /// </summary>
        /// <returns>字体常量引用</returns>
        const   Font&   font() const;
    public:
        /// <summary>
        /// 每帧更新进度(覆写基类)
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        virtual void    update(CMDPtr cmd) override;
        /// <summary>
        /// 绘制进度条(覆写基类)
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="pass">渲染通道信息</param>
        virtual void    render(CMDPtr cmd,const FERenderPassInfo& pass = FERenderPassInfo()) override;
    protected:
        /// <summary>
        /// 与 progress/shader.vert/.frag 中的 ProgressPush 布局一致
        /// </summary>
        struct  PushData
        {
            /// <summary>
            /// NDC 矩形: x0,y0(上边),x1,y1(下边)
            /// </summary>
            float4  _rect;
            float4  _background;
            float4  _fill;
            float4  _border;
            /// <summary>
            /// 0~1(必须用 float:GPU push constant 按 4 字节布局读取)
            /// </summary>
            float   _progress;
            /// <summary>
            /// 边框宽度(像素)
            /// </summary>
            float   _borderWidth;
            /// <summary>
            /// 矩形像素尺寸
            /// </summary>
            float2  _size;
            /// <summary>
            /// 圆角半径(像素);0=自动取高度一半(胶囊形)
            /// </summary>
            float   _radius     =   0.0f;
        };
    protected:
        /// <summary>
        /// 确保字体已加载
        /// </summary>
        /// <returns>字体是否可用</returns>
        bool        ensureFont();
        /// <summary>
        /// 计算进度条像素矩形: x,y,w,h
        /// </summary>
        float4      pixelRect(uint2 size) const;
        /// <summary>
        /// 按当前进度重建百分比文本节点(松开旧工厂引用)
        /// </summary>
        void        rebuildText(CMDPtr cmd,uint2 size,const float4& rect);
        /// <summary>
        /// 移除百分比文本节点
        /// </summary>
        void        releaseText();
    protected:
        Style       _style;                             ///< 外观参数
        real        _progress       =   0.0f;           ///< 当前进度
        /// <summary>
        /// 进度源(强引用:绑定期间不会被释放,解绑/销毁时自动 decRef)
        /// </summary>
        Progress    _source;
        bool        _visible        =   true;           ///< 是否可见
        Font        _font           =   nullptr;        ///< 文本字体
        Node        _textNode       =   nullptr;        ///< 百分比文本节点
        RFactorys   _textFactorys;                      ///< 文本渲染工厂列表
        /// <summary>
        /// 已构建文本对应的百分比 / 矩形 / 视口尺寸(变更时才重建)
        /// </summary>
        int         _textPercent    =   -1;
        float4      _textRect       =   float4(0.0f);
        uint2       _textSize       =   uint2(0);
    };

    /// <summary>
    /// 进度条智能指针别名
    /// </summary>
    using   PrgBar  =   SharedPtr<FEProgressBar>;
}
