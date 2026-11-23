#include    "FEEncoding.hpp"

#include    <string>

#if FE_PLATFORM == FE_PLATFORM_WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include    <windows.h>
#else
    #include    <iconv.h>
    #include    <cerrno>
#endif

namespace   FE
{
#if FE_PLATFORM != FE_PLATFORM_WIN32
    namespace
    {
        /// <summary>
        /// 代码页 -> iconv 编码名。仅列出工程会用到的字符集,
        /// 返回 nullptr 表示不支持
        /// </summary>
        const   char*   iconvName(uint codePage)
        {
            switch (codePage)
            {
            case 936:   return  "GBK";         ///< 中文 ANSI
            case 950:   return  "BIG5";        ///< 繁体中文
            case 932:   return  "SHIFT_JIS";   ///< 日文
            case 949:   return  "EUC-KR";      ///< 韩文
            case 1252:  return  "CP1252";      ///< 西欧
            default:    return  nullptr;
            }
        }
    }
#endif

    String  FEEncoding::ansiToUtf8(const void* data,size_t size,uint codePage)
    {
        if (data == nullptr || size == 0)
            return  {};
#if FE_PLATFORM == FE_PLATFORM_WIN32
        const   int     srcLen  =   int(size);
        UINT    cp              =   UINT(codePage);
        int     wideLen         =   MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,
                                                        (const char*)data,srcLen,nullptr,0);
        if (wideLen <= 0)
        {
            /// 非法代码页字节时退回系统 ANSI 代码页
            cp          =   CP_ACP;
            wideLen     =   MultiByteToWideChar(cp,0,(const char*)data,srcLen,nullptr,0);
        }
        if (wideLen <= 0)
            return  {};
        std::wstring    wide(size_t(wideLen),L'\0');
        MultiByteToWideChar(cp,0,(const char*)data,srcLen,&wide[0],wideLen);
        const   int     utf8Len =   WideCharToMultiByte(CP_UTF8,0,wide.c_str(),wideLen,
                                                        nullptr,0,nullptr,nullptr);
        if (utf8Len <= 0)
            return  {};
        String  utf8(size_t(utf8Len),'\0');
        WideCharToMultiByte(CP_UTF8,0,wide.c_str(),wideLen,&utf8[0],utf8Len,nullptr,nullptr);
        return  utf8;
#else
        const   char*   from    =   iconvName(codePage);
        if (from == nullptr)
            return  {};
        iconv_t cd  =   iconv_open("UTF-8",from);
        if (cd == (iconv_t)-1)
            return  {};
        /// 最坏情况下每个源字节对应一个 UTF-8 字节,再留 4 字节终止空间
        std::string out(size * 4 + 4,'\0');
#if defined __APPLE__
        const   char*   src     =   (const char*)data;
#else
        char*           src     =   (char*)data;
#endif
        size_t  srcLeft     =   size;
        char*   dst         =   &out[0];
        size_t  dstLeft     =   out.size();
        const   size_t  result  =   iconv(cd,&src,&srcLeft,&dst,&dstLeft);
        iconv_close(cd);
        if (result == (size_t)-1 || srcLeft != 0)
            return  {};
        out.resize(out.size() - dstLeft);
        return  out;
#endif
    }
}
