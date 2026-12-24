#pragma     once
#include    "FEApp.hpp"

/// 平台实现头文件只在对应平台包含,避免 windows.h 等平台头污染通用头
#if     FE_PLATFORM == FE_PLATFORM_WIN32
#include    "platform/FEWinApp.hpp"
#endif

namespace   FE
{
    /// <summary>
    /// 应用创建助手:按当前平台选择具体的 FEApp 实现并完成初始化
    /// </summary>
    class   FEAppHelper
    {
    public:
        /// <summary>
        /// 创建并初始化当前平台的应用对象
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="setting">应用创建参数</param>
        /// <returns>创建成功的应用;初始化失败或平台无实现时返回 nullptr</returns>
      static    App     create(FEContext& ctx,const FEApp::CreateInfo& setting)
      {
#if     FE_PLATFORM == FE_PLATFORM_WIN32
            App     app     =   new FEWinApp(ctx);
            if (!app->setup(setting))
                return  nullptr;
            else
                return  app;
#else
        // Linux/WSL2 暂无窗口 App 实现；headless 工具与测试不依赖 FEApp，
        // 由调用方自行创建 FEContext / FEDevice，这里返回 nullptr 以保持编译通过
        (void)ctx;
        (void)setting;
        return  nullptr;
#endif
      }
    };
}
