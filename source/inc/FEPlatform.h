#pragma     once

#include    <stdlib.h>
#include    <stdio.h>
#include    <errno.h>

#define     FE_PLATFORM_UNKNOWN   0
#define     FE_PLATFORM_WIN32     1
#define     FE_PLATFORM_LINUX     2
#define     FE_PLATFORM_ANDROID   3
#define     FE_PLATFORM_MACOS     4

/// 平台识别统一使用标准预定义宏(__linux__/__APPLE__/__ANDROID__):
/// 业务代码只判断 FE_PLATFORM,不再直接使用 _WIN32 等编译器/平台宏
#if defined _WIN32 || defined _WIN64 || defined WIN32
    #define FE_PLATFORM     FE_PLATFORM_WIN32
#elif defined __ANDROID__ || defined _ANDROID_
    #define FE_PLATFORM     FE_PLATFORM_ANDROID
#elif defined __APPLE__
    #define FE_PLATFORM     FE_PLATFORM_MACOS
#elif defined __linux__ || defined _LINUX_ || defined LINUX
    #define FE_PLATFORM     FE_PLATFORM_LINUX
#else
    #define FE_PLATFORM     FE_PLATFORM_UNKNOWN
#endif

/// 非 Windows 平台的 CRT 差异统一在此收口,
/// 业务代码继续使用 _fseeki64/_stricmp 等名称,不再各自条件编译
#if FE_PLATFORM != FE_PLATFORM_WIN32
    #include    <strings.h>

    /// fseeko/ftello 在 POSIX 下即为 64 位偏移(macOS/Linux/Android)
    #define     _fseeki64       fseeko
    #define     _ftelli64       ftello

    /// snprintf 与 Windows 的 sprintf_s(buf,size,fmt,...) 参数形态一致,且同样带长度限制
    #define     sprintf_s       snprintf
    /// sscanf_s 在本仓库中只用于纯数值格式(无 %s),与 sscanf 等价
    #define     sscanf_s        sscanf

    /// MSVC 的 fopen_s(FILE**, const char*, const char*)
    inline int  fopen_s(FILE** ppFile, const char* filename, const char* mode)
    {
        if (ppFile == nullptr)
            return  1;
        *ppFile =   ::fopen(filename, mode);
        return  *ppFile ? 0 : errno;
    }

    /// MSVC 的 strncpy_s(char (&dest)[N], const char* src, size_t count) 模板重载:
    /// 最多复制 count 字符并保证 N 字节数组以 '\0' 结尾
    template<size_t N>
    inline int  strncpy_s(char (&dest)[N], const char* src, size_t count)
    {
        if (dest == nullptr || src == nullptr || N == 0)
            return  1;
        size_t  n   =   count < N - 1 ? count : N - 1;
        size_t  i   =   0;
        for (; i < n && src[i] != '\0'; ++i)
            dest[i] =   src[i];
        dest[i] =   '\0';
        return  0;
    }

    #define     _stricmp        strcasecmp
    #define     stricmp         strcasecmp
    #define     strnicmp        strncasecmp
    #define     _strnicmp       strncasecmp
    #define     _strcmpi        strcmp
#endif
