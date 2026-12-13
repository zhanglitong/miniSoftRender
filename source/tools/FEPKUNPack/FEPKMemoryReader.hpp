#pragma     once
#include	"fileFormat/db/fepk/FETilePackage.hpp"

namespace   FE
{
    using   PackageBytes    =   FETilePackage::ArrayByte;
    /// <summary>
    /// 该类设计目: 把package读取到内存，在从内存进行转换读取操作
    /// </summary>
    class   FEPKMemoryReader
    {
    protected:
        FETilePackage&  _pack;
        PackageBytes    _datas;
        /// 索引文件内容，多线程读取时不再访问共享的文件句柄
        PackageBytes    _indexs;
    public:
        FEPKMemoryReader(FETilePackage& pack);
        /// <summary>
        /// 打开文件
        /// </summary>
        /// <param name="fileName"></param>
        /// <returns></returns>
        bool    open(const char* fileName );
        /// <summary>
        /// 读取数据
        /// </summary>
        /// <param name="c"></param>
        /// <param name="r"></param>
        /// <param name="z"></param>
        /// <param name="data"></param>
        /// <returns></returns>
        bool    readTile(int c,int r,int z,PackageBytes& data);
    };
}
