
#include    <string.h>
#include    <stdlib.h>
#include    <algorithm>
#include    <filesystem>

#include    "../../../../inc/fileFormat/db/fepk/FETilePackage.hpp"
#include    "../../../../inc/fileFormat/db/fepk/FEProjection3DWGS84.hpp"
#include    "../../../../inc/fileFormat/db/fepk/FEProjection2DMercator.hpp"
#include    "../../../../inc/FEMutex.hpp"
#include    "../../../../inc/FETimestamp.hpp"

/// fopen() 打开方式说明
/// r     以只读方式打开文件,该文件必须存在
/// r+    以读/写方式打开文件,该文件必须存在
/// rb+   以读/写方式打开一个二进制文件,只允许读/写数据
/// w     打开只写文件,若文件存在则长度清 0,若不存在则创建
/// w+    打开可读/写文件,若文件存在则长度清 0,若不存在则创建
/// a     以附加方式打开只写文件,不存在则创建,写入数据追加到文件尾
/// a+    以附加方式打开可读/写文件,不存在则创建,写入数据追加到文件尾
/// wb+   以读/写方式打开或建立一个二进制文件

namespace   FE
{
    /// <summary>
    /// 取文件名称(去掉目录部分)
    /// </summary>
    static  const char* fileNameOnly(const char* path)
    {
        if (path == nullptr)
        {
            return  "";
        }
        const   char*   p1  =   strrchr(path,'\\');
        const   char*   p2  =   strrchr(path,'/');
        const   char*   p   =   (p1 > p2) ? p1 : p2;
        return  p ? (p + 1) : path;
    }

    /// <summary>
    /// 判断文件是否存在
    /// </summary>
    static  bool    fileExist(const char* fileName)
    {
        std::error_code ec;
        return  std::filesystem::exists(std::filesystem::u8path(fileName),ec);
    }

    FETilePackage::FETilePackage()
    {
        _fileIndex  =   nullptr;
        _fileData   =   nullptr;
        _typeId     =   0;
        _prj        =   new FEProjection3DWGS84();
        _user       =   nullptr;
        memset(_szName,0,sizeof(_szName));
    }

    FETilePackage::~FETilePackage()
    {
        if (_prj)
        {
            delete  _prj;
            _prj    =   nullptr;
        }
        if (_fileData)
        {
            fclose(_fileData);
            _fileData   =   nullptr;
        }
        if (_fileIndex)
        {
            fclose(_fileIndex);
            _fileIndex  =   nullptr;
        }
    }

    bool    FETilePackage::isWGS84() const
    {
        return  dynamic_cast<FEProjection3DWGS84*>(_prj) ? true : false;
    }

    void    FETilePackage::setMercator(bool bMercator)
    {
        bool    isMercator  =   dynamic_cast<FEProjection2DMercator*>(_prj) != nullptr;
        if (bMercator == isMercator)
        {
            return;
        }
        delete  _prj;
        _prj    =   bMercator ? (FEProjection*)new FEProjection2DMercator()
                              : (FEProjection*)new FEProjection3DWGS84();
    }

    FEProjection*   FETilePackage::getPrj()
    {
        return  _prj;
    }

    int     FETilePackage::readFile(const int3& tileId,const char* fileName,ArrayByte& datas,FETask* task)
    {
        /// 如果代理存在,则从代理读取
        if (_readEvent)
        {
            return  _readEvent(tileId,fileName,datas,task);
        }
        FILE*   pFile   =   fopen(fileName,"rb");
        if (pFile == nullptr)
        {
            return  -1;
        }
        _fseeki64(pFile,0,SEEK_END);
        size_t  nLen    =   (size_t)_ftelli64(pFile);
        if (nLen > datas.size())
        {
            datas.resize(nLen);
        }
        _fseeki64(pFile,0,SEEK_SET);
        size_t  res =   fread(datas.data(),1,nLen,pFile);
        if (res != nLen)
        {
            fclose(pFile);
            return  -1;
        }
        fclose(pFile);
        return  (int)nLen;
    }

    FETilePackage::ReadEvent&   FETilePackage::getReadEvent()
    {
        return  _readEvent;
    }

    uint    FETilePackage::getTypeId()
    {
        return  _typeId;
    }

    const char*     FETilePackage::getFileName() const
    {
        return  _szName;
    }

    aabb2dr FETilePackage::getAabb() const
    {
        return  _aabb;
    }

    void    FETilePackage::setFilePathName(const char* pathName)
    {
        if (pathName == nullptr)
        {
            _szName[0]  =   0;
            return;
        }
        /// 有界拷贝,避免外部传入超长路径造成越界
        strncpy(_szName,pathName,FE_PATH_LENGTH - 1);
        _szName[FE_PATH_LENGTH - 1]  =   0;
    }

    void    FETilePackage::setAabb(const aabb2dr& aabb)
    {
        _aabb   =   aabb;
    }

    void    FETilePackage::setLevels(const ArrayUint& levs)
    {
        for (size_t i = 0; i < levs.size(); ++i)
        {
            _levels[levs[i]].init(_aabb,getPrj(),levs[i]);
        }
    }

    std::string     FETilePackage::levToString() const
    {
        std::string levStr;
        for (auto itr = _levels.begin(); itr != _levels.end(); ++itr)
        {
            if (!levStr.empty())
            {
                levStr  +=  ",";
            }
            levStr  +=  std::to_string(itr->first);
        }
        return  levStr;
    }

    bool    FETilePackage::openForRead(const char* fileName,bool cacheIndex)
    {
        return  openWithMode(fileName,"rb",cacheIndex);
    }

    bool    FETilePackage::openForDownload(const char* fileName)
    {
        return  openWithMode(fileName,"rb+");
    }

    bool    FETilePackage::openForUpdate(const char* fileName)
    {
        return  openWithMode(fileName,"rb+");
    }

    bool    FETilePackage::readTile(int c,int r,int z,ArrayByte& data)
    {
        /// 多线程读取
        FEMutex::ScopeLock  lk(_mutex);
        /// 未打开文件且没有外部读取代理时直接失败,避免访问空句柄
        if (!_readData && _fileData == nullptr)
        {
            return  false;
        }
        auto    itr =   _levels.find(z);
        if (itr == _levels.end())
        {
            return  false;
        }
        if (   c < itr->second._start.x
            || c > itr->second._end.x
            || r < itr->second._start.y
            || r > itr->second._end.y)
        {
            return  false;
        }
        uint64  dataOffset  =   getDataOffset(c,r,z);
        if (dataOffset == 0)
        {
            return  false;
        }
        int4    xyzw;
        if (_readData)
        {
            if (_readData(this,dataOffset,sizeof(xyzw),&xyzw) != sizeof(xyzw))
            {
                return  false;
            }
            if (xyzw.x != c || xyzw.y != r || xyzw.z != z)
            {
                return  false;
            }
            if (xyzw.w <= 0)
            {
                return  false;
            }
            data.resize(xyzw.w);
            if (_readData(this,dataOffset + sizeof(xyzw),xyzw.w,data.data()) != size_t(xyzw.w))
            {
                return  false;
            }
            return  true;
        }
        else
        {
            _fseeki64(_fileData,dataOffset,SEEK_SET);

            if (fread(&xyzw,sizeof(xyzw),1,_fileData) != 1)
            {
                return  false;
            }
            if (xyzw.x != c || xyzw.y != r || xyzw.z != z)
            {
                return  false;
            }
            if (xyzw.w <= 0)
            {
                return  false;
            }
            data.resize(xyzw.w);
            if (fread(data.data(),1,xyzw.w,_fileData) != size_t(xyzw.w))
            {
                return  false;
            }
            return  true;
        }
    }

