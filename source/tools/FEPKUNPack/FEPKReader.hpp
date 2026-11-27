#pragma     once
#include	<map>
#include	<vector>

#include	"FEPKReaderApi.h"

using   DWORD   =   unsigned long;
using   BYTE    =   unsigned char;
using   WORD    =   unsigned short;
namespace   FE
{
    #define     MAKE_VERSION(v3,v2,v1,v0)   ((DWORD)(((BYTE)(v0)|((WORD)((BYTE)(v1))<<8))|(((DWORD)(BYTE)(v2))<<16)) | (((DWORD)(BYTE)(v3))<<24))


    struct  int2
    {
        int x;
        int y;
    };

    struct  int3
    {
        int x;
        int y;
        int z;
    };
    struct  int4
    {
        int x;
        int y;
        int z;
        int w;
    };
    struct  real2
    {
        real x;
        real y;
    };
    #define _TileThreshold  (0.01)

    typedef FEPHHeader  PKTLHeader;

    struct  LevSnap
    {
        uint64  _lev:8;
        uint64  _offset:56;
        LevSnap()
        {
            _lev    =   0xff;
            _offset =   0;
        }
    };
    /// 写入文件使用，不可更改
    /// 该文件可以在后面追加，但保证下面条件
    /// sizeof(LevInf) == 256
    struct LevInf
    {
        int2    _start;
        int2    _end;
        uint64  _offset;
        uint64  _dataSize;
        uint    _lev;
        uint    _user;
        /// 下面扩展使用
        char    _reserve[216];
        LevInf()
        {
            memset(this,0,sizeof(LevInf));
        }
    };
    /// 维护管理使用，可更改
    struct  LevelInfor :public LevInf
    {
    public:
        /// 总的瓦片数量
        uint64  _allTiles;
        /// 已经处理的数量
        uint64  _hasProcess;
        uint64  _sucess;
        uint64  _noData;

        LevelInfor()
        {
            _allTiles   =   0;
            _hasProcess =   0;
            _sucess     =   0;
            _noData     =   0;
        }
        /// <summary>
        /// 重置处理进度统计
        /// </summary>
        virtual void    reset()
        {
            _hasProcess =   0;
            _sucess     =   0;
            _noData     =   0;
        }
    };

    class   FETilePackage
    {
    public:
        /// 该文件可以在后面追加，但保证下面条件
        /// sizeof(FileHeader) == 512
        struct  FileHeader
        {
            /// 文件标识
            char    szMagic[20] =   { "fe.tile.store.data" };
            uint    version     =   MAKE_VERSION(1, 0, 0, 0);
            uint    typeId      =   0;
            /// 默认wgs84
            uint    wgs84       =   1;
            /// 暂时没有使用
            uint    flag        =   0;
            uint64  timestamp   =   0;
            real2   vStart;
            real2   vEnd;
            /// 下面三个变量存储快照，作为快速计算使用
            /// 标记级别,遇到0xff，结束
            LevSnap levOff[24];
            /// sizeof(FileHeader) = 512
            /// 预留空间
            char    _reserve[240];
        };

        enum PKType
        {
            PK_IMAGE ,
            PK_DEM,
            PK_VEC,
            PK_QXSY,
            PK_USER,
        };

    public:
        typedef std::vector<LevelInfor>                                         ArrayLevelInf;
        typedef std::map<uint,LevelInfor>                                       MapLevel;
        typedef std::vector<uint>                                               ArrayUint;
        typedef std::vector<char>                                               ArrayByte;
    public:
        /// 索引文件句柄
        FILE*           _fileIndex;
        /// 数据文件句柄
        FILE*           _fileData;
        /// 级别信息，计算产生
        MapLevel        _levels;
        /// 存储的数据类型@PKType
        uint            _typeId;
    public:
        /// <summary>
        /// 构造，初始化文件句柄与数据类型
        /// </summary>
        FETilePackage();
        /// <summary>
        /// 析构，关闭已打开的索引与数据文件
        /// </summary>
        ~FETilePackage();

        /// <summary>
        /// 给定行列号级别，获取数据文件数据的位置
        /// </summary>
        /// <param name="c">列</param>
        /// <param name="r">行</param>
        /// <param name="l">级别</param>
        /// <return>数据在文件中的位置</param>
        uint64  getDataOffset(int c, int r, int l);
        /// <summary>
        /// 获取瓦片的头信息
        /// </summary>
        /// <param name="c">列</param>
        /// <param name="r">行</param>
        /// <param name="l">级别</param>
        /// <param name="header">输出瓦片头信息</param>
        /// <return>成功返回 true</return>
        bool    getTileHeader(int c, int r, int l, PKTLHeader& header);
        /// <summary>
        /// 给定行列号级别，获取索引文件数据的位置
        /// </summary>
        /// <param name="c">列</param>
        /// <param name="r">行</param>
        /// <param name="l">级别</param>
        /// <return>数据在文件中的位置</param>
        uint64  getIndexOffset(int c, int r, int l);

        /// <summary>
        /// 加载数据文件
        /// </summary>
        /// <param name="fileName">文件全路径</param>
        /// <param name="mode">打开方式，如 "rb"</param>
        /// <return>成功返回 true</return>
        bool    openWithMode(const char* fileName, const char* mode);
        /// <summary>
        /// 读取数据
        /// </summary>
        /// <param name="c">列</param>
        /// <param name="r">行</param>
        /// <param name="z">级别</param>
        /// <param name="data">输出瓦片数据</param>
        /// <return>成功返回 true</return>
        bool    readTile(int c,int r,int z,ArrayByte& data);

        /// <summary>
        /// 从指定文件读取瓦片数据
        /// </summary>
        /// <param name="fileName">数据文件全路径</param>
        /// <param name="key">瓦片行列号与级别</param>
        /// <param name="off">数据在文件中的偏移</param>
        /// <param name="data">输出瓦片数据</param>
        /// <return>成功返回 true</return>
        bool    readTileData(const char* fileName, const int3& key, uint64  off, ArrayByte& data);
        /// <summary>
        /// 读取瓦片的大小
        /// </summary>
        /// <param name="offset">偏移量</param>
        /// <param name="size">输出大小</param>
        /// <return>ture : false</return>
        bool    readTileSize(uint64 offset,uint& size);
        /// <summary>
        /// 读取瓦片数据
        /// </summary>
        /// <param name="offset">偏移量</param>
        /// <param name="data">输入缓冲区地址</param>
        /// <param name="length">输入缓冲区长度</param>
        /// <return>失败: -1,0,无数据，大于0:读取的长度</return>
        int     readTileData(uint64 offset,void* data,uint length);
        /// <summary>
        /// 读取文件中的基本信息，级别，经纬度范围等
        /// </summary>
        /// <return>成功返回 true</return>
        bool    readIndexInfor();

        /// <summary>
        /// 关闭索引与数据文件
        /// </summary>
        void    closeFile();
        /// <summary>
        /// 判断给定行列号与级别的瓦片是否在数据范围内
        /// </summary>
        /// <param name="c">列</param>
        /// <param name="r">行</param>
        /// <param name="z">级别</param>
        /// <return>存在返回 true</return>
        bool    containTile(int c, int r, int z)
        {
            /// 多线程读取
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
    };

}
