#pragma     once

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
            size_t    si    =    0;
            size_t    ei    =    str.find(delim, si);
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
    };
}