    bool    FETilePackage::containTile(int c, int r, int z)
    {
        /// 多线程读取
        FEMutex::ScopeLock  lk(_mutex);
        auto    itr = _levels.find(z);
        if (itr == _levels.end())
        {
            return  false;
        }
        if (   c < itr->second._start.x
            || c > itr->second._end.x
            || r < itr->second._start.y
            || r > itr->second._end.y)
        {
            return  false;
        }
        return  true;
    }

    bool    FETilePackage::tileIsStored(int c, int r, int z)
    {
        /// 多线程读取
        FEMutex::ScopeLock  lk(_mutex);
        auto    itr =   _levels.find(z);
        if (itr == _levels.end())
        {
            return  false;
        }
        if (   c < itr->second._start.x
            || c > itr->second._end.x
            || r < itr->second._start.y
            || r > itr->second._end.y)
        {
            return  false;
        }
        uint64  dataOffset  =   getDataOffset(c,r,z);
        if (dataOffset == 0)
        {
            return  false;
        }
        return  true;
    }

    bool    FETilePackage::readTileHeader(const int3& tileId,PKTLHeader& header)
    {
        return  getTileHeader(tileId.x,tileId.y,tileId.z,header);
    }

    bool    FETilePackage::readTileSize(uint64 offset,uint& size)
    {
        /// 多线程读取
        FEMutex::ScopeLock  lk(_mutex);
        if (_fileData == nullptr)
        {
            return  false;
        }
        int4    xyzw;
        _fseeki64(_fileData,offset,SEEK_SET);

        if (fread(&xyzw,sizeof(xyzw),1,_fileData) != 1)
        {
            return  false;
        }
        if (xyzw.w <= 0)
        {
            return  false;
        }
        size    =   xyzw.w;
        return  true;
    }

    int     FETilePackage::readTileData(uint64 offset,void* data,uint length)
    {
        /// 多线程读取
        FEMutex::ScopeLock  lk(_mutex);
        if (_fileData == nullptr || data == nullptr || length == 0)
        {
            return  -1;
        }
        int4    xyzw;
        _fseeki64(_fileData,offset,SEEK_SET);

        if (fread(&xyzw,sizeof(xyzw),1,_fileData) != 1)
        {
            return  -1;
        }
        /// 长度非法(文件损坏)时按无数据返回
        if (xyzw.w <= 0)
        {
            return  0;
        }
        int     nLenth  =   (std::min)(int(length),xyzw.w);
        if (fread(data,1,nLenth,_fileData) != size_t(nLenth))
        {
            return  0;
        }
        return  nLenth;
    }

    bool    FETilePackage::startPack(
          const char* dir
        , const char* ext
        , const char* fileName
        , const real2& vStart
        , const real2& vEnd
        , const ArrayUint& levs
        , uint typeId)
    {
        if (dir == nullptr || ext == nullptr || fileName == nullptr)
        {
            return  false;
        }
        char    szIndex[FE_PATH_LENGTH] =   {0};
        sprintf(szIndex,"%s.idx",fileName);

        if (isFileExist(fileName) && isFileExist(szIndex))
        {
            if (!openForUpdate(fileName))
            {
                return  false;
            }
        }
        else if (!create(vStart,vEnd,levs,fileName,typeId,isWGS84()))
        {
            return  false;
        }
        /// 统一处理:已存在的包需要跳过已有数据的瓦片;新建的包所有索引项 _offset 均为 0,
        /// 因此同一段循环即可覆盖两种情况,避免两份逻辑出现偏差
        for (auto itr = _levels.begin(); itr != _levels.end(); ++itr)
        {
            uint    lev     =   itr->first;

            real2   thSize  =   getPrj()->getTileSize(lev) * _TileThreshold;
            real2   vTop    =   real2(vStart.x + thSize.x, vEnd.y   - thSize.y);
            real2   vBottom =   real2(vEnd.x   - thSize.x, vStart.y + thSize.y);

            int2    start   =   getPrj()->getTileId(vTop,lev);
            int2    end     =   getPrj()->getTileId(vBottom,lev);
            for (int c = start.x; c <= end.x; ++c)
            {
                for (int r = start.y; r <= end.y; ++r)
                {
                    PKTLHeader  header;
                    if (!getTileHeader(c,r,int(lev),header))
                    {
                        continue;
                    }
                    /// 已经有数据的瓦片不再重复读取
                    if (header._offset != 0)
                    {
                        continue;
                    }
                    char    szPath[FE_PATH_LENGTH]  =   {0};
                    sprintf(szPath,"%s\\%d\\%d\\%d%s",dir,int(lev + 1),c,r,ext);
                    addFile(szPath,c,r,lev);
                }
            }
        }
        return  true;
    }

    bool    FETilePackage::unPack(const char* path,const ArrayUint& levs)
    {
        /// 临时缓冲区
        byte        buf[256 * 256 * 4];
        FETimestamp tms;
        for (size_t i = 0; i < levs.size(); ++i)
        {
            uint    lev     =   levs[i];
            uint64  hasPrc  =   0;
            auto    itr     =   _levels.find(lev);
            if (itr == _levels.end())
            {
                continue;
            }
            printf("start upack level:%d\n",lev);
            char    szPath[FE_PATH_LENGTH];
            sprintf(szPath,"%s/%d",path,lev);
            createDir(szPath);

            int2    start   =   itr->second._start;
            int2    end     =   itr->second._end;
            for (int c = start.x; c <= end.x; ++c)
            {
                for (int r = start.y; r <= end.y; ++r)
                {
                    ++hasPrc;
                    PKTLHeader  header;
                    if (!getTileHeader(c,r,lev,header))
                    {
                        printf("read tile header failed/no data\n");
                        continue;
                    }
                    sprintf(szPath,"%s/%d/%d",path,lev,c);
                    createDir(szPath);
                    int     len =   readTileData(header._offset,buf,(uint)sizeof(buf));
                    if (len <= 0)
                    {
                        continue;
                    }
                    sprintf(szPath,"%s/%d/%d/%d.jpg",path,lev,c,r);
                    if (fileExist(szPath))
                    {
                        continue;
                    }
                    FILE*   pFile   =   fopen(szPath,"wb");
                    if (pFile == 0)
                    {
                        printf("fopen('%s','wb') failed\n",szPath);
                        continue;
                    }
                    if (fwrite(buf,1,size_t(len),pFile) != size_t(len))
                    {
                        printf("write tile data failed\n");
                    }
                    fclose(pFile);

                    if (tms.second() >= 1.0)
                    {
                        tms.update();
                        double  per =   double(hasPrc) / double(itr->second._allTiles) * 100;
                        printf("upack level(%d):%lf%%-(%lld/%lld)\r",lev,per,hasPrc,itr->second._allTiles);
                    }
                }
            }

            printf("upack level(%d):100%%-(%lld/%lld)\n",lev,hasPrc,itr->second._allTiles);
        }
        return  true;
    }

