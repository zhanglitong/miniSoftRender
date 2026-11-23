#include    "FEViewerPlatform.hpp"

#include    "FEStringHelper.hpp"

#include    <string>

#if FE_PLATFORM == FE_PLATFORM_WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include    <windows.h>
    #include    <shellapi.h>
    #include    <shlobj.h>

    namespace
    {
        /// <summary>
        /// 取当前可执行文件的完整路径
        /// </summary>
        std::wstring    executablePath()
        {
            wchar_t buffer[MAX_PATH * 2] =   {};
            DWORD   len =   GetModuleFileNameW(nullptr,buffer,DWORD(sizeof(buffer) / sizeof(buffer[0])));
            return  std::wstring(buffer,len);
        }

        /// <summary>
        /// 写入一个 HKCU 字符串值
        /// </summary>
        bool    setRegistryString(HKEY root,const wchar_t* subKey,
                                  const wchar_t* valueName,const std::wstring& value)
        {
            HKEY    key =   nullptr;
            if (RegCreateKeyExW(root,subKey,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr) != ERROR_SUCCESS)
                return  false;
            const   LONG    result  =   RegSetValueExW(key,valueName,0,REG_SZ,
                reinterpret_cast<const BYTE*>(value.c_str()),
                DWORD((value.size() + 1) * sizeof(wchar_t)));
            RegCloseKey(key);
            return  result == ERROR_SUCCESS;
        }

        /// <summary>
        /// 把 .fepj 关联到当前 FEViewer.exe(HKEY_CURRENT_USER,不需要管理员权限)
        /// </summary>
        bool    registerFepjAssociation()
        {
            const   std::wstring    exe     =   executablePath();
            const   std::wstring    command =   L"\"" + exe + L"\" \"%1\"";
            const   std::wstring    icon    =   L"\"" + exe + L"\",0";
            bool    ok  =   true;
            ok  =   setRegistryString(HKEY_CURRENT_USER,L"Software\\Classes\\.fepj",nullptr,L"FEViewer.fepj") && ok;
            ok  =   setRegistryString(HKEY_CURRENT_USER,L"Software\\Classes\\FEViewer.fepj",nullptr,L"FEPJ Scene") && ok;
            ok  =   setRegistryString(HKEY_CURRENT_USER,L"Software\\Classes\\FEViewer.fepj\\DefaultIcon",nullptr,icon) && ok;
            ok  =   setRegistryString(HKEY_CURRENT_USER,L"Software\\Classes\\FEViewer.fepj\\shell\\open\\command",nullptr,command) && ok;
            SHChangeNotify(SHCNE_ASSOCCHANGED,SHCNF_IDLIST,nullptr,nullptr);
            return  ok;
        }

        /// <summary>
        /// 删除 .fepj 关联
        /// </summary>
        bool    unregisterFepjAssociation()
        {
            RegDeleteTreeW(HKEY_CURRENT_USER,L"Software\\Classes\\FEViewer.fepj");
            RegDeleteKeyW (HKEY_CURRENT_USER,L"Software\\Classes\\.fepj");
            SHChangeNotify(SHCNE_ASSOCCHANGED,SHCNF_IDLIST,nullptr,nullptr);
            return  true;
        }
    }
#endif

namespace   FE
{
    Strings FEViewerPlatform::commandLineArgs(int argc,char** argv)
    {
        Strings args;
#if FE_PLATFORM == FE_PLATFORM_WIN32
        int     wargc   =   0;
        LPWSTR* wargv   =   CommandLineToArgvW(GetCommandLineW(),&wargc);
        if (wargv != nullptr)
        {
            for (int i = 1; i < wargc; ++i)
                args.push_back(FEStringHelper::wideToUTF8(wargv[i]));
            LocalFree(wargv);
        }
        if (!args.empty())
            return  args;
#endif
        for (int i = 1; i < argc; ++i)
            args.push_back(argv[i]);
        return  args;
    }

    bool    FEViewerPlatform::setFepjAssociation(bool install)
    {
#if FE_PLATFORM == FE_PLATFORM_WIN32
        return  install ? registerFepjAssociation() : unregisterFepjAssociation();
#else
        /// 文件关联注册表是 Windows 专有能力,其他平台暂不支持
        (void)install;
        return  false;
#endif
    }
}
