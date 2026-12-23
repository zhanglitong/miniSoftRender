#pragma     once
#include    "../FEApp.hpp"
#include    "../FEPath.hpp"
#include    <windows.h>
#include    <windowsx.h>
#include    <fcntl.h>
#include    <io.h>
#include    <ShellScalingAPI.h>
#include    <filesystem>
#include    <chrono>
#include    <cstdlib>
#include    <atomic>
namespace   FE
{
    /// <summary>
    /// 控制台退出协调状态:关闭控制台窗口时由控制台回调线程与渲染线程配合,
    /// 保证进程被终止前设备资源按正常路径归还
    /// </summary>
    struct  ConsoleCloseState
    {
        std::atomic<DWORD>  _threadId   =   {   0   };  ///< 渲染线程标识(消息循环所在线程)
        std::atomic_bool    _closing    =   {   false   };  ///< 控制台回调已请求退出
        std::atomic_bool    _tornDown   =   {   false   };  ///< 渲染线程已完成设备资源回收
    };
    /// <summary>
    /// 取控制台退出协调状态(全进程唯一)
    /// </summary>
    /// <returns>状态引用</returns>
    inline  ConsoleCloseState&  consoleCloseState()
    {
        static  ConsoleCloseState   sState;
        return  sState;
    }
    /// <summary>
    /// 控制台控制事件回调:关闭控制台窗口 / Ctrl+C / 注销 / 关机时,向渲染线程
    /// 投递退出消息并等待其归还设备资源后再放行进程终止。
    /// 不接管时进程会在 DLL 卸载阶段跑静态析构,那时再调 Vulkan 会命中
    /// 已卸载的验证层(表现为退出时在 vkDestroy* 内崩溃)
    /// </summary>
    /// <param name="type">控制台事件类型</param>
    /// <returns>TRUE 表示已接管该事件</returns>
    inline  BOOL    WINAPI    winConsoleCtrlHandler(DWORD type)
    {
        switch (type)
        {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
        case CTRL_CLOSE_EVENT:
        case CTRL_LOGOFF_EVENT:
        case CTRL_SHUTDOWN_EVENT:
            break;
        default:
            return  FALSE;
        }
        ConsoleCloseState&  state   =   consoleCloseState();
        state._closing  =   true;
        const   DWORD   threadId    =   state._threadId.load();
        if (threadId != 0)
            ::PostThreadMessageW(threadId,WM_QUIT,0,0);
        /// 系统只给约 5 秒:轮询等待渲染线程把设备资源归还完再返回
        for (int i = 0; i < 400 && !state._tornDown.load(); ++i)
            ::Sleep(10);
        return  TRUE;
    }
    /// <summary>
    /// Windows 平台应用实现:创建并管理 Win32 窗口与消息循环,
    /// 把 Win32 消息翻译成 FE 的 Msg* 消息派发给引擎
    /// 继承 FEApp,由 FEContext 驱动 setup/run/destroy 生命周期
    /// </summary>
    class   FEWinApp:public FEApp
    {
    public:
        /// <summary>
        /// 构造 Windows 应用,并在构造时开启 DPI 感知
        /// </summary>
        /// <param name="ctx">引擎上下文,提供渲染设备与消息总线</param>
        FEWinApp(FEContext& ctx)
            :FEApp(ctx)
        {
            setupDPIAwareness();
        }
        /// <summary>
        /// 拷贝构造:复制基类 FEApp 状态(窗口句柄等仍由 _cInfo 携带)
        /// </summary>
        /// <param name="other">被拷贝的 FEApp 对象</param>
        FEWinApp(const FEApp& other)
            :FEApp(other)
        {
        }
        /// <summary>
        /// 析构:窗口与设备资源由 destroy() 显式释放
        /// </summary>
        virtual ~FEWinApp()
        {}
    protected:
        /// <summary>
        /// 是否处于用户拖拽调整窗口大小(WM_ENTERSIZEMOVE~WM_EXITSIZEMOVE)期间
        /// </summary>
        bool        _resizing   =   false;
        /// <summary>
        /// 最近一次鼠标位置(客户区坐标),用于计算 WM_MOUSEMOVE 的 _prev
        /// </summary>
        int2        _mouse      =   int2(0,0);
        /// <summary>
        /// 是否已执行过 destroy():控制台关闭与调用方显式退出可能重复触发
        /// </summary>
        bool        _destroyed  =   false;
    public:
        /// <summary>
        /// 获取窗口客户区矩形(像素,左上角为原点)
        /// </summary>
        /// <returns>客户区矩形(left,top,right,bottom)</returns>
        virtual RectU32 rect() const override
        {
            RECT    rect    =   {};
            GetClientRect((HWND)_cInfo._window,&rect);

            RectU32 result(rect.left,rect.top,rect.right,rect.bottom);
            return  result;
        }
        /// <summary>
        /// 初始化应用:保存创建参数,按是否已有窗口选择新建窗口或复用外部窗口,
        /// 并把窗口、工作目录、资源目录写入引擎上下文
        /// </summary>
        /// <param name="settings">窗口创建参数(宽高、全屏、已有窗口句柄、消息回调)</param>
        /// <returns>true 表示初始化成功</returns>
        virtual bool    setup(const CreateInfo& settings) override
        {
            LOG_DBG("FEWinApp.setup");
            _cInfo  =   settings;
            /// 应用实例句柄由平台层负责:调用方无需了解 Windows 的 HINSTANCE,
            /// 为空时自动填入当前模块实例(交换链创建 Win32 表面时要用)
            if (_cInfo._appInst == nullptr)
                _cInfo._appInst =   ::GetModuleHandleW(nullptr);
            bool    result  =   false;
            if (!_cInfo._notify)
                _cInfo._notify  =   [](const FEMessage& ){};
            if (_cInfo._window == nullptr)
                result  =   setupCreateWindow();
            else
                result  =   setupUsingWindow();
            if (!result)
                return  false;
            /// 设置上下文相关
            _ctx.setWindow(this);
            _ctx.setWorkPath(path());
            /// 直接传绝对路径:exe 所在目录的上级,避免 "../" 这类相对片段
            _ctx.setResourcePath(std::filesystem::path(path()).parent_path().string());

            return  true;
        }
        /// <summary>
        /// 进入窗口消息循环:泵取并分发 Win32 消息,无消息时按帧派发更新/渲染消息,
        /// 收到 WM_QUIT 后退出循环
        /// </summary>
        virtual void    run() override
        {
            /// 首次进入时接管控制台事件:关闭控制台窗口也要走正常退出路径,
            /// 不能在 DLL 卸载阶段的静态析构里释放 Vulkan 资源
            static  const   bool    sHandlerReady  =   []
            {
                ::SetConsoleCtrlHandler(winConsoleCtrlHandler,TRUE);
                return  true;
            }();
            (void)sHandlerReady;
            ConsoleCloseState&  closeState  =   consoleCloseState();
            closeState._threadId    =   ::GetCurrentThreadId();
            MSG     msg     =   {};
            bool    quit    =   false;
            /// 帧耗时剖析(设置环境变量 FE_FRAME_PROFILE=1 开启):
            /// 分别统计 更新 / 渲染+呈现 / 消息泵与空等 的每帧均摊时间
            const   bool    profOn  =   getenv("FE_FRAME_PROFILE") != nullptr;
            double  profUpd =   0.0;
            double  profRen =   0.0;
            double  profAll =   0.0;
            uint32  profN   =   0;
            auto    profLast=   std::chrono::high_resolution_clock::now();
            while (!quit)
            {
                while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
                {
                    TranslateMessage(&msg);
                    DispatchMessage(&msg);
                    if (msg.message == WM_QUIT)
                    {
                        quit = true;
                        break;
                    }
                }
                if (!quit && !IsIconic((HWND)_cInfo._window))
                {
                    MsgUpdate   msgUpdate   =   {};
                    MsgRender   msgRender   =   {};
                    const   auto    tp0 =   std::chrono::high_resolution_clock::now();
                    /// 更新消息
                    onMessage(msgUpdate);
                    const   auto    tp1 =   std::chrono::high_resolution_clock::now();
                    /// 绘制消息
                    onMessage(msgRender);
                    const   auto    tp2 =   std::chrono::high_resolution_clock::now();
                    if (profOn)
                    {
                        const   auto    ms  =   [](std::chrono::high_resolution_clock::time_point a,
                                                   std::chrono::high_resolution_clock::time_point b)
                        {
                            return  std::chrono::duration<double,std::milli>(b - a).count();
                        };
                        profUpd +=  ms(tp0,tp1);
                        profRen +=  ms(tp1,tp2);
                        profAll +=  ms(profLast,tp2);
                        profLast=   tp2;
                        if ((++profN % 600) == 0)
                        {
                            LOG_INF("frame prof: total %.2f | update %.2f render %.2f | idle %.2f ms/frame",
                                    profAll / profN,profUpd / profN,profRen / profN,
                                    (profAll - profUpd - profRen) / profN);
                            profUpd =   0.0;
                            profRen =   0.0;
                            profAll =   0.0;
                            profN   =   0;
                        }
                    }
                }
            }
            /// 控制台回调已请求退出:在模块仍加载、进程尚未被终止时完成设备资源回收,
            /// 随后通知回调线程放行;正常窗口关闭由调用方在 run() 之后显式 destroy
            if (closeState._closing.load())
                destroy();
            closeState._tornDown    =   true;
        }
        /// <summary>
        /// 销毁应用:在模块仍加载、进程未退出时释放场景与渲染设备
        /// </summary>
        virtual void    destroy()  override
        {
            /// 控制台关闭路径会先在本类内部 destroy 一次,调用方随后再调时直接返回
            if (_destroyed)
                return;
            _destroyed  =   true;
            LOG_INF("%s","_app:destroy!");
            /// 场景与设备必须在这里(模块仍然加载、进程尚未退出时)释放:
            /// 若拖到 FEContext 静态析构(即 DLL_PROCESS_DETACH 阶段)才销毁,
            /// 验证层会因设备已不可用直接 abort 进程
            _ctx.destroy();
        }
        /// <summary>
        /// 单帧渲染入口:Windows 平台由 run() 的消息循环驱动,此处留空
        /// </summary>
        virtual void    renderOneFrame() override
        {}

