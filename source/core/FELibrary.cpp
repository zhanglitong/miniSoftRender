#include    "../inc/FELibrary.hpp"

#if FE_PLATFORM == FE_PLATFORM_WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include    <windows.h>
#else
    #include    <dlfcn.h>
#endif

namespace   FE
{
    FELibrary::FELibrary()
    {}

    FELibrary::~FELibrary()
    {}

    bool    FELibrary::load(const char* path)
    {
        unload();
        if (path == nullptr || path[0] == '\0')
            return  false;
        _path   =   path;
#if FE_PLATFORM == FE_PLATFORM_WIN32
        _location   =   (void*)LoadLibraryA(path);
#else
        /// Linux/Android/macOS 统一走 dlopen;RTLD_GLOBAL 便于插件间符号互见
        _location   =   dlopen(path,RTLD_LAZY | RTLD_GLOBAL);
#endif
        return  _location != nullptr;
    }

    bool    FELibrary::unload()
    {
        if (_location == nullptr)
            return  false;
        bool    result  =   false;
#if FE_PLATFORM == FE_PLATFORM_WIN32
        result      =   FreeLibrary((HMODULE)_location) != 0;
#else
        result      =   dlclose(_location) == 0;
#endif
        _location   =   nullptr;
        _path.clear();
        return  result;
    }

    void*   FELibrary::getFunction(const char* funName) const
    {
        if (_location == nullptr || funName == nullptr)
            return  nullptr;
#if FE_PLATFORM == FE_PLATFORM_WIN32
        return  (void*)GetProcAddress((HMODULE)_location,funName);
#else
        return  dlsym(_location,funName);
#endif
    }
}
