#pragma     once

#include	<stdio.h>
#include	<string>
#include	<vector>
#include	<mutex>

/// <summary>
/// 以 store 模式(只存储、不压缩)直接写入 zip 文件的工具类
/// </summary>
class FEZipStore
{
public:
    FEZipStore();
    ~FEZipStore();

    FEZipStore(const FEZipStore&)               =   delete;
    FEZipStore& operator=(const FEZipStore&)    =   delete;

    /// <summary>
    /// 创建 zip 文件
    /// </summary>
    /// <param name="zipPath">zip 文件全路径</param>
    /// <returns>成功返回 true</returns>
    bool    open(const std::string& zipPath);

    /// <summary>
    /// 追加一个文件到 zip(store 模式，多线程安全)
    /// </summary>
    /// <param name="name">zip 内的相对路径，使用 / 分隔</param>
    /// <param name="pData">文件数据</param>
    /// <param name="nSize">数据字节数</param>
    /// <returns>成功返回 true</returns>
    bool    addFile(const std::string& name, const unsigned char* pData, size_t nSize);

    /// <summary>
    /// 写入中央目录并关闭 zip 文件
    /// </summary>
    /// <returns>成功返回 true</returns>
    bool    close();

    /// <summary>
    /// zip 文件路径
    /// </summary>
    /// <returns>zip 文件全路径</returns>
    const std::string&  path() const { return _path; }

private:
    struct Entry
    {
        std::string         _name;
        unsigned long       _crc;
        size_t              _size;
        unsigned long long  _offset;
    };
    using Entries   =   std::vector<Entry>;

    /// <summary>
    /// 写入本地文件头
    /// </summary>
    /// <param name="entry">文件项</param>
    /// <returns>成功返回 true</returns>
    bool    writeLocalHeader(const Entry& entry);

    std::string         _path;
    FILE*               _pFile      =   nullptr;
    Entries             _entries;
    unsigned long long  _offset     =   0;
    std::mutex          _mutex;
};
