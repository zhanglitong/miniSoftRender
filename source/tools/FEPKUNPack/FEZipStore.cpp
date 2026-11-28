#include	<string.h>
#include	<time.h>
#include	<array>

#include	"FEZipStore.hpp"

namespace
{
    /// <summary>
    /// 标准 CRC-32(IEEE 802.3) 查表，结果与 zlib 的 crc32 一致
    /// </summary>
    /// <returns>256 项查找表</returns>
    const std::array<unsigned long, 256>&   crcTable()
    {
        static const std::array<unsigned long, 256>    table   =   []
        {
            std::array<unsigned long, 256>  t   =   { 0 };
            for (unsigned long i = 0; i < 256; ++ i)
            {
                unsigned long   c   =   i;
                for (int k = 0; k < 8; ++ k)
                {
                    c   =   (c & 1) ? (0xEDB88320UL ^ (c >> 1)) : (c >> 1);
                }
                t[i]    =   c;
            }
            return  t;
        }();
        return  table;
    }

    /// <summary>
    /// 计算 CRC-32，替代 zlib 的 crc32(0L, data, size)
    /// </summary>
    unsigned long   crc32Of(const unsigned char* pData, size_t nSize)
    {
        const auto&     table   =   crcTable();
        unsigned long   crc     =   0xFFFFFFFFUL;
        for (size_t i = 0; i < nSize; ++ i)
        {
            crc =   table[(crc ^ pData[i]) & 0xFF] ^ (crc >> 8);
        }
        return  crc ^ 0xFFFFFFFFUL;
    }

    /// <summary>
    /// 获取当前时间的 DOS 格式日期与时间
    /// </summary>
    /// <param name="wDate">DOS 日期</param>
    /// <param name="wTime">DOS 时间</param>
    void    getDosTime(unsigned short& wDate, unsigned short& wTime)
    {
        time_t      now =   time(nullptr);
        struct tm   lt  =   { 0 };
        localtime_s(&lt, &now);
        if (lt.tm_year < 80)
        {
            /// zip 起始年份为 1980
            wDate   =   0x21;
            wTime   =   0;
            return;
        }
        wDate   =   (unsigned short)(((lt.tm_year - 80) << 9) | ((lt.tm_mon + 1) << 5) | lt.tm_mday);
        wTime   =   (unsigned short)((lt.tm_hour << 11) | (lt.tm_min << 5) | (lt.tm_sec / 2));
    }

    /// <summary>
    /// 按字节宽度把小端数值写入缓冲区
    /// </summary>
    /// <param name="pDst">目标缓冲区</param>
    /// <param name="values">各字段数值</param>
    /// <param name="widths">各字段字节数</param>
    /// <param name="nCount">字段个数</param>
    void    putFields(unsigned char* pDst, const unsigned long* values, const int* widths, int nCount)
    {
        size_t  pos =   0;
        for (int i = 0; i < nCount; ++i)
        {
            for (int j = 0; j < widths[i]; ++j)
            {
                pDst[pos++] =   (unsigned char)((values[i] >> (8 * j)) & 0xFF);
            }
        }
    }

    /// <summary>
    /// 按字节宽度把小端数值写入缓冲区(支持 64 位)
    /// </summary>
    /// <param name="pDst">目标缓冲区</param>
    /// <param name="value">数值</param>
    /// <param name="nBytes">字节数</param>
    void    putLE(unsigned char* pDst, unsigned long long value, int nBytes)
    {
        for (int i = 0; i < nBytes; ++i)
        {
            pDst[i] =   (unsigned char)((value >> (8 * i)) & 0xFF);
        }
    }
}

FEZipStore::FEZipStore()
{
}

FEZipStore::~FEZipStore()
{
    if (_pFile != nullptr)
    {
        fclose(_pFile);
        _pFile  =   nullptr;
    }
}

