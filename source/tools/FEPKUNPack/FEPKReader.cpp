#include	"FEPKReader.hpp"

namespace   FE
{
    template<class T>   inline T    tmin(T a, T b)
    {
        return  a < b ? a : b;
    }

    FETilePackage::FETilePackage()
    {
        _fileIndex  =   nullptr;
        _fileData   =   nullptr;
        _typeId     =   0;
    }
    FETilePackage::~FETilePackage()
    {

        if (_fileData)
        {
            fclose(_fileData);
        }
        if (_fileIndex)
        {
            fclose(_fileIndex);
        }
    }

    /// <summary>
    /// 加载数据文件
    /// </summary>
    bool    FETilePackage::openWithMode(const char* fileName, const char* mode)
    {
        char    szIdx[1024] = { 0 };
        sprintf(szIdx, "%s.idx", fileName);

        _fileIndex = fopen(szIdx, mode);
        if (_fileIndex == nullptr)
        {
            return  false;
        }

        _fileData = fopen(fileName, mode);
        if (_fileData == nullptr)
        {
            fclose(_fileIndex);
            return  false;
        }

        /// _temp.resize(1024 * 256 + 16);
        /// 读取必要的索引信息
        readIndexInfor();

        return  true;
    }
    /// <summary>
    /// 读取数据
    /// </summary>
    bool    FETilePackage::readTile(int c,int r,int z,ArrayByte& data)
    {
        /// 多线程读取
        auto    itr =   _levels.find(z);
        if ( itr == _levels.end())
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
        _fseeki64(_fileData,dataOffset,SEEK_SET);

        if(fread(&xyzw,sizeof(xyzw),1,_fileData) != 1)
        {
            return  false;
        }
        if (xyzw.x != c || xyzw.y != r || xyzw.z != z)
        {
            return  false;
        }
        data.resize(xyzw.w);
        if(fread(&data.front(),1,xyzw.w,_fileData) != xyzw.w)
        {
            return  false;
        }
        return  true;
    }

    bool    FETilePackage::readTileSize(uint64 offset, uint& size)
    {
        int4    xyzw;
        _fseeki64(_fileData, offset, SEEK_SET);

        if (fread(&xyzw, sizeof(xyzw), 1, _fileData) != 1)
        {
            return  false;
        }
        size    =   xyzw.w;
        return  true;
    }
    int     FETilePackage::readTileData(uint64 offset, void* data, uint length)
    {

        int4    xyzw;
        _fseeki64(_fileData, offset, SEEK_SET);

        if (fread(&xyzw, sizeof(xyzw), 1, _fileData) != 1)
        {
            return  -1;
        }
        int     nLenth  =   FE::tmin<int>(length,xyzw.w);
        if (fread(data, 1, nLenth, _fileData) != nLenth)
        {
            return  0;
        }
        return  nLenth;
    }

    /// <summary>
    /// 给定行列号级别，获取索引文件数据的位置
    /// </summary>
    /// <param name="c">列</param>
    /// <param name="r">行</param>
    /// <param name="l">级别</param>
    /// <return>数据在文件中的位置</param>
    uint64  FETilePackage::getIndexOffset(int c, int r, int l)
    {
        MapLevel::iterator  itr = _levels.find(l);
        if ( itr == _levels.end())
        {
            return  0;
        }
        int2    vSize   =   {0,0};
                vSize.x =   itr->second._end.x - itr->second._start.x;
                vSize.y =   itr->second._end.y - itr->second._start.y;
                vSize.x +=  1;

        int2    vOffset =   {c - itr->second._start.x,r - itr->second._start.y};
        if (vOffset.x < 0 || vOffset.y < 0)
        {
            return  0;
        }
        return  itr->second._offset + (vOffset.y * vSize.x  + vOffset.x)* sizeof(PKTLHeader);
    }
    /// <summary>
    /// 给定行列号级别，获取数据文件数据的位置
    /// </summary>
    /// <param name="c">列</param>
    /// <param name="r">行</param>
    /// <param name="l">级别</param>
    /// <return>数据在文件中的位置</param>
    uint64  FETilePackage::getDataOffset(int c, int r, int l)
    {
        PKTLHeader  header;
        if (getTileHeader(c,r,l,header))
        {
            return  header._offset;
        }
        return  0;
    }

    void FETilePackage::closeFile()
    {
        if (_fileData)
        {
            fclose(_fileData);
            _fileData = 0;
        }
        if (_fileIndex)
        {
            fclose(_fileIndex);
            _fileIndex = 0;
        }
    }

    /// <summary>
    /// 获取瓦片的头信息
    /// </summary>
    bool    FETilePackage::getTileHeader(int c,int r,int l,PKTLHeader& header)
    {
        uint64  idexOf  =   getIndexOffset(c,r,l);
        if (idexOf == 0)
        {
            return  false;
        }
        _fseeki64(_fileIndex,idexOf,SEEK_SET);
        if(fread(&header,sizeof(PKTLHeader),1,_fileIndex) != 1)
            return  false;
        return  true;
    }

    bool FETilePackage::readTileData(const char* fileName, const int3& key, uint64  off, ArrayByte& data)
    {
        FILE*   pFile   =   fopen(fileName,"rb");
        if (pFile == 0)
        {
            return  false;
        }
        if(_fseeki64(pFile,off,SEEK_SET) != 0)
            return  false;
        int4    xyzw;
        if (fread(&xyzw, sizeof(xyzw), 1, pFile) != 1)
        {
            fclose(pFile);
            return  false;
        }
        if (xyzw.x != key.x || xyzw.y != key.y || xyzw.z != key.z )
        {
            fclose(pFile);
            return  false;
        }
        data.resize(xyzw.w);
        if (fread(&data.front(), 1, xyzw.w, pFile) != xyzw.w)
        {
            fclose(pFile);
            return  false;
        }
        fclose(pFile);

        return  true;
    }

    /// <summary>
    /// 读取文件中的基本信息，级别，经纬度范围等
    /// </summary>
    bool    FETilePackage::readIndexInfor()
    {
        FileHeader          header;
        _fseeki64(_fileIndex,0,SEEK_SET);
        if(fread(&header,  sizeof(header),1,_fileIndex) != 1)
            return  false;

        /// 读取级别信息
        while (feof(_fileIndex) ==0)
        {
            LevelInfor  lInf;
            LevInf&     fInf    =   lInf;
            __int64     tl      =   _ftelli64(_fileIndex);
            if (fread(&fInf, sizeof(fInf), 1, _fileIndex) == 1)
            {
                int2 off            =   {fInf._end.x - fInf._start.x,fInf._end.y - fInf._start.y};
                /// 计算瓦片的个数
                lInf._allTiles      =   abs(off.x + 1) * abs(off.y + 1);
                lInf._hasProcess    =   0;
                lInf._sucess        =   0;
                lInf._noData        =   0;
                size_t  nCnt        =   (fInf._dataSize - sizeof(LevInf))/ sizeof(PKTLHeader);

                _fseeki64(_fileIndex,fInf._offset,SEEK_SET);

                /// 统一那些存储的数据
                for (size_t i = 0 ;i < nCnt; ++i)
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
                        lInf._noData    +=  1;
                    }
                }
                _fseeki64(_fileIndex, fInf._offset - sizeof(LevInf) + fInf._dataSize, SEEK_SET);

                _levels[lInf._lev]  =   lInf;
            }
            else
            {
                break;
            }
        }
        return  true;
    }

}
