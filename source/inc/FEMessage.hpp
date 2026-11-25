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
    /// 趟级描述符绑定(定义见 graphic/FEPassBindings.h):
    /// 这里只持指针,避免消息头依赖描述符/池等重类型
    class   FEPassBindings;
    enum    MessageId : uint32_t
    {
        MSG_CREATE          ,
        MSG_CLOSE           ,
        MSG_DESTROY         ,
        MSG_RESIZE          ,
        MSG_RESIZE_START    ,
        MSG_RESIZE_END      ,
        MSG_LBUTTON_DOWN    ,
        MSG_LBUTTON_UP      ,
        MSG_LBUTTON_DBCLICK ,
        MSG_RBUTTON_DOWN    ,
        MSG_RBUTTON_UP      ,
        MSG_RBUTTON_DBCLICK ,
        MSG_MBUTTON_DOWN    ,
        MSG_MBUTTON_UP      ,
        MSG_MBUTTON_DBCLICK ,
        MSG_MOUSE_MOVE      ,
        MSG_MOUSE_WHEEL     ,
        MSG_KEYDOWN         ,
        MSG_KEYUP           ,
        MSG_CHAR            ,
        MSG_TOUCH_DOWN      ,
        MSG_TOUCH_UP        ,
        MSG_TOUCH_MOVE      ,
        MSG_TOUCHPAD        ,
        MSG_TOUCHPAD_DOWN   ,
        MSG_TOUCHPAD_UP     ,
        MSG_TASK            ,

        MSG_UPDATE          ,
        MSG_RENDER          ,
        MSG_MAX             ,
    };
    /// <summary>
    /// 
    /// </summary>
    enum   ViewerUsage
    {     
        USAGE_Background =   (1<<0),
        USAGE_Shadow     =   (USAGE_Background)<<1,
        /// 水面
        USAGE_Water      =   (USAGE_Shadow)<< 1,
        /// bloom 
        USAGE_Bloom      =   (USAGE_Water)<< 1,
        /// 延迟渲染图层
        USAGE_Defferd    =   (USAGE_Bloom <<1),    
        /// 场景层
        USAGE_Scene      =   (USAGE_Defferd<<1),
        /// 贴画流程，在场景完成之后
        USAGE_Decal      =   (USAGE_Scene<<1),
        /// GUI
        USAGE_GUI        =   (USAGE_Decal << 1),
        /// 最上层
        USAGE_Overlay    =   (USAGE_GUI <<1),

        USAGE_Classic   =   USAGE_Background | USAGE_Scene | USAGE_Overlay | USAGE_GUI,
    };

    using   ViewerUsages =  FEFlags<ViewerUsage, uint32_t>;

    class   FEMessage
    {
    protected:
        /// <summary>
        /// 记录当前viewer,消息先到viewer,再向下分发
        /// </summary>
        FEViewer*   _viewer     =   nullptr;
    public:
        virtual ~FEMessage()
        {}
        virtual MessageId   msgId() const   =   0;
        inline  auto        viewer() const
        {
            return  _viewer;
        }
        inline  auto&       setViewer(FEViewer* viewer)
        {
            _viewer =   viewer;
            return  *this;
        }
    };

    class   FECloseInfo
    {};
    class   FECreateInfo
    {};
    class   FEDestroyInfo
    {};
    class   FEResizeInfo
    {
    public:
        FEResizeInfo(const uint2& size = uint2())
            :_size(size)
        {}
        FEResizeInfo(int w,int h)
            :_size(w,h)
        {}
        uint2   _size;
    };
    class   FEMouseInfo
    {
    public:
        enum    MouseState
        {
            LButtonPressed  =   1,
            MButtonPressed  =   2,
            RButtonPressed  =   4,
            XButton1Pressed =   8,
            XButton2Pressed =   16,
            CtrlPressed     =   32,
            AltPressed      =   64,
            ShiftPressed    =   128,
        };
        using   MouseStates     =   FEFlags<MouseState,uint32_t>;
    public:
        FEMouseInfo(const int2& mouse = int2(),MouseStates state = 0)
            :_mouse(mouse)
            ,_states(state)
        {}
        /// <summary>
        /// 如果是鼠标移动消息:
        /// _mouse 是当前消息
        /// _prev: 是上一次鼠标位置
        /// </summary>
        int2        _prev;
        int2        _mouse;
        MouseStates _states; 
        bool    lButtonPressed() const
        {
            return  _states.hasFlag(LButtonPressed);
        }
        bool    mButtonPressed() const
        {
            return  _states.hasFlag(MButtonPressed);
        }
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
        uint        _colorCount     =   1;
        uint        _outputs        =   FEPipelineOutput::FE_PO_COLOR | FEPipelineOutput::FE_PO_DEPTH;

        bool        operator==(const FEPipelineKey& other) const
        {
            return  _colorCount == other._colorCount && _outputs == other._outputs;
        }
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
        uint        _begin;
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
        /// 本趟绘制的队列区间 [min,max);默认覆盖全部场景几何(不透明/透射/混合)
        uint        _queueMin   =   RenderQueue::RQ_OPAQUE_BEGIN;
        uint        _queueMax   =   RenderQueue::RQ_BLEND_END;
        /// 本趟的颜色附件数。0 表示无颜色输出(透明层收集趟):
        /// 此时工厂改用材质的 OIT 写出变体管线/dsets,片元只写 SSBO
        uint        _colorAttachmentCount   =   1;
        /// 本趟的输出位(FEPipelineOutput),与颜色附件数一起构成管线变体键
        uint        _outputs    =   FEPipelineOutput::FE_PO_COLOR | FEPipelineOutput::FE_PO_DEPTH;
        /// 本趟附加的趟级描述符绑定(位于材质 set 0 之后),
        /// 由建趟方填充并保证生命周期覆盖本趟;工厂只负责绑定
        const   FEPassBindings* _bindings   =   nullptr;
        /// 是否允许 GUI 类 viewer 叠加界面(收集趟/折射预趟为 false)
        bool        _drawUi     =   true;

        /// <summary>
        /// 由趟推导管线变体键,材质据此选择主变体/OIT 写出变体等
        /// </summary>
        FEPipelineKey   pipelineKey() const
        {
            FEPipelineKey   key;
            key._colorCount =   _colorAttachmentCount;
            key._outputs    =   _outputs;
            return  key;
        }
    };

    class   FEFramInfo
    {
    public:
        FEFramInfo(ViewerUsages usages = 0,FECmdBuffer* cmdBuffer = nullptr,
                   const FERenderPassInfo& pass = FERenderPassInfo())
            :_usages(usages)
            ,_cmdBuffer(cmdBuffer)
            ,_pass(pass)
        {}
        ViewerUsages        _usages;
        FECmdBuffer*        _cmdBuffer = nullptr;
        FERenderPassInfo    _pass;
    };

    class   FEKeyInfo
    {
    public:
        FEKeyInfo(uint key = 0)
        {
            _key    =   key;
        }
    public:
        uint    _key;
    };
    /// 字符输入(WM_CHAR):_char 为 UTF-16/UTF-32 码位
    class   FECharInfo
    {
    public:
        FECharInfo(unsigned int ch = 0)
            :_char(ch)
        {}
    public:
        unsigned int    _char;
    };
    class   FEMouseWheel
    {
    public:
        FEMouseWheel(const int2& mouse = int2(),int zDelta = 0)
            :_mouse(mouse)
            ,_zDelta(zDelta)
        {}
        int2    _mouse;
        int     _zDelta;
    };
    template<MessageId MsgId,typename TInfo>
    class   TFEMessage : public FEMessage
    {
    public:
        TFEMessage(const TInfo& info = {})
            :_info(info)
        {}
        virtual MessageId   msgId() const 
        {
            return  MsgId;
        }
    public:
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
        static  constexpr   HandlerId   makeId(MessageId id,uint32 seq)
        {
            return  (static_cast<HandlerId>(id) << 32)  |   seq;
        }
        /// <summary>
        /// 从订阅 id 解出消息类型
        /// </summary>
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
        /// <param name="msg"></param>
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
        HandlerMap  _handlers;
        SeqMap      _nextSeq;
    };
}