        /// <summary>
        /// 获取当前应用的可执行文件全路径
        /// </summary>
        /// <returns>可执行文件绝对路径</returns>
        virtual String  filePathName() override
        {
            /// exe 路径统一由平台层提供(宽字符 API,与 FEPath.cpp 共用一处实现)
            return  exePath().string();
        }
        /// <summary>
        /// 获取可执行文件所在目录
        /// </summary>
        /// <returns>可执行文件所在目录的绝对路径</returns>
        virtual String  path() override
        {
            std::filesystem::path filePath(filePathName());
            return  filePath.parent_path().string();
        }
    public:
        /// <summary>
        /// 注册窗口类并创建新的 Win32 窗口(支持全屏切换),
        /// 创建后居中显示、置前,并把句柄写入 _cInfo._window
        /// </summary>
        /// <returns>true 表示窗口创建成功</returns>
        virtual bool    setupCreateWindow()
        {
            WNDCLASSEXW wndClass         =   {};
            {
                wndClass.cbSize         =   sizeof(WNDCLASSEXW);
                wndClass.style          =   CS_HREDRAW | CS_VREDRAW;
                wndClass.lpfnWndProc    =   wndProcEx;
                wndClass.cbClsExtra     =   0;
                wndClass.cbWndExtra     =   0;
                wndClass.hInstance      =   nullptr;
                wndClass.hIcon          =   LoadIcon(nullptr, IDI_APPLICATION);
                wndClass.hCursor        =   LoadCursor(NULL, IDC_ARROW);
                wndClass.hbrBackground  =   (HBRUSH)GetStockObject(BLACK_BRUSH);
                wndClass.lpszMenuName   =   nullptr;
                wndClass.lpszClassName  =   L"FEEngine";
                wndClass.hIconSm        =   LoadIcon(NULL, IDI_WINLOGO);
            }
            /// <summary>
            /// 必须注册 Unicode 窗口类:ANSI 窗口下输入法提交的中文经 WM_IME_CHAR/WM_CHAR
            /// 只传 DBCS 字节,ImGui 无法得到 Unicode 码点,中文输入会失效
            /// </summary>
            if (!RegisterClassExW(&wndClass))
            {
                LOG_ERR("FEWinApp.setup/RegisterClassExW");
                return  false;
            }
            auto    width           =    _cInfo._width;
            auto    height          =    _cInfo._height;
            auto    screenWidth     =    GetSystemMetrics(SM_CXSCREEN);
            auto    screenHeight    =    GetSystemMetrics(SM_CYSCREEN);

            if (_cInfo._fullscreen)
            {
                if ((width != screenWidth) && (height != screenHeight))
                {
                    DEVMODEA dmScreenSettings       =   {};
                    dmScreenSettings.dmSize         =   sizeof(dmScreenSettings);
                    dmScreenSettings.dmPelsWidth    =   width;
                    dmScreenSettings.dmPelsHeight   =   height;
                    dmScreenSettings.dmBitsPerPel   =   32;
                    dmScreenSettings.dmFields       =   DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT;
                    if (ChangeDisplaySettingsA(&dmScreenSettings, CDS_FULLSCREEN) != DISP_CHANGE_SUCCESSFUL)
                    {
                        if (MessageBoxA(NULL, "Fullscreen Mode not supported!\n Switch to window mode?", "Error", MB_YESNO | MB_ICONEXCLAMATION) == IDYES)
                        {
                            return  false;
                        }
                        else
                        {
                            return  false;
                        }
                    }
                    screenWidth     =   width;
                    screenHeight    =   height;
                }
            }

            DWORD   dwExStyle   =   {};
            DWORD   dwStyle     =   {};

            if (_cInfo._fullscreen)
            {
                dwExStyle   =   WS_EX_APPWINDOW;
                dwStyle     =   WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
            }
            else
            {
                dwExStyle   =   WS_EX_APPWINDOW | WS_EX_WINDOWEDGE;
                dwStyle     =   WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
            }

            RECT windowRect     =   {};
            windowRect.left     =   0;
            windowRect.top      =   0;
            windowRect.right    =   _cInfo._fullscreen ? (long)screenWidth    : (long)width;
            windowRect.bottom   =   _cInfo._fullscreen ? (long)screenHeight   : (long)height;

            AdjustWindowRectEx(&windowRect, dwStyle, FALSE, dwExStyle);

            auto    windowTitle =   L"FEWindow";
            auto    window      =   CreateWindowExW(0,
                L"FEEngine",
                windowTitle,
                dwStyle | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                0,
                0,
                windowRect.right  - windowRect.left,
                windowRect.bottom - windowRect.top,
                nullptr,
                nullptr,
                nullptr,
                this);

            if (!window)
            {
                LOG_ERR("FEWinApp.setup/CreateWindowExW");
                return false;
            }

            if (!_cInfo._fullscreen)
            {
                // Center on screen
                uint32_t x = (GetSystemMetrics(SM_CXSCREEN) - windowRect.right) / 2;
                uint32_t y = (GetSystemMetrics(SM_CYSCREEN) - windowRect.bottom) / 2;
                SetWindowPos(window, 0, x, y, 0, 0, SWP_NOZORDER | SWP_NOSIZE);
            }

            ShowWindow(window, SW_SHOW);
            SetForegroundWindow(window);
            SetFocus(window);
            _cInfo._window  =   window;
            LOG_DBG("FEWinApp._cInfo{width:%d,height:%d,fullscreen:%s}",width,height,_cInfo._fullscreen ? "true" : "false");
            return  true;
        }
        /// <summary>
        /// 复用外部已创建的窗口句柄,不新建窗口
        /// </summary>
        /// <returns>true 表示复用成功</returns>
        virtual bool    setupUsingWindow()
        {
            return  true;
        }
        /// <summary>
        /// 鼠标消息坐标:lParam 是客户区坐标,须按有符号 16 位解析;
        /// 拖拽出窗口(隐式捕获)时会出现负坐标,不能用无符号 LOWORD/HIWORD
        /// </summary>
        /// <param name="lParam">鼠标消息的 lParam,低 16 位为 x、高 16 位为 y(有符号)</param>
        /// <returns>客户区鼠标坐标</returns>
        static  int2    mouseClientPos(LPARAM lParam)
        {
            return  int2(GET_X_LPARAM(lParam),GET_Y_LPARAM(lParam));
        }
        /// <summary>
        /// 滚轮消息 lParam 是屏幕坐标,先转成客户区坐标再派发
        /// </summary>
        /// <param name="hWnd">接收消息的窗口句柄,用于屏幕坐标转客户区坐标</param>
        /// <param name="lParam">滚轮消息的 lParam,低 16 位为 x、高 16 位为 y(屏幕坐标)</param>
        /// <returns>客户区鼠标坐标</returns>
        static  int2    mouseWheelClientPos(HWND hWnd,LPARAM lParam)
        {
            POINT   pt  =   { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hWnd,&pt);
            return  int2(pt.x,pt.y);
        }
        /// <summary>
        /// 鼠标消息 wParam 只有 MK_* 位(没有 Alt),修饰键统一查键盘状态
        /// </summary>
        /// <returns>Ctrl/Shift/Alt 修饰键标志位组合(FEMouseInfo 的 *Pressed 位)</returns>
        static  uint32  mouseModifierFlags()
        {
            uint32  flags   =   0;
            if (GetKeyState(VK_CONTROL) & 0x8000)   flags   |=  FEMouseInfo::CtrlPressed;
            if (GetKeyState(VK_SHIFT)   & 0x8000)   flags   |=  FEMouseInfo::ShiftPressed;
            if (GetKeyState(VK_MENU)    & 0x8000)   flags   |=  FEMouseInfo::AltPressed;
            return  flags;
        }
        /// <summary>
        /// 处理单条 Win32 消息:按消息类型翻译成 FE 的 Msg* 消息派发,
        /// 未处理的消息交给 DefWindowProcW
        /// </summary>
        /// <param name="pMsg">Win32 消息(hwnd/message/wParam/lParam)</param>
        /// <returns>消息处理结果,通常为 DefWindowProcW 的返回值</returns>
        virtual LRESULT onMessage(MSG* pMsg)
        {
            HWND    hWnd    =   pMsg->hwnd;
            UINT    uMsg    =   pMsg->message;
            WPARAM  wParam  =   pMsg->wParam;
            LPARAM  lParam  =   pMsg->lParam;
            switch (uMsg)
            {
            case WM_CREATE:
                onMessage(MsgCreate());
                break;
            case WM_DESTROY:
                onMessage(MsgDestroy());
                /// 统一在销毁时投递退出消息:即使窗口不是经 WM_CLOSE 关闭,
                /// run() 的消息循环也能结束,不会在无窗口状态下空转
                PostQuitMessage(0);
                return  0;
            case WM_CLOSE:
                onMessage(MsgClose());
                DestroyWindow(hWnd);
                /// 窗口已销毁,不能再落到 DefWindowProc 的默认关闭处理
                return  0;
            case WM_PAINT:
                ValidateRect(hWnd, NULL);
                return  0;
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN:
                /// Alt 组合键走 WM_SYSKEYDOWN,同样要派发,
                /// 否则 ImGui 收不到按键也不会更新 io.KeyAlt
                onMessage(MsgKeyDown((uint)wParam));
                break;
            case WM_KEYUP:
            case WM_SYSKEYUP:
                onMessage(MsgKeyUp((uint)wParam));
                break;
            case WM_CHAR:
                /// 字符输入(含中文):UTF-16 码元,ImGui 的文本控件依赖此消息
                onMessage(MsgChar(FECharInfo((unsigned int)wParam)));
                break;
            case WM_LBUTTONDOWN:
                {
                    FEMouseInfo info;
                    info._mouse =   mouseClientPos(lParam);
                    info._states.addFlag(FEMouseInfo::LButtonPressed);
                    info._states.addFlags(mouseModifierFlags());
                    _mouse      =   info._mouse;
                    onMessage(MsgLButtonDown(info));
                }
                break;
            case WM_RBUTTONDOWN:
                {
                    FEMouseInfo info;
                    info._mouse =   mouseClientPos(lParam);
                    info._states.addFlag(FEMouseInfo::RButtonPressed);
                    info._states.addFlags(mouseModifierFlags());
                    _mouse      =   info._mouse;
                    onMessage(MsgRButtonDown(info));
                }
                break;
            case WM_MBUTTONDOWN:
                {
                    FEMouseInfo info;
                    info._mouse =   mouseClientPos(lParam);
                    info._states.addFlag(FEMouseInfo::MButtonPressed);
                    info._states.addFlags(mouseModifierFlags());
                    _mouse      =   info._mouse;
                    onMessage(MsgMButtonDown(info));
                }
                break;
            case WM_LBUTTONUP:
                {
                    FEMouseInfo info;
                    info._mouse =   mouseClientPos(lParam);
                    info._states.addFlags(mouseModifierFlags());
                    _mouse      =   info._mouse;
                    onMessage(MsgLButtonUp(info));
                }
                break;
            case WM_RBUTTONUP:
                {
                    FEMouseInfo info;
                    info._mouse =   mouseClientPos(lParam);
                    info._states.addFlags(mouseModifierFlags());
                    _mouse      =   info._mouse;
                    onMessage(MsgRButtonUp(info));
                }
                break;
            case WM_MBUTTONUP:
                {
                    FEMouseInfo info;
                    info._mouse =   mouseClientPos(lParam);
                    info._states.addFlags(mouseModifierFlags());
                    _mouse      =   info._mouse;
                    onMessage(MsgMButtonUp(info));
                }
                break;
            case WM_MOUSEWHEEL:
                {
                    /// 滚轮 lParam 是屏幕坐标,先转客户区再派发并同步 _mouse
                    int2    mouse   =   mouseWheelClientPos(hWnd,lParam);
                    _mouse          =   mouse;
                    onMessage(MsgMouseWheel(FEMouseWheel(mouse,GET_WHEEL_DELTA_WPARAM(wParam))));
                }
                break;
            case WM_MOUSEMOVE:
                {
                    FEMouseInfo info;
                    info._mouse =   mouseClientPos(lParam);
                    info._prev  =   _mouse;
                    _mouse      =   info._mouse;

                    if (wParam & MK_LBUTTON)    info._states.addFlag(FEMouseInfo::LButtonPressed);
                    if (wParam & MK_MBUTTON)    info._states.addFlag(FEMouseInfo::MButtonPressed);
                    if (wParam & MK_RBUTTON)    info._states.addFlag(FEMouseInfo::RButtonPressed);

                    if (wParam & MK_XBUTTON1)   info._states.addFlag(FEMouseInfo::XButton1Pressed);
                    if (wParam & MK_XBUTTON2)   info._states.addFlag(FEMouseInfo::XButton2Pressed);

                    info._states.addFlags(mouseModifierFlags());

                    onMessage(MsgMouseMove(info));
                }

                break;
            case WM_SIZE:
                if (wParam != SIZE_MINIMIZED)
                {
                    if (_resizing || ((wParam == SIZE_MAXIMIZED) || (wParam == SIZE_RESTORED)))
                    {
                        auto    destWidth   = LOWORD(lParam);
                        auto    destHeight  = HIWORD(lParam);
                        _cInfo._width   =   destWidth;
                        _cInfo._height  =   destHeight;
                        onMessage(MsgResize(uint2(destWidth, destHeight)));
                    }
                }
                break;
            case WM_GETMINMAXINFO:
                {
                    LPMINMAXINFO minMaxInfo         =   (LPMINMAXINFO)lParam;
                    minMaxInfo->ptMinTrackSize.x    =   64;
                    minMaxInfo->ptMinTrackSize.y    =   64;
                    break;
                }
            case WM_ENTERSIZEMOVE:
                _resizing   =   true;
                break;
            case WM_EXITSIZEMOVE:
                _resizing   =   false;
                break;
            }
            return  DefWindowProcW(pMsg->hwnd, pMsg->message, pMsg->wParam, pMsg->lParam);
        }