    bool    FETilePackage::unPack(const char* path)
    {
        ArrayUint   levs;
        for (auto itr = _levels.begin(); itr != _levels.end(); ++itr)
        {
            levs.push_back(itr->first);
        }
        return  unPack(path,levs);
    }

    void    FETilePackage::startCollect(const char* dir,const char* ext)
    {
        for (auto itr = _levels.begin(); itr != _levels.end(); ++itr)
        {
            uint    lev     =   itr->first;
            real2   thSize  =   getPrj()->getTileSize(lev) * _TileThreshold;
            real2   vTop    =   real2(_aabb._minimum.x + thSize.x, _aabb._maximum.y - thSize.y);
            real2   vBottom =   real2(_aabb._maximum.x - thSize.x, _aabb._minimum.y + thSize.y);

            int2    start   =   getPrj()->getTileId(vTop,lev);
            int2    end     =   getPrj()->getTileId(vBottom,lev);
            for (int c = start.x; c <= end.x; ++c)
            {
                for (int r = start.y; r <= end.y; ++r)
                {
                    PKTLHeader  header;
                    if (!getTileHeader(c,r,int(lev),header))
                    {
                        continue;
                    }
                    if (header._offset != 0)
                    {
                        continue;
                    }
                    char    szPath[1024]    =   {0};
                    sprintf(szPath,"%s\\%d\\%d\\%d%s",dir,int(lev + 1),c,r,ext);
                    addFile(szPath,c,r,lev);
                }
            }
        }
    }

    bool    FETilePackage::create(const real2& vStart,const real2& vEnd,const ArrayUint& levs,const char* fileName,uint typeId,bool wgs84)
    {
        if (fileName == nullptr)
        {
            return  false;
        }
        /// 重复创建前释放旧句柄并清空旧级别信息
        closeFile();
        _levels.clear();

        char    szIndex[FE_PATH_LENGTH] =   {0};
        sprintf(szIndex,"%s.idx",fileName);
        if (!wgs84)
        {
            setMercator(true);
        }
        /// 保存文件名称
        setFilePathName(fileName);
        _fileIndex  =   createIndex(vStart,vEnd,levs,szIndex,typeId);
        if (_fileIndex == nullptr)
        {
            return  false;
        }
        _fileData   =   fopen(fileName,"wb+");

        if (_fileData == nullptr)
        {
            fclose(_fileIndex);
            _fileIndex  =   nullptr;
            return  false;
        }

        FileHeader  header;
        strcpy(header.szMagic,"fe.tile.store.data");
        header.version      =   FEPK_FILE_VERSION;
        header.typeId       =   typeId;
        header.vStart       =   vStart;
        header.vEnd         =   vEnd;
        header.wgs84        =   wgs84;
        fwrite(&header,sizeof(header),1,_fileData);
        fclose(_fileData);
        _fileData   =   fopen(fileName,"rb+");
        _fseeki64(_fileData,0,SEEK_END);
        return  true;
    }

    void    FETilePackage::calcMapInfor(const real2& vStart,const real2& vEnd,const ArrayUint& levs,bool wgs84)
    {
        if (!wgs84)
        {
            setMercator(true);
        }
        for (size_t i = 0; i < levs.size(); ++i)
        {
            LevelInfor  inf;
            /// 写文件使用的结构对象
            LevInf&     fInf=   inf;
            /// 当前文件位置
            inf._lev        =   levs[i];
            /// 这里是进行瓦片对齐
            /// 避免瓦片之间出现重叠现象,对区域划分有意义
            real2   vTop(vStart.x,  vEnd.y);
            real2   vBottom(vEnd.x, vStart.y);

            real2   thSize  =   getPrj()->getTileSize(inf._lev) * _TileThreshold;
            vTop            =   real2(vStart.x + thSize.x,  vEnd.y   - thSize.y);
            vBottom         =   real2(vEnd.x   - thSize.x,  vStart.y + thSize.y);

            inf._start      =   getPrj()->getTileId(vTop,inf._lev);
            inf._end        =   getPrj()->getTileId(vBottom,inf._lev);

            if (!isWGS84())
            {
                calcStartEndMercator(inf._start,inf._end,inf._lev);
            }
            int2    off     =   inf._end - inf._start;
            /// 当前级别的瓦片数
            /// y 是反向的,所以要 abs
            uint64  nCnt    =   std::abs(off.x + 1) * std::abs(off.y + 1);
            /// 当前的偏移量
            inf._offset     =   sizeof(LevInf);
            /// 总大小
            inf._dataSize   =   sizeof(fInf) + nCnt * sizeof(PKTLHeader);
            /// 瓦片的总量
            inf._allTiles   =   nCnt;
            inf._hasProcess =   0;
            /// 保存数据
            _levels[fInf._lev]  =   inf;
        }
    }

    bool    FETilePackage::addFile(const char* pFileName,int c,int r,int l)
    {
        FEMutex::ScopeLock  lk(_mutex);

        auto    itr =   _levels.find(l);
        if (itr == _levels.end())
        {
            return  false;
        }
        /// 已经处理的数量
        itr->second._hasProcess +=  1;
        int3        tileId(c,r,l);
        ArrayByte   temp;
        int         res =   readFile(tileId,pFileName,temp);
        if (res < 0)
        {
            itr->second._noData +=  1;
            return  false;
        }
        if (addDataIn(temp.data(),res,c,r,l))
        {
            itr->second._sucess +=  1;
            return  true;
        }
        return  false;
    }

    bool    FETilePackage::addData(const char* buf,size_t len, int c, int r, int l)
    {
        FEMutex::ScopeLock  lk(_mutex);

        auto    itr =   _levels.find(l);
        if (itr == _levels.end())
        {
            return  false;
        }
        itr->second._hasProcess +=  1;
        PKTLHeader  header;
        if (!getTileHeader(c,r,l,header))
        {
            return  false;
        }
        /// 瓦片有数据并且没有升级标志,不写入数据
        if (header._stored == 1 || header._offset != 0)
        {
            return  false;
        }
        if (addDataIn(buf,len,c,r,l))
        {
            /// 更新数据
            itr->second._sucess +=  1;
            return  true;
        }
        return  false;
    }

    uint64  FETilePackage::getIndexOffset(int c, int r, int l)
    {
        FEMutex::ScopeLock  lk(_mutex);
        MapLevel::iterator  itr =   _levels.find(l);
        if (itr == _levels.end())
        {
            return  0;
        }
        int2    vSize   =   itr->second._end - itr->second._start;
                vSize.x +=  1;
        int2    vOffset(c - itr->second._start.x,r - itr->second._start.y);
        if (vOffset.x < 0 || vOffset.y < 0)
        {
            return  0;
        }
        return  itr->second._offset + (vOffset.y * vSize.x + vOffset.x) * sizeof(PKTLHeader);
    }

