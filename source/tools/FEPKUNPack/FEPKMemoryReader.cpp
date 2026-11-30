#include	"FEPKMemoryReader.hpp"

namespace   FE
{
    FEPKMemoryReader::FEPKMemoryReader(FETilePackage& pack)
        :_pack(pack)
    {}

    bool    FEPKMemoryReader::open(const char* fileName )
    {
        FILE*   pFile   =   fopen(fileName,"rb");
        if (pFile == nullptr)
            return  false;
        _fseeki64(pFile,0,SEEK_END);
        size_t  nLen    =   _ftelli64(pFile);
        _fseeki64(pFile,0,SEEK_SET);
        _datas.resize(nLen);
        fread(&_datas[0],1,nLen,pFile);
        fclose(pFile);
        if (_datas.empty())
            return  false;

        /// 把索引文件也载入内存，多线程读取时避免访问共享的文件句柄
        char    szIdx[1024] =   { 0 };
        sprintf(szIdx, "%s.idx", fileName);
        pFile   =   fopen(szIdx, "rb");
        if (pFile == nullptr)
            return  false;
        _fseeki64(pFile,0,SEEK_END);
        nLen    =   _ftelli64(pFile);
        _fseeki64(pFile,0,SEEK_SET);
        _indexs.resize(nLen);
        if (nLen > 0)
        {
            fread(&_indexs[0],1,nLen,pFile);
        }
        fclose(pFile);
        return  !_indexs.empty();
    }
    bool    FEPKMemoryReader::readTile(int c,int r,int z,PackageBytes& data)
    {
        if (!_pack.containTile(c,r,z))
            return  false;

        /// 索引在内存中查表，不再读写共享的索引文件句柄，可多线程并发调用
        uint64  indexOffset =   _pack.getIndexOffset(c,r,z);
        if (indexOffset == 0 || indexOffset + sizeof(PKTLHeader) > _indexs.size())
        {
            return  false;
        }
        PKTLHeader  header;
        memcpy(&header, &_indexs[indexOffset], sizeof(header));

        uint64  dataOffset  =   header._offset;
        if (dataOffset == 0 || dataOffset + sizeof(int4) > _datas.size())
        {
            return  false;
        }
        int4    xyzw;
        memcpy(&xyzw, &_datas[dataOffset], sizeof(xyzw));
        if (xyzw.x != c || xyzw.y != r || xyzw.z != z || xyzw.w <= 0)
        {
            return  false;
        }

        dataOffset  +=  sizeof(xyzw);
        if (dataOffset + xyzw.w > _datas.size())
        {
            return  false;
        }
        data.resize(xyzw.w);
        memcpy(&data.front(), &_datas[dataOffset], xyzw.w);
        return  true;
    }
}
