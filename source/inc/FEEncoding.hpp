#pragma     once

#include    "FEDefine.h"

namespace   FE
{
    /// <summary>
    /// 宽字符字符串(Windows 下为 UTF-16,Linux/macOS 下为 UTF-32)
    /// </summary>
    using   WString     =    std::wstring;
    /// <summary>
    /// Unicode 码点 -> GBK 双字节编码的映射表
    /// </summary>
    using   CodeMap     =    std::unordered_map<uint32, uint16>;
    /// <summary>
    /// 只读的 CodeMap
    /// </summary>
    using   CCodeMap    =    const   std::unordered_map<uint32, uint16>;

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

        /// <summary>
        /// 将 UTF-8 string 解码为 Unicode（Windows 下 WString 存放 UTF-16）
        /// </summary>
        /// <param name="str">UTF-8 字符串</param>
        /// <returns>Unicode 字符串</returns>
        static  WString utf8ToWide(const String& str);
        /// <summary>
        /// 将 wstring 转换为 UTF-8 string
        /// wchar_t 在 Windows 下为 2 字节（UTF-16），在 Linux/macOS 下为 4 字节（UTF-32）
        /// </summary>
        /// <param name="wstr">Unicode 字符串</param>
        /// <returns>UTF-8 字符串</returns>
        static  String  wideToUTF8(const WString& wstr);
        /// <summary>
        /// 将 GBK 字符串解码为 Unicode，非法字节替换为 U+FFFD
        /// </summary>
        /// <param name="str">GBK 字符串</param>
        /// <returns>Unicode 字符串</returns>
        static  WString gbkToWide(const String& str);
        /// <summary>
        /// 将 Unicode 字符串编码为 GBK，无法表示的字符替换为 '?'
        /// </summary>
        /// <param name="wstr">Unicode 字符串</param>
        /// <returns>GBK 字符串</returns>
        static  String  wideToGBK(const WString& wstr);
        /// <summary>
        /// 将 UTF-8 字符串转换为 GBK
        /// </summary>
        /// <param name="str">UTF-8 字符串</param>
        /// <returns>GBK 字符串</returns>
        static  String  utf8ToGBK(const String& str);
        /// <summary>
        /// 将 GBK 字符串转换为 UTF-8
        /// </summary>
        /// <param name="str">GBK 字符串</param>
        /// <returns>UTF-8 字符串</returns>
        static  String  gbkToUTF8(const String& str);

        /// <summary>
        /// 将单个 UTF-8 字符序列解码为 Unicode 码点
        /// </summary>
        /// <param name="inCp">UTF-8 字节序列（至少可读 6 字节）</param>
        /// <param name="outUc">输出的 Unicode 码点</param>
        /// <returns>消耗的字节数（1~6）；遇到非法续字节时只消耗 1 字节</returns>
        static  size_t  _utf8_to_utf32(const uint8 inCp[6], uint32& outUc);
        /// <summary>
        /// 将单个 Unicode 码点编码为 UTF-8 字符序列
        /// </summary>
        /// <param name="inUc">输入的 Unicode 码点</param>
        /// <param name="outCp">输出的 UTF-8 字节序列（至少可写 6 字节）</param>
        /// <returns>写入的字节数（1~6）</returns>
        static  size_t  _utf32_to_utf8(const uint32& inUc, uint8 outCp[6]);
        /// <summary>
        /// 将单个 UTF-16 字符序列解码为 Unicode 码点
        /// </summary>
        /// <param name="inCp">UTF-16 码元序列（至少可读 2 个码元）</param>
        /// <param name="outUc">输出的 Unicode 码点</param>
        /// <returns>消耗的码元数（2 为代理对，否则为 1）</returns>
        static  size_t  _utf16_to_utf32(const uint16 inCp[2], uint32& outUc);
        /// <summary>
        /// 将单个 Unicode 码点编码为 UTF-16 字符序列
        /// </summary>
        /// <param name="inUc">输入的 Unicode 码点</param>
        /// <param name="outCp">输出的 UTF-16 码元序列（至少可写 2 个码元）</param>
        /// <returns>写入的码元数（2 为代理对，否则为 1）</returns>
        static  size_t  _utf32_to_utf16(const uint32& inUc, uint16 outCp[2]);
        /// <summary>
        /// 将单个 Unicode 码点编码为 UTF-8，追加到 out
        /// </summary>
        /// <param name="cp">Unicode 码点</param>
        /// <param name="out">输出的 UTF-8 字符串</param>
        static  void    appendUTF8(uint32 cp, String& out);
        /// <summary>
        /// 由 GBK 映射表索引还原出双字节编码
        /// </summary>
        /// <param name="index">映射表中的索引</param>
        /// <returns>GBK 双字节编码</returns>
        static  uint16  gbkIndexToCode(uint32 index);
        /// <summary>
        /// Unicode -> GBK 反查表，首次使用时由正向映射表构建
        /// </summary>
        /// <returns>Unicode 到 GBK 的映射表</returns>
        static  CCodeMap&   gbkEncodeTable();
    };
}
