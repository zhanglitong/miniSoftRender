#pragma     once
#include    "FEObject.h"
#include    "FEPlatform.h"
#include    "FEInput.hpp"
#include    "FEMessage.hpp"
#include    "FEWindow.hpp"

namespace   FE
{
    /// <summary>
    /// 应用基类:在 FEWindow 之上封装创建参数、消息总线与主循环,
    /// 由平台子类实现窗口创建、单帧渲染与退出流程
    /// </summary>
    class   FE_API FEApp :public FEWindow
    {
    public:
        /// <summary>
        /// 应用创建参数
        /// </summary>
        struct  CreateInfo
        {
            /// <summary>
            /// 初始窗口宽度(像素)
            /// </summary>
            int         _width      =   1280;
            /// <summary>
            /// 初始窗口高度(像素)
            /// </summary>
            int         _height     =   720;
            /// <summary>
            /// 已有窗口句柄(平台原生句柄),为空表示由应用自行创建
            /// </summary>
            void*       _window     =   nullptr;
            /// <summary>
            /// 应用实例句柄(Windows 下为 HINSTANCE):为空表示由平台层
            /// 自动填入当前模块实例,跨平台调用方无需关心该字段
            /// </summary>
            void*       _appInst    =   nullptr;
            /// <summary>
            /// 是否全屏启动
            /// </summary>
            bool        _fullscreen =   false;
            /// <summary>
            /// 窗口消息回调,为空表示不通知
            /// </summary>
            MsgNotify   _notify     =   {};
        };
    protected:
        /// <summary>
        /// 应用创建参数(窗口尺寸会被 MSG_RESIZE 同步更新)
        /// </summary>
        CreateInfo      _cInfo;
        /// <summary>
        /// 消息总线:按 MessageId 向订阅者分发通知
        /// </summary>
        FEMessageBus    _messageBus;
    public:
        /// <summary>
        /// 构造应用
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEApp(FEContext& ctx)
            :FEWindow(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源应用</param>
        FEApp(const FEApp& other)
            :FEWindow(other)
        {
        }
        /// <summary>
        /// 析构
        /// </summary>
        virtual ~FEApp()
        {}
        /// <summary>
        /// 获取应用创建参数(只读)
        /// </summary>
        /// <returns>创建参数引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 消息总线:按 MessageId 订阅通知(多代理),
        /// 订阅者先于 _notify/场景默认处理被派发(见 FEMessageBus 说明)
        /// </summary>
        /// <returns>消息总线引用</returns>
        inline  auto&   messageBus()
        {
            return  _messageBus;
        }
        /// <summary>
        /// 获取当前窗口客户区矩形(像素)
        /// </summary>
        /// <returns>窗口客户区矩形</returns>
        virtual RectU32 rect() const override   =   0;
        /// <summary>
        /// 按创建参数初始化应用(窗口、图形设备等)
        /// </summary>
        /// <param name="cInf">应用创建参数</param>
        /// <returns>true 表示初始化成功</returns>
        virtual bool    setup(const CreateInfo& cInf)   =   0;
        /// <summary>
        /// 进入主循环,驱动消息派发与逐帧渲染,直到应用退出
        /// </summary>
        virtual void    run()   =   0;
        /// <summary>
        /// 获取当前应用的全路径
        /// </summary>
        /// <returns>可执行文件全路径</returns>
        virtual String  filePathName()  =   0;
        /// <summary>
        /// 获取当前应用所在目录的路径
        /// </summary>
        /// <returns>可执行文件所在目录</returns>
        virtual String  path()  =   0;
        /// <summary>
        /// 销毁
        /// </summary>
        virtual void    destroy()   =   0;
        /// <summary>
        /// 绘制一帧
        /// </summary>
        virtual void    renderOneFrame()    =   0;
        /// <summary>
        /// 覆写基类消息处理:先派发到消息总线,再回调 _notify,
        /// 并在 MSG_RESIZE 时同步更新缓存的窗口尺寸
        /// </summary>
        /// <param name="msg">收到的消息</param>
        virtual void    onMessage(const FEMessage& msg) override
        {
            /// 先派发消息总线(订阅者先于默认处理,
            /// 如 MSG_CLOSE 时抢在场景销毁 device 之前释放资源)
            _messageBus.dispatch(msg);
            if (_cInfo._notify)
            {
                switch(msg.msgId())
                {
                case MSG_RESIZE:
                    {
                        _cInfo._width   =   ((const MsgResize&)msg)._info._size.x;
                        _cInfo._height  =   ((const MsgResize&)msg)._info._size.y;
                    }
                    break;
                }
                _cInfo._notify(msg);
            }

        }
    };
    using   App      =   SharedPtr<FEApp>;
}