    uint64  FETilePackage::getDataOffset(int c, int r, int l)
    {
        PKTLHeader  header;
        if (getTileHeader(c,r,l,header))
        {
            return  header._offset;
        }
        return  0;
    }

    void    FETilePackage::closeFile()
    {
        if (_fileData)
        {
            fclose(_fileData);
            _fileData   =   0;
        }
        if (_fileIndex)
        {
            fclose(_fileIndex);
            _fileIndex  =   0;
        }
    }

    bool    FETilePackage::getTileHeader(int c,int r,int l,PKTLHeader& header)
    {
        FEMutex::ScopeLock  lk(_mutex);
        if (_indexData.empty() && _fileIndex == nullptr)
        {
            return  false;
        }
        uint64  idexOf  =   getIndexOffset(c,r,l);
        if (idexOf == 0)
        {
            return  false;
        }
        if (_indexData.empty())
        {
            _fseeki64(_fileIndex,idexOf,SEEK_SET);
            if (fread(&header,sizeof(PKTLHeader),1,_fileIndex) != 1)
            {
                return  false;
            }
        }
        else if (_indexData.size() < idexOf + sizeof(PKTLHeader))
        {
            return  false;
        }
        else
        {
            memcpy(&header,_indexData.data() + idexOf,sizeof(PKTLHeader));
            return  true;
        }
        return  true;
    }

    void    FETilePackage::updateCounts()
    {
        /// 计算出所有无数据瓦片个数
        for (auto& var : _levels)
        {
            int2 off                =   var.second._end - var.second._start;
            /// 计算瓦片的个数
            var.second._allTiles    =   std::abs(off.x + 1) * std::abs(off.y + 1);
            var.second._hasProcess  =   0;
            var.second._sucess      =   0;
            var.second._noData      =   0;

            uint    lev     =   var.first;
            int2    vStart  =   var.second._start;
            int2    vEnd    =   var.second._end;

            for (int c = vStart.x; c <= vEnd.x; ++c)
            {
                for (int r = vStart.y; r <= vEnd.y; ++r)
                {
                    PKTLHeader  header;
                    /// 查找瓦片,没有则继续执行下一个
                    if (!getTileHeader(c,r,int(lev),header))
                    {
                        continue;
                    }
                    /// 处理数量包含"有数据"和"确认无数据"两种结果
                    var.second._hasProcess  +=  1;
                    if (header._offset != 0)
                    {
                        var.second._sucess      +=  1;
                    }
                    else
                    {
                        var.second._noData      +=  1;
                    }
                }
            }
        }
    }

    uint64  FETilePackage::getTileCount() const
    {
        uint64  nCnt = 0;
        for (auto itr = _levels.begin(); itr != _levels.end(); ++itr)
        {
            nCnt += itr->second._allTiles;
        }
        return  nCnt;
    }

    uint64  FETilePackage::hasProcessTiles() const
    {
        uint64  nCnt = 0;
        for (auto itr = _levels.begin(); itr != _levels.end(); ++itr)
        {
            nCnt += itr->second._hasProcess;
        }
        return  nCnt;
    }

    uint64  FETilePackage::hasSucessed() const
    {
        uint64  nCnt = 0;
        for (auto itr = _levels.begin(); itr != _levels.end(); ++itr)
        {
            nCnt += itr->second._sucess;
        }
        return  nCnt;
    }

    uint64  FETilePackage::noData() const
    {
        uint64  nCnt = 0;
        for (auto itr = _levels.begin(); itr != _levels.end(); ++itr)
        {
            nCnt += itr->second._noData;
        }
        return  nCnt;
    }

    const   FETilePackage::MapLevel&    FETilePackage::getMapLevel() const
    {
        return  _levels;
    }

    FETilePackage::MapLevel&    FETilePackage::getMapLevel()
    {
        return  _levels;
    }

    FETilePackage::ArrayUint    FETilePackage::getLevels() const
    {
        ArrayUint   levs;
        for (auto itr = _levels.begin(); itr != _levels.end(); ++itr)
        {
            levs.push_back(itr->first);
        }
        return  levs;
    }

    bool    FETilePackage::appendLevels(const ArrayUint& levels)
    {
        if (levels.empty())
        {
            return  false;
        }
        /// 索引文件未打开
        if (_fileIndex == nullptr)
        {
            return  false;
        }
        /// 读取文件头信息
        FileHeader  header;
        _fseeki64(_fileIndex,0,SEEK_SET);
        if (fread(&header,sizeof(header),1,_fileIndex) != 1)
        {
            return  false;
        }
        /// 到文件最后
        _fseeki64(_fileIndex,0,SEEK_END);
        size_t  nPos =   (size_t)_ftelli64(_fileIndex);
        for (size_t l = 0; l < levels.size(); ++l)
        {
            /// 检测被写入的级别是不是已经存在,如果存在直接掠过
            bool    needWrite   =   true;
            for (size_t i = 0; i < sizeof(header.levOff) / sizeof(header.levOff[0]); ++i)
            {
                if (levels[l] == header.levOff[i]._lev)
                {
                    needWrite   =   false;
                    break;
                }
            }
            if (!needWrite)
            {
                continue;
            }
            this->writeLevel(_fileIndex,header,header.vStart,header.vEnd,levels[l]);
        }
        bool    bRes =   (int64)nPos < _ftelli64(_fileIndex);
        /// 如果有写入新数据,那么重写文件头数据
        if (bRes)
        {
            _fseeki64(_fileIndex,0,SEEK_SET);
            fwrite(&header,sizeof(header),1,_fileIndex);
        }
        return  bRes;
    }

    bool    FETilePackage::appendLevel(const char* pIndexFile,const ArrayUint& levels)
    {
        FILE*   pFile   =   fopen(pIndexFile,"rb+");
        if (pFile == nullptr)
        {
            return  false;
        }
        /// 读取文件头信息
        FileHeader  header;
        _fseeki64(pFile,0,SEEK_SET);
        if (fread(&header,sizeof(header),1,pFile) != 1)
        {
            fclose(pFile);
            return  false;
        }

        /// 到文件最后
        _fseeki64(pFile,0,SEEK_END);
        size_t  nPos    =   (size_t)_ftelli64(pFile);
        for (size_t l = 0; l < levels.size(); ++l)
        {
            /// 检测被写入的级别是不是已经存在,如果存在直接掠过
            bool    needWrite   =   true;
            for (size_t i = 0; i < sizeof(header.levOff) / sizeof(header.levOff[0]); ++i)
            {
                if (levels[l] == header.levOff[i]._lev)
                {
                    needWrite   =   false;
                    break;
                }
            }
            if (!needWrite)
            {
                continue;
            }
            FEProjection3DWGS84 wgs84;
            writeLevel(&wgs84,true,pFile,header,header.vStart,header.vEnd,levels[l]);
        }
        bool    bRes    =   (int64)nPos < _ftelli64(pFile);
        /// 如果有写入新数据,那么重写文件头数据
        if (bRes)
        {
            _fseeki64(pFile,0,SEEK_SET);
            fwrite(&header,sizeof(header),1,pFile);
        }
        fclose(pFile);
        return  bRes;
    }

