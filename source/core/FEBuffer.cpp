
#include    "../inc/FEBuffer.hpp"
#include    "../inc/FEAssetsMgr.h"
#include    "../inc/FEContext.hpp"
#include    "../inc/stream/FEReader.hpp"
#include    "../inc/stream/FEReaderFile.hpp"

namespace   FE
{
    /// <summary>
    /// 直接读取磁盘文件(不查内嵌资源)
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    /// <param name="fileName">磁盘文件路径</param>
    /// <param name="mode">打开模式</param>
    /// <returns>读取到的缓冲区;打开或读取失败时为空</returns>
    static  Buffer  loadDisk(FEContext& ctx,const char* fileName,const char* mode)
    {
        FEReaderFile    reader(ctx,fileName,mode);
        if (!reader.isValid())
            return  nullptr;
        auto        len     =   reader.length();
        Buffer      buf     =   new FEBuffer(ctx);
        auto&       cInf    =   buf->cInfo();
        cInf._buffer.resize(len);
        reader.readBuffer(cInf._buffer.data(),len);
        reader.close();
        return      buf;
    }

    Buffer     FEBuffer::loadFile(FEContext& ctx,const char* fileName,const char* mode)
    {
        if (fileName == nullptr)
            return  nullptr;
        auto&   assets  =   FEAssetsMgr::instance();
        /// 换算内嵌资源 key:":/xxx" 直接取相对路径,其余路径按资源根目录换算;
        /// 不属于资源根目录的路径(工程文件、用户贴图等)只读磁盘
        PCSTR   key =   nullptr;
        String  relative;
        if (fileName[0] == ':' && fileName[1] == '/')
        {
            key =   fileName + 2;
        }
        else
        {
            /// 未配置资源根目录时 getRelPath 会原样返回入参,这种情况视为不属于资源目录
            const   char*   rel =   assets.getRelPath(fileName);
            if (rel != nullptr && rel[0] != '\0' && strcmp(rel,fileName) != 0)
            {
                relative    =   rel;
                key         =   relative.c_str();
            }
        }
        if (key == nullptr)
            return  loadDisk(ctx,fileName,mode);
        /// 资源 key 存在两种约定(带 "data/" 前缀与不带),两种都先查一遍内嵌资源
        Buffer  buf =   assets.queryBuffer(key);
        if (buf == nullptr && strncmp(key,"data/",5) == 0)
            buf =   assets.queryBuffer(key + 5);
        if (buf != nullptr)
            return  buf;
        /// 资源文件里没有:回落到磁盘同名文件;未配置资源根目录时无从回落
        if (ctx.resourcePath().empty())
            return  nullptr;
        const   String  disk    =   (strncmp(key,"data/",5) == 0)
                                ?   ctx.resourcePath() + "/" + key
                                :   ctx.resourcePath() + "/data/" + key;
        return  loadDisk(ctx,disk.c_str(),mode);
    }

    String      FEBuffer::toString(const uint8* p,size_t length) 
    {
        if (p == nullptr || length == 0)
            return  {};
        String  text;
        text.reserve(length * 3);
        for (size_t i = 0; i < length; ++i)
        {
            if (i)
                text += ',';
            text +=  std::to_string(uint32(p[i]));
        }
        return  text;
    }

    String      FEBuffer::toHexString(const uint8* p,size_t length) 
    {
        if (p == nullptr || length == 0)
            return  {};
        static  const   char    digits[]    =   "0123456789abcdef";
        String  text;
        text.resize(length * 2);
        for (size_t i = 0; i < length; ++i)
        {
            text[i * 2]     =   digits[(p[i] >> 4) & 0x0F];
            text[i * 2 + 1] =   digits[p[i] & 0x0F];
        }
        return  text;
    }

