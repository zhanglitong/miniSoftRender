#include    "FEEditorShutdown.hpp"

#if FE_PLATFORM == FE_PLATFORM_WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include    <windows.h>

    namespace
    {
        /// 渲染窗口句柄与"清理完成"事件,供控制台事件处理线程使用
        HWND    g_renderWnd =   nullptr;
        HANDLE  g_cleaned   =   nullptr;
        DWORD   g_waitMs    =   0;

        /// <summary>
        /// 关闭控制台窗口 / Ctrl+C / Ctrl+Break 时先把关闭消息转发给渲染窗口,
        /// 走正常流程在 device 销毁前归还 GPU 资源。控制台事件处理函数返回后
        /// 系统会直接结束进程,故这里要等清理完成,否则 Vulkan 对象来不及销毁
        /// (驱动与验证层会报 "Object has not been destroyed")
        /// </summary>
        BOOL    WINAPI    onConsoleCtrl(DWORD type)
        {
            if (type != CTRL_CLOSE_EVENT && type != CTRL_C_EVENT && type != CTRL_BREAK_EVENT)
                return  FALSE;
            if (g_renderWnd != nullptr)
                PostMessageA(g_renderWnd,WM_CLOSE,0,0);
            if (g_cleaned != nullptr)
                WaitForSingleObject(g_cleaned,g_waitMs);
            return  TRUE;
        }
    }
#endif

namespace   FE
{
    void    FEEditorShutdown::install(void* nativeWindow,uint32 waitMs)
    {
#if FE_PLATFORM == FE_PLATFORM_WIN32
        g_renderWnd =   (HWND)nativeWindow;
        g_waitMs    =   DWORD(waitMs);
        if (g_cleaned == nullptr)
            g_cleaned   =   CreateEventA(nullptr,TRUE,FALSE,nullptr);
        SetConsoleCtrlHandler(onConsoleCtrl,TRUE);
#else
        /// 其他平台由各自窗口系统负责关闭流程,这里暂无控制台拦截
        (void)nativeWindow;
        (void)waitMs;
#endif
    }

    void    FEEditorShutdown::requestClose(void* nativeWindow)
    {
#if FE_PLATFORM == FE_PLATFORM_WIN32
        if (nativeWindow != nullptr)
            PostMessageA((HWND)nativeWindow,WM_CLOSE,0,0);
#else
        (void)nativeWindow;
#endif
    }

    void    FEEditorShutdown::notifyCleanupDone()
    {
#if FE_PLATFORM == FE_PLATFORM_WIN32
        if (g_cleaned != nullptr)
        {
            SetEvent(g_cleaned);
            CloseHandle(g_cleaned);
            g_cleaned   =   nullptr;
        }
#endif
    }
}