    bool    FETilePackage::isFileExist(const char* fileName)
    {
        return  fileExist(fileName);
    }

    /// <summary>
    /// 数据文件中的一条瓦片记录:记录 int4(c,r,lev,len) 头在数据文件中的位置
    /// </summary>
    struct  FEPKRecordInfo
    {
        /// <summary>列号</summary>
        int     c;
        /// <summary>行号</summary>
        int     r;
        /// <summary>级别</summary>
        int     lev;
        /// <summary>记录头在数据文件中的偏移量</summary>
        uint64  offset;
        /// <summary>数据长度(不含 int4 头)</summary>
        int     len;
    };

    bool    FETilePackage::rebuildIndex(const char* fileName,std::string* error)
    {
        if (fileName == nullptr)
        {
            if (error)
            {
                *error  =   "文件名为空";
            }
            return  false;
        }
        FILE*   pData   =   fopen(fileName,"rb");
        if (pData == nullptr)
        {
            if (error)
            {
                *error  =   "无法打开数据文件";
            }
            return  false;
        }
        FileHeader  dataHeader;
        if (fread(&dataHeader,sizeof(dataHeader),1,pData) != 1)
        {
            fclose(pData);
            if (error)
            {
                *error  =   "读取数据文件头失败";
            }
            return  false;
        }
        if (strcmp(dataHeader.szMagic,"fe.tile.store.data") != 0)
        {
            fclose(pData);
            if (error)
            {
                *error  =   "数据文件标识不是 fe.tile.store.data";
            }
            return  false;
        }
        _fseeki64(pData,0,SEEK_END);
        const   uint64  fileSize    =   (uint64)_ftelli64(pData);

        /// 顺序扫描瓦片记录,同时统计每个级别的行列号范围
        std::vector<FEPKRecordInfo>         records;
        std::map<int,std::vector<size_t>>   recByLev;
        std::map<int,int2>                  minIds;
        std::map<int,int2>                  maxIds;
        uint64  pos =   sizeof(FileHeader);
        while (pos + sizeof(int4) <= fileSize)
        {
            int4    hdr;
            _fseeki64(pData,(int64)pos,SEEK_SET);
            if (fread(&hdr,sizeof(hdr),1,pData) != 1)
            {
                break;
            }
            /// 记录非法(文件损坏或被截断)时停止扫描
            if (   hdr.z < 0 || hdr.z > 40
                || hdr.x < 0 || hdr.y < 0
                || hdr.w <= 0
                || pos + sizeof(int4) + uint64(hdr.w) > fileSize)
            {
                break;
            }
            FEPKRecordInfo  rec =   { hdr.x,hdr.y,hdr.z,pos,hdr.w };
            records.push_back(rec);
            recByLev[hdr.z].push_back(records.size() - 1);

            auto    itrMin  =   minIds.find(hdr.z);
            if (itrMin == minIds.end())
            {
                minIds[hdr.z]   =   int2(hdr.x,hdr.y);
                maxIds[hdr.z]   =   int2(hdr.x,hdr.y);
            }
            else
            {
                if (hdr.x < itrMin->second.x)   itrMin->second.x =   hdr.x;
                if (hdr.y < itrMin->second.y)   itrMin->second.y =   hdr.y;
                int2&   mx  =   maxIds[hdr.z];
                if (hdr.x > mx.x)   mx.x    =   hdr.x;
                if (hdr.y > mx.y)   mx.y    =   hdr.y;
            }
            pos +=  sizeof(int4) + uint64(hdr.w);
        }
        fclose(pData);

        if (records.empty())
        {
            if (error)
            {
                *error  =   "未扫描到有效瓦片记录";
            }
            return  false;
        }

        const   std::string idxFile =   std::string(fileName) + ".idx";
        FILE*   pIndex  =   fopen(idxFile.c_str(),"wb+");
        if (pIndex == nullptr)
        {
            if (error)
            {
                *error  =   "无法创建索引文件";
            }
            return  false;
        }

        FileHeader  indexHeader;
        strcpy(indexHeader.szMagic,"fe.tile.store.idx");
        indexHeader.version     =   dataHeader.version;
        indexHeader.typeId      =   dataHeader.typeId;
        indexHeader.wgs84       =   dataHeader.wgs84;
        indexHeader.flag        =   dataHeader.flag;
        indexHeader.timestamp   =   dataHeader.timestamp;
        indexHeader.vStart      =   dataHeader.vStart;
        indexHeader.vEnd        =   dataHeader.vEnd;
        fwrite(&indexHeader,sizeof(indexHeader),1,pIndex);

        /// wgs84 数据按经纬度范围推算网格,与 createIndex 的瓦片对齐方式一致
        FEProjection3DWGS84 wgs84Prj;
        size_t  nSnapshot   =   0;
        for (auto& var : minIds)
        {
            const   int     lev     =   var.first;
            const   int2    minId   =   var.second;
            const   int2    maxId   =   maxIds[lev];
            int2            start   =   minId;
            int2            end     =   maxId;
            if (dataHeader.wgs84 != 0)
            {
                int2    calcStart   =   getTileStart(&wgs84Prj,dataHeader.vStart,dataHeader.vEnd,lev);
                int2    calcEnd     =   getTileEnd(&wgs84Prj,dataHeader.vStart,dataHeader.vEnd,lev);
                /// 推算范围无法完整包含数据时退化为数据实际范围
                if (   calcStart.x <= minId.x && calcStart.y <= minId.y
                    && calcEnd.x >= maxId.x && calcEnd.y >= maxId.y)
                {
                    start   =   calcStart;
                    end     =   calcEnd;
                }
            }
            const   uint64  nCols   =   uint64(end.x - start.x + 1);
            const   uint64  nTiles  =   nCols * uint64(end.y - start.y + 1);

            /// 索引项默认构造为空瓦片,再按实际记录填入偏移量
            std::vector<PKTLHeader> grid((size_t)nTiles);
            for (size_t ri : recByLev[lev])
            {
                const   FEPKRecordInfo& rec =   records[ri];
                const   uint64  idx     =   uint64(rec.r - start.y) * nCols + uint64(rec.c - start.x);
                PKTLHeader&     head    =   grid[(size_t)idx];
                head._data      =   0;
                head._stored    =   1;
                head._state     =   0;
                head._offset    =   rec.offset;
                const   uint64  dataSize=   uint64(rec.len) + sizeof(int4);
                head._dataSize  =   (dataSize < 0xFFFF) ? uint16(dataSize) : uint16(0xFFFF);
            }

            LevInf  inf;
            inf._start      =   start;
            inf._end        =   end;
            inf._lev        =   uint(lev);
            inf._user       =   0;
            inf._offset     =   (uint64)_ftelli64(pIndex) + sizeof(LevInf);
            inf._dataSize   =   sizeof(LevInf) + nTiles * sizeof(PKTLHeader);

            fwrite(&inf,sizeof(inf),1,pIndex);
            if (nTiles > 0)
            {
                fwrite(grid.data(),sizeof(PKTLHeader),(size_t)nTiles,pIndex);
            }
            /// 文件头中的级别快照,最多保存 24 个
            if (nSnapshot < sizeof(indexHeader.levOff) / sizeof(indexHeader.levOff[0]))
            {
                indexHeader.levOff[nSnapshot]._lev      =   byte(lev);
                indexHeader.levOff[nSnapshot]._offset   =   inf._offset;
                ++nSnapshot;
            }
        }
        _fseeki64(pIndex,0,SEEK_SET);
        fwrite(&indexHeader,sizeof(indexHeader),1,pIndex);
        fclose(pIndex);
        return  true;
    }

