#pragma     once
#include    <functional>
#include    <map>
#include    <vector>
#include    <utility>
#include    "FEMathUtil.hpp"
#include    "FEFlags.hpp"
#include    "FEKeyCode.hpp"

namespace   FE
{
    class   FEViewer;
    /// <summary>
    /// 趟描述与材质解析器(定义见 graphic/FEPassMaterialResolver.h)
    /// </summary>
    struct  FEPassDesc;
    class   FEPassMaterialResolver;
    /// 趟级描述符绑定(定义见 graphic/FEPassBindings.h):
    /// 这里只持指针,避免消息头依赖描述符/池等重类型
    class   FEPassBindings;
    /// <summary>
    /// 消息类型:窗口生命周期、鼠标键盘触摸输入与帧循环事件的统一编号,
    /// MsgNotify 与 FEMessageBus 均按此类型分发
    /// </summary>
    enum    MessageId : uint32_t
    {
        /// <summary>
        /// 窗口/视图创建
        /// </summary>
        MSG_CREATE          ,
        /// <summary>
        /// 收到关闭请求(用户点击关闭按钮)
        /// </summary>
        MSG_CLOSE           ,
        /// <summary>
        /// 窗口/视图销毁
        /// </summary>
        MSG_DESTROY         ,
        /// <summary>
        /// 窗口尺寸改变完成
        /// </summary>
        MSG_RESIZE          ,
        /// <summary>
        /// 开始拖动改变窗口尺寸
        /// </summary>
        MSG_RESIZE_START    ,
        /// <summary>
        /// 结束拖动改变窗口尺寸
        /// </summary>
        MSG_RESIZE_END      ,
        /// <summary>
        /// 鼠标左键按下
        /// </summary>
        MSG_LBUTTON_DOWN    ,
        /// <summary>
        /// 鼠标左键抬起
        /// </summary>
        MSG_LBUTTON_UP      ,
        /// <summary>
        /// 鼠标左键双击
        /// </summary>
        MSG_LBUTTON_DBCLICK ,
        /// <summary>
        /// 鼠标右键按下
        /// </summary>
        MSG_RBUTTON_DOWN    ,
        /// <summary>
        /// 鼠标右键抬起
        /// </summary>
        MSG_RBUTTON_UP      ,
        /// <summary>
        /// 鼠标右键双击
        /// </summary>
        MSG_RBUTTON_DBCLICK ,
        /// <summary>
        /// 鼠标中键按下
        /// </summary>
        MSG_MBUTTON_DOWN    ,
        /// <summary>
        /// 鼠标中键抬起
        /// </summary>
        MSG_MBUTTON_UP      ,
        /// <summary>
        /// 鼠标中键双击
        /// </summary>
        MSG_MBUTTON_DBCLICK ,
        /// <summary>
        /// 鼠标移动
        /// </summary>
        MSG_MOUSE_MOVE      ,
        /// <summary>
        /// 鼠标滚轮滚动
        /// </summary>
        MSG_MOUSE_WHEEL     ,
        /// <summary>
        /// 键盘按键按下
        /// </summary>
        MSG_KEYDOWN         ,
        /// <summary>
        /// 键盘按键抬起
        /// </summary>
        MSG_KEYUP           ,
        /// <summary>
        /// 字符输入(文本)
        /// </summary>
        MSG_CHAR            ,
        /// <summary>
        /// 触摸按下
        /// </summary>
        MSG_TOUCH_DOWN      ,
        /// <summary>
        /// 触摸抬起
        /// </summary>
        MSG_TOUCH_UP        ,
        /// <summary>
        /// 触摸移动
        /// </summary>
        MSG_TOUCH_MOVE      ,
        /// <summary>
        /// 触控板事件
        /// </summary>
        MSG_TOUCHPAD        ,
        /// <summary>
        /// 触控板按下
        /// </summary>
        MSG_TOUCHPAD_DOWN   ,
        /// <summary>
        /// 触控板抬起
        /// </summary>
        MSG_TOUCHPAD_UP     ,
        /// <summary>
        /// 自定义任务消息
        /// </summary>
        MSG_TASK            ,

