#pragma     once

#include    "FEDefine.h"

namespace   FE
{
    /// <summary>
    /// 文本编码转换:各平台代码页/字符集差异全部封装在 .cpp,
    /// 头文件不包含任何平台头文件
    /// </summary>
    class   FE_API  FEEncoding
    {
    public:
        /// <summary>
        /// 将 ANSI/本地代码页字节转换为 UTF-8。
        /// Windows 下先按 codePage 严格转换,失败时回退系统 ANSI 代码页;
        /// POSIX 下通过 iconv 转换(GBK/BIG5/SJIS/EUC-KR/CP1252 等)
        /// </summary>
        /// <param name="data">原始字节</param>
        /// <param name="size">字节数</param>
        /// <param name="codePage">代码页,默认 936(中文 GBK)</param>
        /// <returns>UTF-8 字符串;转换失败返回空串</returns>
        static  String  ansiToUtf8(const void* data,size_t size,uint codePage = 936);
    };
}
