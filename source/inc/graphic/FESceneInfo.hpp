#pragma     once

#include    "FEFactoryRender.hpp"
#include    "../FEMessage.hpp"
#include    "../font/FEFont.hpp"
#include    "../node/FENode.hpp"

#include    <chrono>
#include    <vector>

namespace   FE
{
    /// <summary>
    /// 场景信息显示小界面(叠加层工厂,实现参照 FEProgressBar):
    ///   - 默认折叠只显示帧率,双击面板切换:完整显示(帧率/显卡/CPU/节点/锚点/相机位置
    ///     六行) / 折叠只显示帧率;
    ///   - 默认停靠在窗口右上角,窗口尺寸变化时自动重算位置保持右对齐;
    ///     每行一个 SDF 文本节点(无描边:SDF 描边带会覆盖字形 padding
    ///     矩形形成黑底);整体带背景框(默认黑灰半透明)+ 边框(默认黑色),
    ///     颜色/宽度/圆角可配置,复用 progress 管线绘制;
    ///   - 非停靠态支持鼠标拖动(命中面板矩形的按下/移动/抬起被本类消费,
    ///     其余消息原样透传给 viewer);
    ///   - 用法:
    ///       scene->initialize 已默认创建常驻实例,
    ///       通过 FEScene::infoPanel() 或 FEFactoryMgr::findObject(
    ///           FEConstUuid::SceneInfoId) 取回。
    /// </summary>
    class   FE_API  FESceneInfo : public FEFactoryRender
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        explicit    FESceneInfo(FEContext& ctx);
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual     ~FESceneInfo();
        /// <summary>
        /// GPU 名称(场景初始化时由 FEScene 传入渲染系统枚举结果)
        /// </summary>
        /// <param name="name">GPU 名称</param>
        void        setGpuName(const String& name);
        /// <summary>
        /// 显示/隐藏(隐藏时移除文本节点,也不消费鼠标消息)
        /// </summary>
        /// <param name="show">是否显示</param>
        void        setVisible(bool show);
        /// <summary>
        /// 面板是否可见
        /// </summary>
        /// <returns>当前可见状态</returns>
        bool        visible() const;
        /// <summary>
        /// 是否右侧停靠(默认 true):停靠时随窗口尺寸与折叠状态自动右对齐,不可拖动
        /// </summary>
        /// <param name="dock">true=停靠右侧,false=自由拖动</param>
        void        setDockRight(bool dock)           {   _dockRight  =   dock;   }
        bool        dockRight() const                 {   return  _dockRight;    }
        /// <summary>
        /// 折叠/展开完整信息(默认折叠只显示帧率)
        /// </summary>
        /// <param name="full">true=完整六行,false=只显示帧率</param>
        void        setFull(bool full)                {   _full   =   full;  }
        bool        full() const                      {   return  _full; }
        /// <summary>
        /// 设置面板左上角位置(像素,y 向下),调用后自动退出右侧停靠转为自由拖动
        /// </summary>
        /// <param name="pos">左上角位置</param>
        void        setPosition(const float2& pos)    {   _pos    =   pos;   _dockRight  =   false;  }
        /// <summary>
        /// 获取面板左上角位置
        /// </summary>
        const float2&   position() const              {   return  _pos;   }
        /// <summary>
        /// 当前文本布局矩形(x,y,w,h,像素);首次布局完成后有效
        /// </summary>
        const float4&   rect() const                  {   return  _rect;  }
        /// <summary>
        /// 面板文本字号(像素)
        /// </summary>
        /// <param name="size">字号</param>
        void        setTextSize(float size);
        /// <summary>
        /// 获取面板文本字号
        /// </summary>
        /// <returns>字号(像素)</returns>
        float       textSize() const;
        /// <summary>
        /// 背景框颜色(RGBA,默认黑灰半透明)
        /// </summary>
        /// <param name="color">背景颜色</param>
        void        setBackgroundColor(const float4& color);
        /// <summary>
        /// 获取背景框颜色
        /// </summary>
        /// <returns>背景颜色常量引用</returns>
        const   float4& backgroundColor() const;
        /// <summary>
        /// 边框颜色(RGBA,默认黑色;alpha=0 不画边框)
        /// </summary>
        /// <param name="color">边框颜色</param>
        void        setBorderColor(const float4& color);
        /// <summary>
        /// 获取边框颜色
        /// </summary>
        /// <returns>边框颜色常量引用</returns>
        const   float4& borderColor() const;
        /// <summary>
        /// 边框宽度(像素,默认 1)
        /// </summary>
        /// <param name="width">边框宽度</param>
        void        setBorderWidth(float width);
        /// <summary>
        /// 获取边框宽度
        /// </summary>
        /// <returns>边框宽度(像素)</returns>
        float       borderWidth() const;
        /// <summary>
        /// 背景框圆角半径(像素,默认 6)
        /// </summary>
        /// <param name="radius">圆角半径</param>
        void        setCornerRadius(float radius);
        /// <summary>
        /// 获取背景框圆角半径
        /// </summary>
        /// <returns>圆角半径(像素)</returns>
        float       cornerRadius() const;
        /// <summary>
        /// 处理鼠标按下/抬起/双击/移动:命中面板矩形则消费并返回 true,
        /// 未命中一律返回 false 交回场景继续分发
        /// </summary>
        /// <param name="msg">待处理的消息</param>
        /// <returns>是否已消费该消息</returns>
        bool        handleMessage(const FEMessage& msg);
        /// <summary>
        /// OIT 场景下由 FEScene 在合成趟之后调用:同一趟内先画背景框/边框,
        /// 再画文本节点,保证文本在背景之上(文本材质关闭了 OIT 变体,
        /// 不会被合成层压在背景下面)
        /// </summary>
        void        renderUi(CMDPtr cmd);
        /// <summary>
        /// OIT 场景下由 FEScene 调用:主趟跳过绘制,改由场景在 OIT 合成趟之后
        /// 单独回调 render(),避免背景框被透明合成层(点云/玻璃等)覆盖
        /// </summary>
        /// <param name="defer">true=暂缓到合成之后绘制</param>
        void        setDeferToUiPass(bool defer)    {   _deferToUiPass  =   defer;  }
        /// <summary>
        /// 是否暂缓到 UI 合成趟之后绘制
        /// </summary>
        /// <returns>是否暂缓</returns>
        bool        deferToUiPass() const           {   return  _deferToUiPass;    }
    public:
        /// <summary>
        /// 每帧更新文本内容
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        virtual void    update(CMDPtr cmd) override;
        /// <summary>
        /// 绘制面板背景与文本
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="pass">渲染通道信息</param>
        virtual void    render(CMDPtr cmd,const FERenderPassInfo& pass = FERenderPassInfo()) override;
    protected:
        /// <summary>
        /// 与 progress/shader.vert/.frag 中的 ProgressPush 布局一致
        /// (复用进度条管线绘制背景框,_progress 恒为 0)
        /// </summary>
        struct  PushData
        {
            /// <summary>
            /// NDC 矩形: x0,y0(上边),x1,y1(下边)
            /// </summary>
            float4  _rect;
            float4  _background;    ///< 背景颜色
            float4  _fill;          ///< 填充颜色
            float4  _border;        ///< 边框颜色
            float   _progress;      ///< 进度值(此处恒为 0)
            float   _borderWidth;   ///< 边框宽度
            float2  _size;          ///< 面板尺寸
            float   _radius;        ///< 圆角半径
        };
    protected:
        /// <summary>
        /// 优先加载系统中文字体(msyh.ttc/simhei.ttf)以支持中文标签,
        /// 失败回落 data/fonts/consola.ttf + 英文标签
        /// </summary>
        bool        ensureFont();
        /// <summary>
        /// 采样并生成当前应显示的文本行(完整 6 行 / 紧凑 1 行)
        /// </summary>
        std::vector<String>   buildLines();
        /// <summary>
        /// 按当前文本重建每行一个文本节点,并更新命中矩形 _rect
        /// </summary>
        void        rebuildText(CMDPtr cmd,uint2 size,const std::vector<String>& lines);
        /// <summary>
        /// 移除全部文本节点
        /// </summary>
        void        releaseText();
        /// <summary>
        /// 命中测试(鼠标像素点是否落在面板矩形内)
        /// </summary>
        bool        hitTest(const int2& mouse) const;
    protected:
        /// <summary>
        /// 面板左上角(像素,y 向下);停靠态下 x 每帧按窗口宽度与文本宽度重算
        /// </summary>
        float2      _pos            =   float2(16.0f,16.0f);
        /// <summary>
        /// 右侧停靠:距右边距 16px、距上边距 16px,窗口尺寸变化时保持贴右
        /// </summary>
        bool        _dockRight      =   true;
        float       _dockMargin     =   16.0f;
        bool        _cachedDockRight=   true;
        /// <summary>
        /// true=全部信息,false=只显示帧率(默认折叠,双击切换)
        /// </summary>
        bool        _full           =   false;
        bool        _visible        =   true;   ///< 面板是否可见
        /// <summary>
        /// 拖动状态与按下时鼠标相对面板左上角的偏移
        /// </summary>
        bool        _dragging       =   false;
        int2        _dragOffset     =   int2(0,0);
        /// <summary>
        /// 双击检测(窗口类未启用 CS_DBLCLKS,引擎不派发 MSG_LBUTTON_DBCLICK,
        /// 故在面板内按时间间隔与位移自行识别)
        /// </summary>
        std::chrono::steady_clock::time_point   _lastClickTime;
        int2                                    _lastClickPos   =   int2(-1000,-1000);
        /// <summary>
        /// 文本布局算出的命中矩形: x,y,w,h(像素,含边距)
        /// </summary>
        float4      _rect           =   float4(0.0f);
        float       _textSize       =   24.0f;  ///< 文本字号(像素)
        /// <summary>
        /// 背景框样式(默认黑灰半透明 + 黑色 1px 边框 + 6px 圆角)
        /// </summary>
        float4      _background     =   float4(0.08f,0.08f,0.10f,0.9f);
        float4      _borderColor    =   float4(0.0f,0.0f,0.0f,1.0f);
        float       _borderWidth    =   1.0f;
        float       _cornerRadius   =   6.0f;
        Font        _font           =   nullptr;    ///< 文本字体
        /// <summary>
        /// 当前字体含中文字形(决定标签用中文还是英文)
        /// </summary>
        bool        _hasCjk         =   false;
        Nodes       _lineNodes;         ///< 每行文本节点
        RFactorys   _textFactorys;      ///< 文本渲染工厂列表
        String      _gpuName;           ///< GPU 名称
        /// <summary>
        /// 上次构建的整段文本/布局状态,变更时才重建
        /// </summary>
        String      _cachedText;
        float2      _cachedPos      =   float2(-1.0f,-1.0f);
        bool        _cachedFull     =   true;
        uint2       _cachedSize     =   uint2(0);
        /// <summary>
        /// 数据采样节流:累计时间与上次采样时刻(秒)。
        /// 用 double:deltaTime 是 double,长时间运行下 float 累加会丢精度导致采样间隔漂移
        /// </summary>
        double      _elapsed        =   0.0;
        double      _lastSample     =   -1.0;
        /// <summary>
        /// 帧率统计窗口:窗口内累计帧数与累计帧时间。
        /// 单帧 deltaTime 抖动很大(垂直同步下一帧 16.7ms、掉一帧 33.3ms),
        /// 直接用它换算帧率会来回跳,改为窗口内平均:帧数/累计时间
        /// </summary>
        uint        _fpsFrames      =   0;
        double      _fpsSeconds     =   0.0;
        /// <summary>
        /// 最近一个统计窗口的平均帧率
        /// </summary>
        float       _fps            =   0.0f;
        /// <summary>
        /// OIT 场景下暂缓到合成趟之后绘制(由 FEScene 设置)
        /// </summary>
        bool        _deferToUiPass  =   false;
    };

    /// <summary>
    /// 场景信息面板智能指针别名
    /// </summary>
    using   SceneInfo   =   SharedPtr<FESceneInfo>;
}
