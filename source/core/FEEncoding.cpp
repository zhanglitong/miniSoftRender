#include    "FEEncoding.hpp"
#include    "FEGBKTable.hpp"

#include    <string>
#include    <unordered_map>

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

    WString FEEncoding::utf8ToWide(const String& str)
    {
        WString    out;
        out.reserve(str.size());

        for (size_t i = 0; i < str.size();)
        {
            const uint8        c    =    static_cast<uint8>(str[i]);
            uint32    cp    =    0;
            size_t    len    =    0;

            if (c <= 0x7F)                { cp = c;            len = 1; }
            else if ((c & 0xE0) == 0xC0)    { cp = c & 0x1F;    len = 2; }
            else if ((c & 0xF0) == 0xE0)    { cp = c & 0x0F;    len = 3; }
            else if ((c & 0xF8) == 0xF0)    { cp = c & 0x07;    len = 4; }
            else
            {
                ++i;    // 非法首字节，跳过
                continue;
            }

            if (i + len > str.size())
            {
                ++i;    // 序列被截断，跳过
                continue;
            }

            bool    valid    =    true;
            for (size_t k = 1; k < len; ++k)
            {
                const uint8    cc    =    static_cast<uint8>(str[i + k]);
                if ((cc & 0xC0) != 0x80)
                {
                    valid    =    false;
                    break;
                }
                cp    =    (cp << 6) | (cc & 0x3F);
            }

            // 非法续字节 / 过长编码 / 越界 / 代理区码点均视为非法
            if (!valid || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)
                || (len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000))
            {
                ++i;
                continue;
            }

            if (sizeof(wchar_t) == 2 && cp > 0xFFFF)
            {
                // UTF-16：编码为代理对
                cp    -=    0x10000;
                out.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
                out.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
            }
            else
            {
                out.push_back(static_cast<wchar_t>(cp));
            }
            i    +=    len;
        }
        return out;
    }

    String  FEEncoding::wideToUTF8(const WString& wstr)
    {
        String    out;
        out.reserve(wstr.size() * 2);

        for (size_t i = 0; i < wstr.size(); ++i)
        {
            uint32    cp    =    static_cast<uint32>(wstr[i]);

            if constexpr(sizeof(wchar_t) == 2)
            {
                // UTF-16：处理代理对（surrogate pair）
                if (cp >= 0xD800 && cp <= 0xDBFF)
                {
                    // 高位代理，需要与下一个低位代理组合
                    if (i + 1 < wstr.size())
                    {
                        uint32    low    =    static_cast<uint32>(wstr[i + 1]);
                        if (low >= 0xDC00 && low <= 0xDFFF)
                        {
                            cp    =    0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                            ++i;    // 消耗了下一个 wchar_t
                        }
                        else
                        {
                            continue;    // 非法代理对，跳过
                        }
                    }
                    else
                    {
                        continue;    // 孤立的高位代理，跳过
                    }
                }
                else if (cp >= 0xDC00 && cp <= 0xDFFF)
                {
                    continue;    // 孤立的低位代理，跳过
                }
            }
            // sizeof(wchar_t) == 4 时，cp 直接就是 Unicode 码点

            appendUTF8(cp, out);
        }
        return out;
    }

    WString FEEncoding::gbkToWide(const String& str)
    {
        WString     out;
        out.reserve(str.size());

        for (size_t i = 0; i < str.size(); ++i)
        {
            const uint8    c    =    static_cast<uint8>(str[i]);
            if (c < 0x80)
            {
                out.push_back(static_cast<wchar_t>(c));
                continue;
            }

            bool    decoded    =    false;
            if (c >= GBKLeadFirst && i + 1 < str.size())
            {
                const uint8    t    =    static_cast<uint8>(str[i + 1]);
                if (t >= GBKTrailFirst && t <= 0xFE && t != 0x7F)
                {
                    const uint32    index    =    static_cast<uint32>(c - GBKLeadFirst) * GBKTrailCount
                                            +    static_cast<uint32>(t - GBKTrailFirst - (t > 0x7F ? 1 : 0));
                    const uint16    uc    =    GBKToUnicodeTable[index];
                    if (uc != 0)
                    {
                        out.push_back(static_cast<wchar_t>(uc));
                        ++i;
                        decoded    =    true;
                    }
                }
            }
            if (!decoded)
                out.push_back(static_cast<wchar_t>(0xFFFD));    // 非法字节，替换为 U+FFFD
        }
        return out;
    }

    String  FEEncoding::wideToGBK(const WString& wstr)
    {
        String    out;
        out.reserve(wstr.size() * 2);

        for (size_t i = 0; i < wstr.size(); ++i)
        {
            uint32    cp    =    static_cast<uint32>(wstr[i]);
            if (sizeof(wchar_t) == 2 && cp >= 0xD800 && cp <= 0xDBFF && i + 1 < wstr.size())
            {
                const uint32    low    =    static_cast<uint32>(wstr[i + 1]);
                if (low >= 0xDC00 && low <= 0xDFFF)
                {
                    cp    =    0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    ++i;
                }
            }

            if (cp < 0x80)
            {
                out.push_back(static_cast<char>(cp));
                continue;
            }

            uint16    gbk    =    0;
            if (cp <= 0xFFFF)
            {
                const auto&    table    =    gbkEncodeTable();
                const auto    it    =    table.find(cp);
                if (it != table.end())
                    gbk    =    it->second;
            }

            if (gbk != 0)
            {
                out.push_back(static_cast<char>(gbk >> 8));
                out.push_back(static_cast<char>(gbk & 0xFF));
            }
            else
            {
                out.push_back('?');    // GBK 无法表示的字符，替换为默认字符
            }
        }
        return out;
    }

    String  FEEncoding::utf8ToGBK(const String& str)
    {
        if (str.empty())
            return {};
        return    wideToGBK(utf8ToWide(str));
    }

    String  FEEncoding::gbkToUTF8(const String& str)
    {
        if (str.empty())
            return {};
        return    wideToUTF8(gbkToWide(str));
    }

    size_t  FEEncoding::_utf8_to_utf32(const uint8 inCp[6], uint32& outUc)
    {
        const uint8 lead = inCp[0];
        size_t len = 1;
        if (!(lead & 0x80))                 len = 1;
        else if ((lead & 0xE0) == 0xC0)     len = 2;
        else if ((lead & 0xF0) == 0xE0)     len = 3;
        else if ((lead & 0xF8) == 0xF0)     len = 4;
        else if ((lead & 0xFC) == 0xF8)     len = 5;
        else if ((lead & 0xFE) == 0xFC)     len = 6;

        if (len == 1)
        {
            outUc = lead;
            return 1;
        }

        uint32 code = 0;
        switch (len)
        {
        case 2:     code = lead & 0x1F; break;
        case 3:     code = lead & 0x0F; break;
        case 4:     code = lead & 0x07; break;
        case 5:     code = lead & 0x03; break;
        default:    code = lead & 0x01; break;
        }

        for (size_t i = 1; i < len; ++i)
        {
            if ((inCp[i] & 0xC0) != 0x80)
            {
                outUc = lead;   // 非法续字节，只消耗首字节
                return 1;
            }
            code = (code << 6) | (inCp[i] & 0x3F);
        }

        outUc = code;
        return len;
    }

    size_t  FEEncoding::_utf32_to_utf8(const uint32& inUc, uint8 outCp[6])
    {
        size_t len = 1;
        if (inUc <= 0x7F)               len = 1;
        else if (inUc <= 0x7FF)         len = 2;
        else if (inUc <= 0xFFFF)        len = 3;
        else if (inUc <= 0x1FFFFF)      len = 4;
        else if (inUc <= 0x3FFFFFF)     len = 5;
        else if (inUc <= 0x7FFFFFFF)    len = 6;

        uint32 code = inUc;
        for (size_t i = len - 1; i > 0; --i)
        {
            outCp[i] = static_cast<uint8>(0x80 | (code & 0x3F));
            code >>= 6;
        }

        switch (len)
        {
        case 6:     outCp[0] = static_cast<uint8>(0xFC | (code & 0x01)); break;
        case 5:     outCp[0] = static_cast<uint8>(0xF8 | (code & 0x03)); break;
        case 4:     outCp[0] = static_cast<uint8>(0xF0 | (code & 0x07)); break;
        case 3:     outCp[0] = static_cast<uint8>(0xE0 | (code & 0x0F)); break;
        case 2:     outCp[0] = static_cast<uint8>(0xC0 | (code & 0x1F)); break;
        default:    outCp[0] = static_cast<uint8>(code & 0x7F);          break;
        }
        return len;
    }

    size_t  FEEncoding::_utf16_to_utf32(const uint16 inCp[2], uint32& outUc)
    {
        const uint32 high = inCp[0];
        const uint32 low = inCp[1];
        if (high >= 0xD800 && high <= 0xDBFF && low >= 0xDC00 && low <= 0xDFFF)
        {
            outUc = 0x10000 + ((high - 0xD800) << 10) + (low - 0xDC00);
            return 2;
        }
        outUc = high;   // 非代理对，直接返回首码元
        return 1;
    }

    size_t  FEEncoding::_utf32_to_utf16(const uint32& inUc, uint16 outCp[2])
    {
        if (inUc <= 0xFFFF)
        {
            outCp[0] = static_cast<uint16>(inUc);
            return 1;
        }

        const uint32 code = inUc - 0x10000;
        outCp[0] = static_cast<uint16>(0xD800 + (code >> 10));
        outCp[1] = static_cast<uint16>(0xDC00 + (code & 0x3FF));
        return 2;
    }

    void    FEEncoding::appendUTF8(uint32 cp, String& out)
    {
        if (cp <= 0x7F)
        {
            out.push_back(static_cast<char>(cp));
        }
        else if (cp <= 0x7FF)
        {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
        else if (cp <= 0xFFFF)
        {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
        else if (cp <= 0x10FFFF)
        {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    uint16  FEEncoding::gbkIndexToCode(uint32 index)
    {
        const uint32    lead    =    GBKLeadFirst + index / GBKTrailCount;
        const uint32    trail    =    index % GBKTrailCount;
        // 尾字节跳过非法编码 0x7F
        const uint32    code    =    GBKTrailFirst + trail + (trail >= 0x7F - GBKTrailFirst ? 1 : 0);
        return    static_cast<uint16>((lead << 8) | code);
    }

    CCodeMap& FEEncoding::gbkEncodeTable()
    {
        static const CodeMap    table   =   []()
        {
            CodeMap result;
            result.reserve(GBKTableSize);
            for (uint32 i = 0; i < GBKTableSize; ++i)
            {
                const uint16    uc    =    GBKToUnicodeTable[i];
                if (uc != 0)
                    result.emplace(uc, gbkIndexToCode(i));
            }
            return result;
        }();
        return  table;
    }
}