    String      FEBuffer::toBase64(const uint8* p,size_t length) 
    {
        if (p == nullptr || length == 0)
            return  {};
        static  const   char    table[] =   "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        String  text;
        text.reserve(((length + 2) / 3) * 4);

        /// 每 3 字节一组, 输出 4 个 Base64 字符
        const   size_t  full    =   length / 3;
        for (size_t i = 0; i < full; ++i)
        {
            const   size_t  pos =   i * 3;
            const   uint32  v   =   (uint32(p[pos]) << 16)
                                 |  (uint32(p[pos + 1]) << 8)
                                 |   uint32(p[pos + 2]);
            text += table[(v >> 18) & 0x3F];
            text += table[(v >> 12) & 0x3F];
            text += table[(v >> 6)  & 0x3F];
            text += table[v & 0x3F];
        }

        /// 尾部不足 3 字节时补 '='
        const   size_t  rest    =   length % 3;
        if (rest == 1)
        {
            const   uint32  v   =   uint32(p[full * 3]) << 16;
            text += table[(v >> 18) & 0x3F];
            text += table[(v >> 12) & 0x3F];
            text += "==";
        }
        else if (rest == 2)
        {
            const   uint32  v   =   (uint32(p[full * 3]) << 16)
                                 |  (uint32(p[full * 3 + 1]) << 8);
            text += table[(v >> 18) & 0x3F];
            text += table[(v >> 12) & 0x3F];
            text += table[(v >> 6)  & 0x3F];
            text += '=';
        }
        return  text;
    }

    uint8s      FEBuffer::fromString(const String& str) 
    {
        /// 每个字节至少占用一个数字字符, 文本长度即为字节数的安全上界
        uint8s  bytes(str.size());
        bytes.resize(fromString(str,bytes.data(),bytes.size()));
        return  bytes;
    }

    uint8s      FEBuffer::fromHexString(const String& hexStr) 
    {
        /// 两个十六进制字符组成一个字节
        uint8s  bytes(hexStr.size() / 2);
        bytes.resize(fromHexString(hexStr,bytes.data(),bytes.size()));
        return  bytes;
    }

    uint8s      FEBuffer::fromBase64(const String& base64) 
    {
        /// 每 4 个 Base64 字符最多还原 3 个字节
        uint8s  bytes((base64.size() * 3 + 3) / 4);
        bytes.resize(fromBase64(base64,bytes.data(),bytes.size()));
        return  bytes;
    }

    size_t      FEBuffer::fromString(const String& str,uint8* pOut,size_t length) 
    {
        if (pOut == nullptr || length == 0)
            return  0;
        size_t  written =   0;
        uint32  value   =   0;
        bool    hasDigit=   false;
        for (char ch : str)
        {
            /// 连续数字组成一个数值, 逗号/空白等任意分隔符结束当前数值
            if (ch >= '0' && ch <= '9')
            {
                value       =   value * 10 + uint32(ch - '0');
                hasDigit    =   true;
            }
            else
            {
                if (hasDigit)
                {
                    pOut[written++] =   uint8(value);
                    if (written >= length)
                        return  written;
                }
                value       =   0;
                hasDigit    =   false;
            }
        }
        if (hasDigit && written < length)
            pOut[written++] =   uint8(value);
        return  written;
    }

    size_t      FEBuffer::fromHexString(const String& str,uint8* pOut,size_t length) 
    {
        if (pOut == nullptr || length == 0)
            return  0;
        size_t  written =   0;
        int     high    =   -1;
        for (char ch : str)
        {
            /// 单个字符转半字节, 非十六进制字符直接跳过
            int     v   =   -1;
            if      (ch >= '0' && ch <= '9')    v   =   ch - '0';
            else if (ch >= 'a' && ch <= 'f')    v   =   ch - 'a' + 10;
            else if (ch >= 'A' && ch <= 'F')    v   =   ch - 'A' + 10;
            if (v < 0)
                continue;
            /// 每两字符拼成一个字节, 高位在前
            if (high < 0)
                high    =   v;
            else
            {
                pOut[written++] =   uint8((high << 4) | v);
                high    =   -1;
                if (written >= length)
                    return  written;
            }
        }
        return  written;
    }

    size_t      FEBuffer::fromBase64(const String& str,uint8* pOut,size_t length) 
    {
        if (pOut == nullptr || length == 0)
            return  0;
        static  const   char    table[] =   "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        size_t  written =   0;
        uint32  bits    =   0;
        uint32  count   =   0;
        for (char ch : str)
        {
            /// '=' 是补齐符, 之后不再有有效数据
            if (ch == '=' || ch == 0)
                break;
            const   char*   p   =   strchr(table,ch);
            if (p == nullptr)
                continue;   /// 空白与非法字符跳过
            bits    =   (bits << 6) | uint32(p - table);
            count   +=  6;
            /// 凑满 8 位输出一个字节, 并丢弃已消费的高位
            if (count >= 8)
            {
                count   -=  8;
                pOut[written++] =   uint8((bits >> count) & 0xFF);
                bits    &=  (1u << count) - 1;
                if (written >= length)
                    return  written;
            }
        }
        return  written;
    }
}