        /// <summary>
        /// onMessage 继承 FEApp 基类实现:先派发消息总线,再调 _notify
        /// using 声明:取消 onMessage(MSG*) 对基类 onMessage(const FEMessage&) 的名字隐藏
        /// </summary>
        using   FEApp::onMessage;
    public:
        /// <summary>
        /// 窗口过程静态回调:WM_NCCREATE 时把对象指针挂到 GWLP_USERDATA,
        /// 之后把消息转交给 onMessage(MSG*)
        /// </summary>
        /// <param name="hWnd">窗口句柄</param>
        /// <param name="msgId">窗口消息标识(如 WM_CREATE/WM_SIZE)</param>
        /// <param name="wParam">消息的 wParam,含义随消息类型变化</param>
        /// <param name="lParam">消息的 lParam,WM_NCCREATE 时为 CREATESTRUCT 指针</param>
        /// <returns>消息处理结果</returns>
        static LRESULT CALLBACK  wndProcEx(HWND hWnd, UINT msgId, WPARAM wParam, LPARAM lParam)
        {
            MSG msg =   {};
            msg.hwnd    =   hWnd;
            msg.message =   msgId;
            msg.wParam  =   wParam;
            msg.lParam  =   lParam;
            FEWinApp*   pThis   =   nullptr;
            if (WM_NCCREATE == msgId)
            {
                /// lpCreateParams 只在 WM_NCCREATE 可用,必须在此挂上对象指针:
                /// 否则随后同步派发的 WM_GETMINMAXINFO/WM_CREATE 无法路由到本对象
                CREATESTRUCT*   create_struct   =   (CREATESTRUCT*)lParam;
                pThis   =   (FEWinApp*)create_struct->lpCreateParams;
                if (pThis)
                {
                    ::SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)pThis);
                    /// WM_CREATE/WM_SIZE 在 CreateWindowExW 内同步派发,
                    /// 此处置好句柄,保证 MsgCreate/MsgResize 里 rect() 有效
                    pThis->_cInfo._window   =   hWnd;
                }
            }
            else
            {
                pThis   =   (FEWinApp*)GetWindowLongPtr(hWnd, GWLP_USERDATA);
            }
            if (pThis)
            {
                return      pThis->onMessage(&msg);
            }
            return ::DefWindowProcW(hWnd, msgId, wParam, lParam);
        }

        /// <summary>
        /// 通过 Shcore.dll 的 SetProcessDpiAwareness 开启每显示器 DPI 感知,
        /// 避免高 DPI 下窗口被系统位图拉伸而模糊
        /// </summary>
        static  void    setupDPIAwareness()
        {
            typedef HRESULT *(__stdcall *SetProcessDpiAwarenessFunc)(PROCESS_DPI_AWARENESS);

            HMODULE shCore = LoadLibraryA("Shcore.dll");
            if (shCore)
            {
                SetProcessDpiAwarenessFunc setProcessDpiAwareness =
                    (SetProcessDpiAwarenessFunc)GetProcAddress(shCore, "SetProcessDpiAwareness");

                if (setProcessDpiAwareness != nullptr)
                {
                    setProcessDpiAwareness(PROCESS_PER_MONITOR_DPI_AWARE);
                }

                FreeLibrary(shCore);
            }
        }
    };
    /// <summary>
    /// FEWinApp 的共享指针别名
    /// </summary>
    using   WinApp      =   SharedPtr<FEWinApp>;
}