        /// <summary>
        /// 每帧逻辑更新
        /// </summary>
        MSG_UPDATE          ,
        /// <summary>
        /// 每帧渲染
        /// </summary>
        MSG_RENDER          ,
        /// <summary>
        /// 消息类型数量上限(哨兵值)
        /// </summary>
        MSG_MAX             ,
    };
    /// <summary>
    /// 视图用途位:标识 viewer 参与的渲染阶段,可按位组合成 USAGE_Classic 等常用集合
    /// </summary>
    enum   ViewerUsage
    {
        /// <summary>
        /// 背景层,最先绘制
        /// </summary>
        USAGE_Background =   (1<<0),
        /// <summary>
        /// 阴影贴图阶段
        /// </summary>
        USAGE_Shadow     =   (USAGE_Background)<<1,
        /// <summary>
        /// 水面
        /// </summary>
        USAGE_Water      =   (USAGE_Shadow)<< 1,
        /// <summary>
        /// bloom
        /// </summary>
        USAGE_Bloom      =   (USAGE_Water)<< 1,
        /// <summary>
        /// 延迟渲染图层
        /// </summary>
        USAGE_Defferd    =   (USAGE_Bloom <<1),
        /// <summary>
        /// 场景层
        /// </summary>
        USAGE_Scene      =   (USAGE_Defferd<<1),
        /// <summary>
        /// 贴画流程，在场景完成之后
        /// </summary>
        USAGE_Decal      =   (USAGE_Scene<<1),
        /// <summary>
        /// GUI
        /// </summary>
        USAGE_GUI        =   (USAGE_Decal << 1),
        /// <summary>
        /// 最上层
        /// </summary>
        USAGE_Overlay    =   (USAGE_GUI <<1),

        /// <summary>
        /// 经典组合:背景 + 场景 + 叠加 + GUI
        /// </summary>
        USAGE_Classic   =   USAGE_Background | USAGE_Scene | USAGE_Overlay | USAGE_GUI,
    };

    using   ViewerUsages =  FEFlags<ViewerUsage, uint32_t>;

    /// <summary>
    /// 消息基类:只携带消息类型与所属 viewer,具体数据由 TFEMessage 派生的子类补充
    /// </summary>
    class   FEMessage
    {
    protected:
        /// <summary>
        /// 记录当前viewer,消息先到viewer,再向下分发
        /// </summary>
        FEViewer*   _viewer     =   nullptr;
    public:
        /// <summary>
        /// 虚析构,保证派生消息正确释放
        /// </summary>
        virtual ~FEMessage()
        {}
        /// <summary>
        /// 获取消息类型
        /// </summary>
        /// <returns>该消息对应的 MessageId</returns>
        virtual MessageId   msgId() const   =   0;
        /// <summary>
        /// 获取当前消息所属的 viewer
        /// </summary>
        /// <returns>viewer 指针,可能为 nullptr</returns>
        inline  auto        viewer() const
        {
            return  _viewer;
        }
        /// <summary>
        /// 设置消息所属的 viewer
        /// </summary>
        /// <param name="viewer">viewer 指针,可为 nullptr</param>
        /// <returns>自身引用,支持链式调用</returns>
        inline  auto&       setViewer(FEViewer* viewer)
        {
            _viewer =   viewer;
            return  *this;
        }
    };

