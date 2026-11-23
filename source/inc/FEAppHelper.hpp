#pragma     once
#include    "FEApp.hpp"

/// 平台实现头文件只在对应平台包含,避免 windows.h 等平台头污染通用头
#if     FE_PLATFORM == FE_PLATFORM_WIN32
#include    "platform/FEWinApp.hpp"
#endif

namespace   FE
{
    class   FEAppHelper
    {
    public:
      static    App     create(FEContext& ctx,const FEApp::CreateInfo& setting)
      {
#if     FE_PLATFORM == FE_PLATFORM_WIN32
            App     app     =   new FEWinApp(ctx);
            if (!app->setup(setting))
                return  nullptr;
            else
                return  app;
#else
        static_assert(false,"FEAppHelper: current platform app implementation is missing");
#endif
      }
    };
}