bool    FEZipStore::open(const std::string& zipPath)
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (_pFile != nullptr)
    {
        return  false;
    }
    errno_t err =   fopen_s(&_pFile, zipPath.c_str(), "wb");
    if (err != 0 || _pFile == nullptr)
    {
        _pFile  =   nullptr;
        return  false;
    }
    _path   =   zipPath;
    _offset =   0;
    _entries.clear();
    return  true;
}

bool    FEZipStore::writeLocalHeader(const Entry& entry)
{
    unsigned short  wDate   =   0;
    unsigned short  wTime   =   0;
    getDosTime(wDate, wTime);

    /// 本地文件头固定 30 字节
    unsigned char   header[30]  =   { 0 };
    const unsigned long     values[]    =   {
        0x04034b50                      /// 标志
        , 20                            /// 解压所需版本
        , 0                             /// 通用标志位
        , 0                             /// 压缩方法: 0 = store
        , wTime
        , wDate
        , entry._crc
        , (unsigned long)entry._size
        , (unsigned long)entry._size
        , (unsigned long)entry._name.size()
        , 0                             /// 扩展字段长度
    };
    const int               widths[]    =   { 4, 2, 2, 2, 2, 2, 4, 4, 4, 2, 2 };
    putFields(header, values, widths, (int)(sizeof(widths) / sizeof(widths[0])));

    if (fwrite(header, 1, sizeof(header), _pFile) != sizeof(header))
    {
        return  false;
    }
    if (fwrite(entry._name.data(), 1, entry._name.size(), _pFile) != entry._name.size())
    {
        return  false;
    }
    _offset +=  sizeof(header) + entry._name.size();
    return  true;
}

bool    FEZipStore::addFile(const std::string& name, const unsigned char* pData, size_t nSize)
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (   _pFile == nullptr
        || nSize > 0xFFFFFFF0ULL
        || name.size() > 0xFFFF)
    {
        return  false;
    }

    Entry   entry;
    entry._name     =   name;
    entry._crc      =   crc32Of(pData, nSize);
    entry._size     =   nSize;
    entry._offset   =   _offset;

    if (!writeLocalHeader(entry))
    {
        return  false;
    }
    if (fwrite(pData, 1, nSize, _pFile) != nSize)
    {
        return  false;
    }
    _offset +=  nSize;
    _entries.push_back(entry);
    return  true;
}