    bool    FETilePackage::readFileHeader(const char* fileName,FileHeader& header)
    {
        FILE*   pFile =   fopen(fileName,"rb");
        if (pFile == 0)
        {
            return  false;
        }
        bool    res =   fread(&header,sizeof(header),1,pFile) == 1;
        fclose(pFile);
        return  res;
    }

    bool    FETilePackage::readTileHeader(FEProj* prj,const char* fileName,const int3& key,PKTLHeader& header)
    {
        FILE*   pFile =   fopen(fileName,"rb");
        if (pFile == 0)
        {
            return  false;
        }
        FileHeader  fileHeader;
        if (fread(&fileHeader,sizeof(fileHeader),1,pFile) != 1)
        {
            fclose(pFile);
            return  false;
        }
        for (byte i = 0; fileHeader.levOff[i]._lev != 0xFF; ++i)
        {
            byte    lev =   fileHeader.levOff[i]._lev;
            if (key.z == lev)
            {
                int2    vStart  =   getTileStart(prj,fileHeader.vStart,fileHeader.vEnd,lev);
                int2    vSize   =   getTileRangeSize(prj,fileHeader.vStart,fileHeader.vEnd,lev);

                int2    vOffset(key.x - vStart.x,key.y - vStart.y);
                if (vOffset.x < 0 || vOffset.y < 0)
                {
                    return  false;
                }
                uint64  fileOffset  =   fileHeader.levOff[i]._offset + (vOffset.y * vSize.x + vOffset.x) * sizeof(PKTLHeader);
                _fseeki64(pFile,fileOffset,SEEK_SET);
                bool    res =   fread(&header,sizeof(header),1,pFile) == 1;
                fclose(pFile);
                return  res;
            }
        }
        fclose(pFile);
        return  false;
    }

    bool    FETilePackage::readTileHeader(const char* fileName,uint64 off,PKTLHeader& header)
    {
        FILE*   pFile =   fopen(fileName,"rb");
        if (pFile == 0)
        {
            return  false;
        }
        if (_fseeki64(pFile,off,SEEK_SET) != 0)
        {
            fclose(pFile);
            return  false;
        }
        if (fread(&header,sizeof(header),1,pFile) != 1)
        {
            fclose(pFile);
            return  false;
        }
        fclose(pFile);
        return  true;
    }

    bool    FETilePackage::readTileData(const char* fileName,const int3& key,uint64 off,ArrayByte& data)
    {
        FILE*   pFile   =   fopen(fileName,"rb");
        if (pFile == 0)
        {
            return  false;
        }
        if (_fseeki64(pFile,off,SEEK_SET) != 0)
        {
            fclose(pFile);
            return  false;
        }
        int4    xyzw;
        if (fread(&xyzw,sizeof(xyzw),1,pFile) != 1)
        {
            fclose(pFile);
            return  false;
        }
        if (xyzw.x != key.x || xyzw.y != key.y || xyzw.z != key.z)
        {
            fclose(pFile);
            return  false;
        }
        /// 长度非法(文件损坏)时直接失败,避免 resize 出巨大缓冲区
        if (xyzw.w <= 0)
        {
            fclose(pFile);
            return  false;
        }
        data.resize(xyzw.w);
        if (fread(data.data(),1,xyzw.w,pFile) != size_t(xyzw.w))
        {
            fclose(pFile);
            return  false;
        }
        fclose(pFile);
        return  true;
    }

    int2    FETilePackage::getTileRangeSize(FEProj* prj,const aabb2dr& aabb, int lev)
    {
        real2   thSize  =   prj->getTileSize(lev) * _TileThreshold;
        real2   vTop    =   real2(aabb._minimum.x + thSize.x, aabb._maximum.y - thSize.y);
        real2   vBottom =   real2(aabb._maximum.x - thSize.x, aabb._minimum.y + thSize.y);

        int2    vStart  =   prj->getTileId(vTop,lev);
        int2    vEnd    =   prj->getTileId(vBottom,lev);

        int2    off     =   vEnd - vStart;
        return  int2(off.x + 1,off.y + 1);
    }

    int2    FETilePackage::getTileRangeSize(FEProj* prj,const real2& vMin,const real2& vMax, int lev)
    {
        real2   thSize  =   prj->getTileSize(lev) * _TileThreshold;
        real2   vTop    =   real2(vMin.x + thSize.x, vMax.y - thSize.y);
        real2   vBottom =   real2(vMax.x - thSize.x, vMin.y + thSize.y);

        int2    vStart  =   prj->getTileId(vTop,lev);
        int2    vEnd    =   prj->getTileId(vBottom,lev);

        int2    off     =   vEnd - vStart;
        return  int2(off.x + 1,off.y + 1);
    }

    int2    FETilePackage::getTileStart(FEProj* prj,const aabb2dr& aabb, int lev)
    {
        real2   thSize  =   prj->getTileSize(lev) * _TileThreshold;
        real2   vTop    =   real2(aabb._minimum.x + thSize.x, aabb._maximum.y - thSize.y);

        return  prj->getTileId(vTop,lev);
    }

    int2    FETilePackage::getTileStart(FEProj* prj,const real2& vMin,const real2& vMax, int lev)
    {
        real2   thSize  =   prj->getTileSize(lev) * _TileThreshold;
        real2   vTop    =   real2(vMin.x + thSize.x, vMax.y - thSize.y);

        return  prj->getTileId(vTop,lev);
    }

    int2    FETilePackage::getTileEnd(FEProj* prj,const aabb2dr& aabb, int lev)
    {
        real2   thSize  =   prj->getTileSize(lev) * _TileThreshold;
        real2   vBottom =   real2(aabb._maximum.x - thSize.x, aabb._minimum.y + thSize.y);

        return  prj->getTileId(vBottom,lev);
    }

    int2    FETilePackage::getTileEnd(FEProj* prj,const real2& vMin,const real2& vMax, int lev)
    {
        real2   thSize  =   prj->getTileSize(lev) * _TileThreshold;
        real2   vBottom =   real2(vMax.x - thSize.x, vMin.y + thSize.y);

        return  prj->getTileId(vBottom,lev);
    }

    bool    FETilePackage::createDir(const char* dir)
    {
        std::error_code ec;
        if (std::filesystem::exists(std::filesystem::u8path(dir),ec))
        {
            return  true;
        }
        return  std::filesystem::create_directories(std::filesystem::u8path(dir),ec);
    }