    /// <summary>
    /// 关闭消息的空数据体
    /// </summary>
    class   FECloseInfo
    {};
    /// <summary>
    /// 创建消息的空数据体
    /// </summary>
    class   FECreateInfo
    {};
    /// <summary>
    /// 销毁消息的空数据体
    /// </summary>
    class   FEDestroyInfo
    {};
    /// <summary>
    /// 窗口尺寸改变消息的数据体
    /// </summary>
    class   FEResizeInfo
    {
    public:
        /// <summary>
        /// 用尺寸向量构造
        /// </summary>
        /// <param name="size">新的宽高(像素)</param>
        FEResizeInfo(const uint2& size = uint2())
            :_size(size)
        {}
        /// <summary>
        /// 用宽高构造
        /// </summary>
        /// <param name="w">宽度(像素)</param>
        /// <param name="h">高度(像素)</param>
        FEResizeInfo(int w,int h)
            :_size(w,h)
        {}
        /// <summary>
        /// 新的宽高(像素)
        /// </summary>
        uint2   _size;
    };
    /// <summary>
    /// 鼠标/触摸事件的数据体:保存当前光标位置、上一次位置与按键状态
    /// </summary>
    class   FEMouseInfo
    {
    public:
        /// <summary>
        /// 鼠标按键与修饰键状态位,可按位组合
        /// </summary>
        enum    MouseState
        {
            /// <summary>
            /// 左键按下
            /// </summary>
            LButtonPressed  =   1,
            /// <summary>
            /// 中键按下
            /// </summary>
            MButtonPressed  =   2,
            /// <summary>
            /// 右键按下
            /// </summary>
            RButtonPressed  =   4,
            /// <summary>
            /// 侧键 1 按下
            /// </summary>
            XButton1Pressed =   8,
            /// <summary>
            /// 侧键 2 按下
            /// </summary>
            XButton2Pressed =   16,
            /// <summary>
            /// Ctrl 键按下
            /// </summary>
            CtrlPressed     =   32,
            /// <summary>
            /// Alt 键按下
            /// </summary>
            AltPressed      =   64,
            /// <summary>
            /// Shift 键按下
            /// </summary>
            ShiftPressed    =   128,
        };
        /// <summary>
        /// 按键状态位集合(支持按位运算)
        /// </summary>
        using   MouseStates     =   FEFlags<MouseState,uint32_t>;
    public:
        /// <summary>
        /// 用当前位置与按键状态构造
        /// </summary>
        /// <param name="mouse">当前鼠标位置</param>
        /// <param name="state">按键/修饰键状态位</param>
        FEMouseInfo(const int2& mouse = int2(),MouseStates state = 0)
            :_mouse(mouse)
            ,_states(state)
        {}
        /// <summary>
        /// 上一次鼠标位置(仅鼠标移动消息有意义)
        /// </summary>
        int2        _prev;
        /// <summary>
        /// 当前鼠标位置
        /// </summary>
        int2        _mouse;
        /// <summary>
        /// 当前按键与修饰键状态位
        /// </summary>
        MouseStates _states;
        /// <summary>
        /// 左键是否按下
        /// </summary>
        /// <returns>true 表示左键处于按下状态</returns>
        bool    lButtonPressed() const
        {
            return  _states.hasFlag(LButtonPressed);
        }
        /// <summary>
        /// 中键是否按下
        /// </summary>
        /// <returns>true 表示中键处于按下状态</returns>
        bool    mButtonPressed() const
        {
            return  _states.hasFlag(MButtonPressed);
        }
        /// <summary>
        /// 右键是否按下
        /// </summary>
        /// <returns>true 表示右键处于按下状态</returns>
        bool    rButtonPressed() const
        {
            return  _states.hasFlag(RButtonPressed);
        }
    };

    class   FECmdBuffer;
    /// <summary>
    /// 渲染队列:材质用单一整数同时表达"阶段归属"和"段内顺序",
    /// 趟用半开区间 [min,max) 筛选。新增类别只需在下面的段表里插一段,
    /// 材质接口与渲染工厂都不必改动;段间留空,便于未来插入 decal/alpha-test 等子类别
    /// </summary>
    namespace   RenderQueue
    {
        /// 不透明段:靠深度测试保证正确性,段内数值用于批处理与遮挡顺序
        constexpr   uint    RQ_OPAQUE_BEGIN         =   0u;
        constexpr   uint    RQ_OPAQUE_END           =   2000u;
        /// 折射透射段:需要读不透明 sceneColor,必须整体位于不透明之后
        constexpr   uint    RQ_TRANSMISSION_BEGIN   =   2000u;
        constexpr   uint    RQ_TRANSMISSION_END     =   2400u;
        /// alpha 混合段
        constexpr   uint    RQ_BLEND_BEGIN          =   2400u;
        constexpr   uint    RQ_BLEND_END            =   3000u;
        /// UI/Overlay 段:默认不参与场景几何趟
        constexpr   uint    RQ_UI_BEGIN             =   3000u;
        constexpr   uint    RQ_UI_END               =   0xFFFFFFFFu;

        /// 各段内的默认落点:材质未显式指定队列时使用
        constexpr   uint    RQ_OPAQUE               =   1000u;
        constexpr   uint    RQ_TRANSMISSION         =   2200u;
        constexpr   uint    RQ_BLEND                =   2600u;
        constexpr   uint    RQ_UI                   =   3200u;
    }

