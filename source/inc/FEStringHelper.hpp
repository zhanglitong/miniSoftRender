#pragma     once

#include    <algorithm>
#include    "FEDefine.h"

namespace   FE
{
    /// <summary>
    /// 字符串帮助类，提供字符串操作的静态方法
    /// 编码转换相关接口见 FEEncoding
    /// </summary>
    class    FEStringHelper
    {
    public:
        /// <summary>
        /// 按分隔符切分字符串
        /// </summary>
        /// <param name="str">源字符串</param>
        /// <param name="delim">分隔符</param>
        /// <returns>切分后的子串列表</returns>
        static    Strings   split(const String& str, const char delim = ',')
        {
            if (str.empty())
                return    {};
            Strings result;
            size_t  si    =    0;
            size_t  ei    =    str.find(delim, si);
            if (ei == String::npos)
            {
                return {str};
            }
            while (ei != String::npos)
            {
                result.push_back(str.substr(si, ei - si));
                si = ei + 1;
                ei = str.find(delim, si);
            }

            if (si < str.length())
            {
                result.push_back(str.substr(si));
            }
            return result;
        }
        /// <summary>
        /// 不区分大小写的子串匹配(仅对 ASCII 字母 A-Z 做大小写归一)
        /// </summary>
        /// <param name="text">被查找的文本</param>
        /// <param name="find">查找的子串,空串视为匹配</param>
        /// <returns>text 包含 find 时返回 true</returns>
        static    bool      containsNoCase(const String& text, const String& find)
        {
            if (find.empty())
                return  true;
            if (find.size() > text.size())
                return  false;
            auto    lower   =   [](char c)
            {
                return  (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
            };
            auto    itr =   std::search(  text.begin(), text.end()
                                        , find.begin(), find.end()
                                        , [&](char lhs, char rhs)
                                        {
                                            return  lower(lhs) == lower(rhs);
                                        });
            return  itr != text.end();
        }
    };
}