    bool    FETilePackage::addDataIn(const char* buf,size_t len, int c, int r, int l)
    {
        PKTLHeader  header;
        /// 先检测是否已经存在
        _fseeki64(_fileData,0,SEEK_END);
        uint64  dataOffset  =   (uint64)_ftelli64(_fileData);
        uint64  idxOffset   =   getIndexOffset(c,r,l);
        _fseeki64(_fileIndex,idxOffset,SEEK_SET);
        fflush(_fileIndex);
        header._state   =   0;
        header._stored  =   1;
        header._offset  =   dataOffset;
        if (len < 0xFFFF)
        {
            header._dataSize    =   uint16(len) + sizeof(int4);
        }
        if (fwrite(&header,sizeof(header),1,_fileIndex) != 1)
        {
            return  false;
        }
        int4    xyzw(c,r,l,int(len));
        if (fwrite(&xyzw,sizeof(xyzw),1,_fileData) != 1)
        {
            return  false;
        }
        if (fwrite(buf,1,len,_fileData) != len)
        {
            return  false;
        }

        /// 索引已缓存到内存时同步更新,否则后续读到的是旧记录
        if (!_indexData.empty() && idxOffset + sizeof(PKTLHeader) <= (uint64)_indexData.size())
        {
            memcpy(_indexData.data() + (size_t)idxOffset,&header,sizeof(header));
        }
        fflush(_fileIndex);
        return  true;
    }

    bool    FETilePackage::openWithMode(const char* fileName,const char* mode,bool cacheIndex)
    {
        if (fileName == nullptr || mode == nullptr)
        {
            return  false;
        }
        /// 重复打开时先释放旧句柄,避免句柄泄漏
        closeFile();

        char    szIdx[FE_PATH_LENGTH]   =   {0};
        sprintf(szIdx,"%s.idx",fileName);
        setFilePathName(fileName);
        _fileIndex  =   fopen(szIdx,mode);
        if (_fileIndex == nullptr)
        {
            return  false;
        }
        if (!checkIndexFile(_fileIndex))
        {
            fclose(_fileIndex);
            _fileIndex  =   nullptr;
            return  false;
        }
        _fileData   =   fopen(fileName,mode);
        if (_fileData == nullptr)
        {
            fclose(_fileIndex);
            _fileIndex  =   nullptr;
            return  false;
        }
        if (!checkDataFile(_fileData))
        {
            fclose(_fileData);
            fclose(_fileIndex);
            _fileData   =   nullptr;
            _fileIndex  =   nullptr;
            return  false;
        }
        /// 读取必要的索引信息
        if (!readIndexInfor(cacheIndex))
        {
            closeFile();
            return  false;
        }
        return  true;
    }

    bool    FETilePackage::checkIndexFile(FILE* file)
    {
        _fseeki64(file,0,SEEK_SET);
        FileHeader  header;

        if (fread(&header,sizeof(header),1,file) != 1)
        {
            return  false;
        }
        char    szMagic[32] =   {"fe.tile.store.idx"};
        if (strcmp(header.szMagic,szMagic) != 0)
        {
            return  false;
        }
        return  true;
    }

    bool    FETilePackage::checkDataFile(FILE* file)
    {
        _fseeki64(file,0,SEEK_SET);
        FileHeader  header;
        if (fread(&header,sizeof(header),1,file) != 1)
        {
            return  false;
        }
        char    szMagic[32] =   {"fe.tile.store.data"};
        if (strcmp(header.szMagic,szMagic) != 0)
        {
            return  false;
        }
        return  true;
    }

    bool    FETilePackage::readIndexInfor(bool cacheIndex)
    {
        if (_fileIndex == nullptr)
        {
            return  false;
        }
        FileHeader  header;
        _fseeki64(_fileIndex,0,SEEK_SET);
        if (fread(&header,sizeof(header),1,_fileIndex) != 1)
        {
            return  false;
        }
        /// 索引文件与数据文件头中的 typeId 一致,保存下来便于后续解析数据时快速判断数据格式
        _typeId =   header.typeId;
        /// 按文件头恢复投影:墨卡托包的瓦片编号规则与 wgs84 不同
        setMercator(header.wgs84 == 0);

        _aabb.setExtents(header.vStart,header.vEnd);
        /// 重新读取前清空,避免重复打开时残留上一次的级别信息
        _levels.clear();
        /// 读取级别信息
        while (feof(_fileIndex) == 0)
        {
            LevelInfor  lInf;
            LevInf&     fInf    =   lInf;

            if (fread(&fInf,sizeof(fInf),1,_fileIndex) == 1)
            {
                int2    off     =   fInf._end - fInf._start;
                /// 计算瓦片的个数
                lInf._allTiles      =   std::abs(off.x + 1) * std::abs(off.y + 1);
                lInf._hasProcess    =   0;
                lInf._sucess        =   0;
                lInf._noData        =   0;
                size_t  nCnt        =   (size_t)((fInf._dataSize - sizeof(LevInf)) / sizeof(PKTLHeader));

                _fseeki64(_fileIndex,fInf._offset,SEEK_SET);

                /// 统计那些存储的数据
                for (size_t i = 0; i < nCnt; ++i)
                {
                    PKTLHeader  temp;
                    fread(&temp,sizeof(temp),1,_fileIndex);
                    if (temp._offset)
                    {
                        lInf._sucess        +=  1;
                        lInf._hasProcess    +=  1;
                    }
                    else
                    {
                        lInf._noData        +=  1;
                    }
                }
                _fseeki64(_fileIndex,fInf._offset - sizeof(LevInf) + fInf._dataSize,SEEK_SET);

                _levels[lInf._lev]  =   lInf;
            }
            else
            {
                break;
            }
        }

        /// 把索引数据读到内存中
        if (cacheIndex)
        {
            _fseeki64(_fileIndex,0,SEEK_END);
            size_t  nLen    =   (size_t)_ftelli64(_fileIndex);
            _fseeki64(_fileIndex,0,SEEK_SET);
            _indexData.resize(nLen);
            fread(_indexData.data(),1,nLen,_fileIndex);
            _fseeki64(_fileIndex,0,SEEK_SET);
        }
        else
        {
            _indexData.clear();
        }
        return  true;
    }