    /// <summary>
    /// 管线输出位:描述本趟有哪些输出。材质据此选择管线变体,
    /// 工厂不需要知道"无颜色附件"具体代表哪种效果
    /// </summary>
    namespace   FEPipelineOutput
    {
        constexpr   uint    FE_PO_COLOR         =   1u << 0;    /// 颜色附件
        constexpr   uint    FE_PO_DEPTH         =   1u << 1;    /// 深度附件
        constexpr   uint    FE_PO_OIT_STORAGE   =   1u << 2;    /// OIT 透明层 SSBO
    }

    /// <summary>
    /// 管线变体键:由趟推导,材质按此返回对应变体(主变体/OIT 写出变体等)。
    /// 新增输出模式只需增加一个输出位与材质侧的一个分支,工厂无需改动
    /// </summary>
    struct  FEPipelineKey
    {
        /// <summary>
        /// 颜色附件数量
        /// </summary>
        uint        _colorCount     =   1;
        /// <summary>
        /// 输出位组合(FEPipelineOutput)
        /// </summary>
        uint        _outputs        =   FEPipelineOutput::FE_PO_COLOR | FEPipelineOutput::FE_PO_DEPTH;

        /// <summary>
        /// 判断两个管线键是否相同
        /// </summary>
        /// <param name="other">比较对象</param>
        /// <returns>true 表示颜色附件数与输出位均一致</returns>
        bool        operator==(const FEPipelineKey& other) const
        {
            return  _colorCount == other._colorCount && _outputs == other._outputs;
        }
        /// <summary>
        /// 判断两个管线键是否不同
        /// </summary>
        /// <param name="other">比较对象</param>
        /// <returns>true 表示任一字段不同</returns>
        bool        operator!=(const FEPipelineKey& other) const
        {
            return  !(*this == other);
        }
    };

    /// <summary>
    /// 队列段表:渲染工厂按此表从前往后逐段绘制,保证"不透明→透射→混合"的
    /// 批次顺序。新增渲染类别时只在这里加一行(或调整边界),工厂无需改动
    /// </summary>
    struct  FRenderQueueSegment
    {
        /// <summary>
        /// 队列区间起始值(包含)
        /// </summary>
        uint        _begin;
        /// <summary>
        /// 队列区间结束值(不包含)
        /// </summary>
        uint        _end;
    };
    constexpr   FRenderQueueSegment RENDER_QUEUE_SEGMENTS[] =
    {
        { RenderQueue::RQ_OPAQUE_BEGIN,         RenderQueue::RQ_OPAQUE_END         },
        { RenderQueue::RQ_TRANSMISSION_BEGIN,   RenderQueue::RQ_TRANSMISSION_END   },
        { RenderQueue::RQ_BLEND_BEGIN,          RenderQueue::RQ_BLEND_END          },
    };
    constexpr   uint    RENDER_QUEUE_SEGMENT_COUNT  =
        sizeof(RENDER_QUEUE_SEGMENTS) / sizeof(RENDER_QUEUE_SEGMENTS[0]);

    /// <summary>
    /// 渲染趟描述:由 FEScene 按帧图决定,随 MsgRender 下发、经 FEViewer
    /// 原样交给工厂。工厂按队列区间机械筛组、按颜色附件数选管线变体,
    /// 不再读取任何全局趟状态;烘焙/探针等嵌套渲染用默认值即可
    /// </summary>
    struct  FERenderPassInfo
    {
        /// <summary>
        /// 本趟绘制的队列区间起点(包含)
        /// </summary>
        uint        _queueMin   =   RenderQueue::RQ_OPAQUE_BEGIN;
        /// <summary>
        /// 本趟绘制的队列区间终点(不包含)
        /// </summary>
        uint        _queueMax   =   RenderQueue::RQ_BLEND_END;
        /// <summary>
        /// 本趟的颜色附件数。0 表示无颜色输出(透明层收集趟):
        /// 此时工厂改用材质的 OIT 写出变体管线/dsets,片元只写 SSBO
        /// </summary>
        uint        _colorAttachmentCount   =   1;
        /// <summary>
        /// 本趟的输出位(FEPipelineOutput),与颜色附件数一起构成管线变体键
        /// </summary>
        uint        _outputs    =   FEPipelineOutput::FE_PO_COLOR | FEPipelineOutput::FE_PO_DEPTH;
        /// <summary>
        /// 本趟附加的趟级描述符绑定(位于材质 set 0 之后),
        /// 由建趟方填充并保证生命周期覆盖本趟;工厂只负责绑定
        /// </summary>
        const   FEPassBindings* _bindings   =   nullptr;
        /// <summary>
        /// 是否允许 GUI 类 viewer 叠加界面(收集趟/折射预趟为 false)
        /// </summary>
        bool        _drawUi     =   true;
        /// <summary>
        /// 趟描述与材质解析器:为空时工厂走旧路径(按 pipelineKey 取变体),
        /// 非空时由解析器决定本趟实际绘制的材质。
        /// _materialDesc 的生命周期必须覆盖本趟渲染。
        /// </summary>
        const   FEPassDesc*             _materialDesc       =   nullptr;
        FEPassMaterialResolver*         _materialResolver   =   nullptr;