bool    FEZipStore::close()
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (_pFile == nullptr)
    {
        return  false;
    }

    unsigned short  wDate   =   0;
    unsigned short  wTime   =   0;
    getDosTime(wDate, wTime);

    /// 中央目录: 每项用 zip64 扩展字段保存 64 位的未压缩大小/压缩大小/本地头偏移
    std::vector<unsigned char>  central;
    for (const auto& entry : _entries)
    {
        /// 中央目录项固定 46 字节
        unsigned char           item[46]    =   { 0 };
        const unsigned long     values[]    =   {
            0x02014b50                      /// 标志
            , 45                            /// 制作版本(支持 zip64)
            , 45                            /// 解压所需版本(zip64)
            , 0                             /// 通用标志位
            , 0                             /// 压缩方法: 0 = store
            , wTime
            , wDate
            , entry._crc
            , 0xFFFFFFFFUL                  /// 压缩大小: 实际值在 zip64 扩展字段
            , 0xFFFFFFFFUL                  /// 未压缩大小: 实际值在 zip64 扩展字段
            , (unsigned long)entry._name.size()
            , 28                            /// 扩展字段长度
            , 0                             /// 注释长度
            , 0                             /// 起始磁盘号
            , 0                             /// 内部属性
            , 0                             /// 外部属性
            , 0xFFFFFFFFUL                  /// 本地头偏移: 实际值在 zip64 扩展字段
        };
        const int               widths[]    =   { 4, 2, 2, 2, 2, 2, 2, 4, 4, 4, 2, 2, 2, 2, 2, 4, 4 };
        putFields(item, values, widths, (int)(sizeof(widths) / sizeof(widths[0])));

        /// zip64 扩展字段(0x0001): 未压缩大小、压缩大小、本地头偏移
        unsigned char           extra[28]   =   { 0 };
        putLE(extra + 0, 0x0001ULL, 2);
        putLE(extra + 2, 24ULL, 2);
        putLE(extra + 4, (unsigned long long)entry._size, 8);
        putLE(extra + 12, (unsigned long long)entry._size, 8);
        putLE(extra + 20, entry._offset, 8);

        central.insert(central.end(), item, item + sizeof(item));
        central.insert(central.end(), entry._name.begin(), entry._name.end());
        central.insert(central.end(), extra, extra + sizeof(extra));
    }

    const unsigned long long    cdOffset    =   _offset;
    bool    bOk =   fwrite(central.data(), 1, central.size(), _pFile) == central.size();
    const unsigned long long    cdEnd       =   cdOffset + central.size();
    const unsigned long long    nEntries    =   _entries.size();

    /// zip64 中央目录结束记录(56 字节)
    unsigned char           end64[56]   =   { 0 };
    putLE(end64 + 0, 0x06064b50ULL, 4);
    putLE(end64 + 4, 44ULL, 8);                     /// 本记录后续字节数
    putLE(end64 + 12, 45ULL, 2);                    /// 制作版本
    putLE(end64 + 14, 45ULL, 2);                    /// 解压所需版本
    putLE(end64 + 16, 0ULL, 4);                     /// 当前磁盘号
    putLE(end64 + 20, 0ULL, 4);                     /// 中央目录起始磁盘号
    putLE(end64 + 24, nEntries, 8);                 /// 本磁盘条目数
    putLE(end64 + 32, nEntries, 8);                 /// 条目总数
    putLE(end64 + 40, (unsigned long long)central.size(), 8);
    putLE(end64 + 48, cdOffset, 8);

    /// zip64 结束记录定位器(20 字节)
    unsigned char           locator[20] =   { 0 };
    putLE(locator + 0, 0x07064b50ULL, 4);
    putLE(locator + 4, 0ULL, 4);                    /// zip64 结束记录所在磁盘号
    putLE(locator + 8, cdEnd, 8);                   /// zip64 结束记录偏移
    putLE(locator + 16, 1ULL, 4);                   /// 磁盘总数

    /// 传统中央目录结束记录(22 字节)，超出 32 位/16 位范围时置最大值
    unsigned char           end[22]     =   { 0 };
    putLE(end + 0, 0x06054b50ULL, 4);
    putLE(end + 4, 0ULL, 2);                        /// 当前磁盘号
    putLE(end + 6, 0ULL, 2);                        /// 中央目录起始磁盘号
    putLE(end + 8, nEntries > 0xFFFF ? 0xFFFFULL : nEntries, 2);
    putLE(end + 10, nEntries > 0xFFFF ? 0xFFFFULL : nEntries, 2);
    putLE(end + 12, central.size() > 0xFFFFFFFFULL ? 0xFFFFFFFFULL : (unsigned long long)central.size(), 4);
    putLE(end + 16, cdOffset > 0xFFFFFFFFULL ? 0xFFFFFFFFULL : cdOffset, 4);
    putLE(end + 20, 0ULL, 2);                       /// 注释长度

    if (fwrite(end64, 1, sizeof(end64), _pFile) != sizeof(end64))
    {
        bOk =   false;
    }
    if (fwrite(locator, 1, sizeof(locator), _pFile) != sizeof(locator))
    {
        bOk =   false;
    }
    if (fwrite(end, 1, sizeof(end), _pFile) != sizeof(end))
    {
        bOk =   false;
    }
    if (fflush(_pFile) != 0)
    {
        bOk =   false;
    }
    if (fclose(_pFile) != 0)
    {
        bOk =   false;
    }
    _pFile  =   nullptr;
    return  bOk;
}