    FILE*   FETilePackage::createIndex(const real2& vStart,const real2& vEnd,const ArrayUint& levs,const char* fileName,uint typeId)
    {
        FILE*   pFile   =   fopen(fileName,"wb+");
        if (pFile == nullptr)
        {
            return  0;
        }
        _aabb.setExtents(vStart,vEnd);
        _typeId  =   typeId;

        FileHeader  header;
        uint64      nAll    =   0;
        strcpy(header.szMagic,"fe.tile.store.idx");
        header.version      =   FEPK_FILE_VERSION;
        header.typeId       =   typeId;
        header.vStart       =   vStart;
        header.vEnd         =   vEnd;
        header.wgs84        =   isWGS84() ? 1 : 0;

        fwrite(&header,sizeof(header),1,pFile);

        for (size_t i = 0; i < levs.size(); ++i)
        {
            LevelInfor  inf;
            /// 写文件使用的结构对象
            LevInf&     fInf=   inf;
            /// 当前文件位置
            inf._lev        =   levs[i];
            /// 这里是进行瓦片对齐
            /// 避免瓦片之间出现重叠现象,对区域划分有意义
            real2   vTop(vStart.x,  vEnd.y);
            real2   vBottom(vEnd.x, vStart.y);

            real2   thSize  =   getPrj()->getTileSize(inf._lev) * _TileThreshold;
            vTop            =   real2(vStart.x + thSize.x,  vEnd.y   - thSize.y);
            vBottom         =   real2(vEnd.x   - thSize.x,  vStart.y + thSize.y);
            if (isWGS84())
            {
                inf._start      =   getPrj()->getTileId(vTop,inf._lev);
                inf._end        =   getPrj()->getTileId(vBottom,inf._lev);
            }
            else
            {
                inf._start      =   getPrj()->getTileId(vTop,inf._lev);
                inf._end        =   getPrj()->getTileId(vBottom,inf._lev);
                calcStartEndMercator(inf._start,inf._end,inf._lev);
            }
            int2    off     =   inf._end - inf._start;
            /// 当前级别的瓦片数
            /// y 是反向的,所以要 abs
            uint64  nCnt    =   std::abs(off.x + 1) * std::abs(off.y + 1);
            nAll            +=  nCnt;
            /// 当前的偏移量
            inf._offset     =   (uint64)_ftelli64(pFile) + sizeof(LevInf);
            /// 总大小
            inf._dataSize   =   sizeof(fInf) + nCnt * sizeof(PKTLHeader);
            /// 瓦片的总量
            inf._allTiles   =   nCnt;
            inf._hasProcess =   0;
            fwrite(&fInf,sizeof(fInf),1,pFile);
            /// 保存数据
            _levels[fInf._lev]  =   inf;
            int2    start   =   inf._start;
            int2    end     =   inf._end;
            /// 保存快照,在文件头中
            header.levOff[i]._lev       =   byte(inf._lev);
            header.levOff[i]._offset    =   inf._offset;

            for (int r = start.y; r <= end.y; ++r)
            {
                for (int c = start.x; c <= end.x; ++c)
                {
                    PKTLHeader  head;
                    head._state     =   0;
                    head._stored    =   0;
                    head._offset    =   0;
                    fwrite(&head,sizeof(head),1,pFile);
                }
            }
        }
        _fseeki64(pFile,0,SEEK_SET);
        /// 回写文件头
        fwrite(&header,sizeof(header),1,pFile);
        _fseeki64(pFile,0,SEEK_END);
        fclose(pFile);

        return  fopen(fileName,"rb+");
    }

    uint64  FETilePackage::writeLevel(FE::FEProjection* prj,bool wgs84,FILE* pFile,FileHeader& header,const real2& vStart,const real2& vEnd,uint lev,MapLevel* levels)
    {
        if (prj == nullptr || pFile == nullptr)
        {
            return  0;
        }
        uint64      nAll=   0;
        LevelInfor  inf;
        /// 写文件使用的结构对象
        LevInf&     fInf=   inf;
        /// 当前文件位置
        inf._lev        =   lev;

        /// 这里是进行瓦片对齐
        /// 避免瓦片之间出现重叠现象,对区域划分有意义
        real2   vTop(vStart.x,  vEnd.y);
        real2   vBottom(vEnd.x, vStart.y);

        real2   thSize  =   prj->getTileSize(inf._lev) * _TileThreshold;
        vTop            =   real2(vStart.x + thSize.x,  vEnd.y   - thSize.y);
        vBottom         =   real2(vEnd.x   - thSize.x,  vStart.y + thSize.y);

        inf._start      =   prj->getTileId(vTop,inf._lev);
        inf._end        =   prj->getTileId(vBottom,inf._lev);

        /// 目前不处理非 wgs84
        if (!wgs84)
        {
            return  0;
        }
        int2    off     =   inf._end - inf._start;
        /// 当前级别的瓦片数
        /// y 是反向的,所以要 abs
        uint64  nCnt    =   std::abs(off.x + 1) * std::abs(off.y + 1);
        nAll            +=  nCnt;
        /// 当前的偏移量
        inf._offset     =   (uint64)_ftelli64(pFile) + sizeof(LevInf);
        /// 总大小
        inf._dataSize   =   sizeof(fInf) + nCnt * sizeof(PKTLHeader);
        /// 瓦片的总量
        inf._allTiles   =   nCnt;
        inf._hasProcess =   0;
        fwrite(&fInf,sizeof(fInf),1,pFile);

        int2    start   =   inf._start;
        int2    end     =   inf._end;
        for (size_t i = 0; i < sizeof(header.levOff) / sizeof(header.levOff[0]); ++i)
        {
            /// 保存快照,在文件头中
            if (0xff == header.levOff[i]._lev)
            {
                header.levOff[i]._lev       =   byte(inf._lev);
                header.levOff[i]._offset    =   inf._offset;
                break;
            }
        }

        for (int r = start.y; r <= end.y; ++r)
        {
            for (int c = start.x; c <= end.x; ++c)
            {
                PKTLHeader  head;
                head._state     =   0;
                head._stored    =   0;
                head._offset    =   0;
                fwrite(&head,sizeof(head),1,pFile);
            }
        }
        if (levels)
        {
            (*levels)[lev]  =   inf;
        }
        return  nAll;
    }

    void    FETilePackage::calcStartEndMercator(int2& vStart,int2& vEnd,int lev)
    {
        const char* pName   =   fileNameOnly(_szName);
        int3    base;
        sscanf(pName,"%d-%d-%d.fepk",&base.z,&base.x,&base.y);
        if (lev < base.z)
        {
            return;
        }
        int     nRow    =   (1 << (lev - base.z)) - 1;
        int     mCol    =   (1 << (lev - base.z)) - 1;
        int     baseC   =   ((base.x) << (lev - base.z));
        int     baseR   =   ((base.y) << (lev - base.z));

        vStart  =   int2(baseC,baseR);
        vEnd    =   int2(baseC,baseR) + int2(mCol,nRow);
    }

    bool    FETilePackage::writeLevel(FILE* pFile,FileHeader& header,const real2& vStart,const real2& vEnd,uint lev)
    {
        if (pFile == nullptr || getPrj() == nullptr)
        {
            return  false;
        }
        /// 复用静态版本,避免两份写入逻辑出现偏差;写入成功后同步更新级别表
        return  writeLevel(getPrj(),isWGS84(),pFile,header,vStart,vEnd,lev,&_levels) > 0;
    }

    void    LevInf::init(const aabb2dr& aabb,FE::FEProjection* prj,uint lev)
    {
        _lev = lev;

        real2   thSize = prj->getTileSize(lev) * _TileThreshold;
        real2   vTop(aabb._minimum.x + thSize.x, aabb._maximum.y - thSize.y);
        real2   vBottom(aabb._maximum.x - thSize.x, aabb._minimum.y + thSize.y);

        _start  =   prj->getTileId(vTop,_lev);
        _end    =   prj->getTileId(vBottom,_lev);
    }

    void    LevelInfor::init(const aabb2dr& aabb,FE::FEProjection* prj,uint lev)
    {
        LevInf::init(aabb,prj,lev);
        int2 off    =   _end - _start;
        _allTiles   =   std::abs(off.x + 1) * std::abs(off.y + 1);
        _hasProcess =   0;
    }
}