        /// <summary>
        /// 由趟推导管线变体键,材质据此选择主变体/OIT 写出变体等
        /// </summary>
        /// <returns>颜色附件数与输出位组成的管线键</returns>
        FEPipelineKey   pipelineKey() const
        {
            FEPipelineKey   key;
            key._colorCount =   _colorAttachmentCount;
            key._outputs    =   _outputs;
            return  key;
        }
    };

    /// <summary>
    /// 帧信息:一次 MSG_UPDATE/MSG_RENDER 下发的帧上下文
    /// </summary>
    class   FEFramInfo
    {
    public:
        /// <summary>
        /// 构造帧信息
        /// </summary>
        /// <param name="usages">当前 viewer 参与的渲染用途位</param>
        /// <param name="cmdBuffer">本帧使用的命令缓冲,可为 nullptr</param>
        /// <param name="pass">本趟渲染趟描述</param>
        FEFramInfo(ViewerUsages usages = 0,FECmdBuffer* cmdBuffer = nullptr,
                   const FERenderPassInfo& pass = FERenderPassInfo())
            :_usages(usages)
            ,_cmdBuffer(cmdBuffer)
            ,_pass(pass)
        {}
        /// <summary>
        /// 当前 viewer 参与的渲染用途位
        /// </summary>
        ViewerUsages        _usages;
        /// <summary>
        /// 本帧使用的命令缓冲
        /// </summary>
        FECmdBuffer*        _cmdBuffer = nullptr;
        /// <summary>
        /// 本趟的渲染趟描述
        /// </summary>
        FERenderPassInfo    _pass;
    };

    /// <summary>
    /// 键盘事件的数据体:保存按键键码
    /// </summary>
    class   FEKeyInfo
    {
    public:
        /// <summary>
        /// 用键码构造
        /// </summary>
        /// <param name="key">按键键码(FEKeyCode)</param>
        FEKeyInfo(uint key = 0)
        {
            _key    =   key;
        }
    public:
        /// <summary>
        /// 按键键码
        /// </summary>
        uint    _key;
    };
    /// <summary>
    /// 字符输入(WM_CHAR)的数据体
    /// </summary>
    class   FECharInfo
    {
    public:
        /// <summary>
        /// 用码位构造
        /// </summary>
        /// <param name="ch">UTF-16/UTF-32 码位</param>
        FECharInfo(unsigned int ch = 0)
            :_char(ch)
        {}
    public:
        /// <summary>
        /// 输入的字符码位
        /// </summary>
        unsigned int    _char;
    };
    /// <summary>
    /// 鼠标滚轮事件的数据体:光标位置与滚轮增量
    /// </summary>
    class   FEMouseWheel
    {
    public:
        /// <summary>
        /// 构造滚轮事件数据
        /// </summary>
        /// <param name="mouse">滚轮发生时的鼠标位置</param>
        /// <param name="zDelta">滚轮增量(正负表示方向,单位为刻度)</param>
        FEMouseWheel(const int2& mouse = int2(),int zDelta = 0)
            :_mouse(mouse)
            ,_zDelta(zDelta)
        {}
        /// <summary>
        /// 滚轮发生时的鼠标位置
        /// </summary>
        int2    _mouse;
        /// <summary>
        /// 滚轮增量
        /// </summary>
        int     _zDelta;
    };
    /// <summary>
    /// 具体消息模板:把消息类型 MsgId 与数据体 TInfo 绑定成一个消息类
    /// </summary>
    /// <typeparam name="MsgId">该消息的 MessageId</typeparam>
    /// <typeparam name="TInfo">消息携带的数据体类型</typeparam>
    template<MessageId MsgId,typename TInfo>
    class   TFEMessage :public FEMessage
    {
    public:
        /// <summary>
        /// 用数据体构造消息
        /// </summary>
        /// <param name="info">消息数据体</param>
        TFEMessage(const TInfo& info = {})
            :_info(info)
        {}
        /// <summary>
        /// 获取消息类型,返回模板参数 MsgId
        /// </summary>
        /// <returns>消息类型</returns>
        virtual MessageId   msgId() const
        {
            return  MsgId;
        }
    public:
        /// <summary>
        /// 消息数据体
        /// </summary>
        TInfo   _info;
    };

