#pragma     once

#include    "FEDefine.h"

namespace   FE
{
    /// <summary>
    /// 编辑器关闭协调:UI 退出按钮与控制台关闭/Ctrl+C 统一走这里,
    /// 平台差异(SetConsoleCtrlHandler/PostMessage)封装在 .cpp
    /// </summary>
    class   FEEditorShutdown
    {
    public:
        /// <summary>
        /// 安装控制台关闭处理:收到关闭事件时请求渲染窗口关闭,
        /// 并最多等待 waitMs 让 GPU 资源释放
        /// </summary>
        /// <param name="nativeWindow">引擎窗口的原生句柄,可为 nullptr</param>
        /// <param name="waitMs">等待渲染线程清理完成的超时(毫秒)</param>
        static  void    install(void* nativeWindow,uint32 waitMs);
        /// <summary>
        /// 请求原生窗口关闭(UI 退出按钮使用)
        /// </summary>
        /// <param name="nativeWindow">引擎窗口的原生句柄</param>
        static  void    requestClose(void* nativeWindow);
        /// <summary>
        /// 渲染循环结束后通知清理完成,控制台处理线程不再等待
        /// </summary>
        static  void    notifyCleanupDone();
    };
}