    using   MsgCreate           =   TFEMessage<MSG_CREATE           ,FECreateInfo   >;
    using   MsgClose            =   TFEMessage<MSG_CLOSE            ,FECloseInfo    >;
    using   MsgDestroy          =   TFEMessage<MSG_DESTROY          ,FEDestroyInfo  >;
    using   MsgResize           =   TFEMessage<MSG_RESIZE           ,FEResizeInfo   >;
    using   MsgResizeStart      =   TFEMessage<MSG_RESIZE_START     ,FEResizeInfo   >;
    using   MsgResizeEnd        =   TFEMessage<MSG_RESIZE_END       ,FEResizeInfo   >;
    using   MsgLButtonDown      =   TFEMessage<MSG_LBUTTON_DOWN     ,FEMouseInfo>;
    using   MsgLButtonUp        =   TFEMessage<MSG_LBUTTON_UP       ,FEMouseInfo>;
    using   MsgLButtonDbClick   =   TFEMessage<MSG_LBUTTON_DBCLICK  ,FEMouseInfo>;
    using   MsgRButtonDown      =   TFEMessage<MSG_RBUTTON_DOWN     ,FEMouseInfo>;
    using   MsgRButtonUp        =   TFEMessage<MSG_RBUTTON_UP       ,FEMouseInfo>;
    using   MsgRButton_DbClick  =   TFEMessage<MSG_RBUTTON_DBCLICK  ,FEMouseInfo>;
    using   MsgMButtonDown      =   TFEMessage<MSG_MBUTTON_DOWN     ,FEMouseInfo>;
    using   MsgMButtonUp        =   TFEMessage<MSG_MBUTTON_UP       ,FEMouseInfo>;
    using   MsgMButtonDbClick   =   TFEMessage<MSG_MBUTTON_DBCLICK  ,FEMouseInfo>;
    using   MsgMouseMove        =   TFEMessage<MSG_MOUSE_MOVE       ,FEMouseInfo>;
    using   MsgMouseWheel       =   TFEMessage<MSG_MOUSE_WHEEL      ,FEMouseWheel>;
    using   MsgKeyDown          =   TFEMessage<MSG_KEYDOWN          ,FEKeyInfo>;
    using   MsgKeyUp            =   TFEMessage<MSG_KEYUP            ,FEKeyInfo>;
    using   MsgChar             =   TFEMessage<MSG_CHAR             ,FECharInfo >;
    using   MsgTouchDowns       =   TFEMessage<MSG_TOUCH_DOWN       ,FEMouseInfo>;
    using   MsgTouchUp          =   TFEMessage<MSG_TOUCH_UP         ,FEMouseInfo>;
    using   MsgTouchMove        =   TFEMessage<MSG_TOUCH_MOVE       ,FEMouseInfo>;
    using   MsgTouchpad         =   TFEMessage<MSG_TOUCHPAD         ,FEMouseInfo>;
    using   MsgTouchpadDown     =   TFEMessage<MSG_TOUCHPAD_DOWN    ,FEMouseInfo>;
    using   MsgTouchpadUp       =   TFEMessage<MSG_TOUCHPAD_UP      ,FEMouseInfo>;
    using   MsgTask             =   TFEMessage<MSG_TASK             ,FEMouseInfo>;

    using   MsgUpdate           =   TFEMessage<MSG_UPDATE           ,FEFramInfo>;
    using   MsgRender           =   TFEMessage<MSG_RENDER           ,FEFramInfo>;



    using   MsgNotify           =   std::function<void(const FEMessage&)>;

    /// <summary>
    /// 按消息类型的多代理通知总线:
    /// 订阅者只注册自己关心的 MessageId,同一类型可挂多个代理(按注册顺序派发)。
    /// FEApp::onMessage 在默认处理(_notify / 场景)之前派发总线——
    /// 订阅 MSG_CLOSE 可抢在 FEScene::destroy() 销毁 device 之前,释放
    /// 场景之外持有的 GPU 资源(材质/纹理/缓冲等),避免悬空 device 访问。
    /// 消息均在主线程派发;dispatch 时拷贝订阅列表,处理中增删订阅不影响本次派发。
    /// </summary>
    class   FEMessageBus
    {
    public:
        /// <summary>
        /// 消息处理代理(接收 const FEMessage&amp;)
        /// </summary>
        using   Handler     =   std::function<void(const FEMessage&)>;
        /// <summary>
        /// 订阅 id:高 32 位为消息类型,低 32 位为该类型内的自增序号——
        /// 取消订阅时先按消息类型定位分组,再在组内按序号查找
        /// </summary>
        using   HandlerId   =   uint64;
        /// <summary>
        /// 同一消息类型的订阅列表(按注册顺序)
        /// </summary>
        using   Handlers    =   std::vector<std::pair<HandlerId,Handler>>;
        /// <summary>
        /// 消息类型 -> 订阅列表
        /// </summary>
        using   HandlerMap  =   std::map<MessageId,Handlers>;
        /// <summary>
        /// 消息类型 -> 下一个自增序号
        /// </summary>
        using   SeqMap      =   std::map<MessageId,uint32>;
    public:
        /// <summary>
        /// 合成订阅 id:高 32 位消息类型,低 32 位类型内自增序号
        /// </summary>
        /// <param name="id">消息类型</param>
        /// <param name="seq">该类型内的自增序号</param>
        /// <returns>合成的 64 位订阅 id</returns>
        static  constexpr   HandlerId   makeId(MessageId id,uint32 seq)
        {
            return  (static_cast<HandlerId>(id) << 32)  |   seq;
        }
        /// <summary>
        /// 从订阅 id 解出消息类型
        /// </summary>
        /// <param name="id">订阅 id</param>
        /// <returns>id 高 32 位表示的消息类型</returns>
        static  constexpr   MessageId   msgIdOf(HandlerId id)
        {
            return  static_cast<MessageId>(id >> 32);
        }
    public:
        /// <summary>
        /// 订阅:同一消息类型可多次订阅(多代理),按注册顺序派发
        /// </summary>
        /// <param name="id">订阅的消息类型</param>
        /// <param name="handler">消息处理代理</param>
        /// <returns>订阅 id(消息类型+自增号合成),用于 unsubscribe</returns>
        HandlerId   subscribe(MessageId id,Handler handler)
        {
            uint32& seq =   _nextSeq[id];
            seq++;
            _handlers[id].push_back({makeId(id,seq),std::move(handler)});
            return  makeId(id,seq);
        }
        /// <summary>
        /// 取消订阅:先按消息类型定位分组,再在组内按订阅 id 查找
        /// </summary>
        /// <param name="id">subscribe 返回的订阅 id</param>
        /// <returns>是否成功取消订阅</returns>
        bool    unsubscribe(HandlerId id)
        {
            auto    it  =   _handlers.find(msgIdOf(id));
            if (it == _handlers.end())
                return  false;
            for (auto    i   =   it->second.begin();i != it->second.end();++i)
            {
                if (i->first == id)
                {
                    it->second.erase(i);
                    return  true;
                }
            }
            return  false;
        }
        /// <summary>
        /// 派发:按注册顺序调用该消息类型的全部订阅者
        /// </summary>
        /// <param name="msg">待派发的消息</param>
        void    dispatch(const FEMessage& msg)
        {
            auto    it  =   _handlers.find(msg.msgId());
            if (it == _handlers.end() || it->second.empty())
                return;
            auto    handlers    =   it->second;     /// 拷贝,防处理中增删订阅
            for (auto& h : handlers)
                h.second(msg);
        }
    protected:
        /// <summary>
        /// 消息类型 -> 订阅列表
        /// </summary>
        HandlerMap  _handlers;
        /// <summary>
        /// 消息类型 -> 下一个自增序号
        /// </summary>
        SeqMap      _nextSeq;
    };
}
