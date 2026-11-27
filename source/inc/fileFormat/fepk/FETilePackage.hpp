#pragma     once
#include    <stdio.h>
#include    <string.h>
#include    <map>
#include    <vector>
#include    <string>
#include    <functional>

#include    "FEMath.hpp"
#include    "FEMutex.hpp"
#include    "FEReference.hpp"
#include    "math/FEAabb2.hpp"
#include    "fileFormat/fepk/FEProjection.hpp"


namespace   FE
{
    class   FETask;

    typedef FEProjection    FEProj;
    #define _TileThreshold  (0.01)

    /// <summary>
    /// 文件版本:沿用 FastEarth 的字节序(v3<<24 | v2<<16 | v1<<8 | v0),
    /// 即 1.0.0.0 对应数值 1,保证与既有 fepk 文件一致
    /// </summary>
    static  constexpr   uint    FEPK_FILE_VERSION  =   1;

    #pragma pack (push,1)
    /// <summary>
    /// 瓦片索引头:记录某个瓦片数据在数据文件中的位置与状态
    /// 该文件不可以被修改
    /// </summary>
    struct  PKTLHeader
    {
        /// <summary>
        /// 有无数据标记,即服务器上是否有该数据 0,无,1,有
        /// </summary>
        uint64  _data:2;
        /// <summary>
        /// 在本文件中是否已经存储 0,无,1,有
        /// </summary>
        uint64  _stored:2;
        /// <summary>
        /// 状态
        /// </summary>
        uint64  _state:6;
        /// <summary>
        /// 数据地址,使用54个bit,最大 2^54
        /// 单个文件最大16K T
        /// </summary>
        uint64  _offset:54;
        /// <summary>
        /// 如果该值 != 0xFFFF 则有效,否则无效。
        /// 使用该字段的意义在于解决网络读取问题(比如云盘):
        /// 先读索引即可得到数据大小,避免再次访问数据文件带来额外 IO。
        /// 该字段最大可存储 64K,超过则需要访问数据文件获取大小
        /// </summary>
        uint16  _dataSize;
        PKTLHeader()
        {
            _data       =   0;
            _stored     =   0;
            _state      =   0;
            _offset     =   0;
            _dataSize   =   0xFFFF;
        }
    };
    #pragma pack(pop)

    /// <summary>
    /// 级别快照:文件头中记录每级索引段的起始偏移,用于快速定位
    /// </summary>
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

    /// <summary>
    /// 级别信息:写入文件使用,不可更改
    /// 该文件可以在后面追加,但保证 sizeof(LevInf) == 256
    /// </summary>
    struct  FE_API  LevInf
    {
        int2    _start;
        int2    _end;
        uint64  _offset;
        uint64  _dataSize;
        uint    _lev;
        uint    _user;
        /// <summary>
        /// 下面扩展使用
        /// </summary>
        char    _reserve[216];
        LevInf()
        {
            memset(this,0,sizeof(LevInf));
        }
        /// <summary>
        /// 根据投影与范围计算瓦片起止编号
        /// </summary>
        /// <param name="aabb">经纬度范围</param>
        /// <param name="prj">投影接口</param>
        /// <param name="lev">级别</param>
        void    init(const aabb2dr& aabb,FE::FEProjection* prj,uint lev);
    };

    /// <summary>
    /// 级别信息(维护管理使用,可更改)
    /// </summary>
    struct  FE_API  LevelInfor :public LevInf
    {
    public:
        /// <summary>
        /// 总的瓦片数量
        /// </summary>
        uint64  _allTiles;
        /// <summary>
        /// 已经处理的数量
        /// </summary>
        uint64  _hasProcess;
        uint64  _sucess;
        uint64  _noData;
    public:
        LevelInfor()
        {
            _allTiles   =   0;
            _hasProcess =   0;
            _sucess     =   0;
            _noData     =   0;
        }
        virtual void    reset()
        {
            _hasProcess =   0;
            _sucess     =   0;
            _noData     =   0;
        }
        /// <summary>
        /// 根据投影与范围计算瓦片起止编号
        /// </summary>
        /// <param name="aabb">经纬度范围</param>
        /// <param name="prj">投影接口</param>
        /// <param name="lev">级别</param>
        void    init(const aabb2dr& aabb,FE::FEProjection* prj,uint lev);
    };

    /// <summary>
    /// 瓦片数据包(.fepk):负责索引文件与数据文件的读写、打包与解包
    /// 移植自 FastEarth FETilePackage,去除了 FEObject 依赖(不需要引擎上下文)
    /// </summary>
    class   FE_API  FETilePackage :public FEReference<uint32_t>
    {
    public:
        using   ArrayLevelInf   =   std::vector<LevelInfor>;
        using   MapLevel        =   std::map<uint,LevelInfor>;
        using   ArrayUint       =   std::vector<uint>;
        using   ArrayByte       =   std::vector<char>;
        using   TileEvent       =   std::function<int(FETilePackage*,const int3&,float)>;
        using   ReadData        =   std::function<size_t(FETilePackage*,size_t,size_t,void*)>;
    public:
        /// <summary>
        /// 文件头:该文件可以在后面追加,但保证 sizeof(FileHeader) == 512
        /// </summary>
        struct  FileHeader
        {
            /// <summary>
            /// 文件标识
            /// </summary>
            char    szMagic[20] =   { "fe.tile.store.data" };
            uint    version     =   FEPK_FILE_VERSION;
            uint    typeId      =   0;
            /// <summary>
            /// 默认 wgs84
            /// </summary>
            uint    wgs84       =   1;
            /// <summary>
            /// 暂时没有使用
            /// </summary>
            uint    flag        =   0;
            uint64  timestamp   =   0;
            real2   vStart;
            real2   vEnd;
            /// <summary>
            /// 级别快照,遇到 0xff 结束
            /// </summary>
            LevSnap levOff[24];
            /// <summary>
            /// 预留空间,保证 sizeof(FileHeader) == 512
            /// </summary>
            char    _reserve[240]   =   {0};
        };

        enum    PKType
        {
            PK_IMAGE,
            PK_DEM,
            PK_VEC,
            PK_QXSY,
            PK_USER,
        };
    public:
        /// <summary>
        /// 读取文件代理:参数依次为 瓦片编号 / 文件路径 / 数据缓冲区 / 任务对象
        /// 外部可以绑定该事件,实现自定义读取过程(例如网络下载)
        /// </summary>
        using   ReadEvent   =   std::function<int(const int3&,const char*,ArrayByte&,FETask*)>;
    protected:
        /// <summary>
        /// 索引文件句柄
        /// </summary>
        FILE*           _fileIndex;
        /// <summary>
        /// 数据文件句柄
        /// </summary>
        FILE*           _fileData;
        /// <summary>
        /// 缓冲索引数据,避免多次访问磁盘
        /// </summary>
        ArrayByte       _indexData;
        /// <summary>
        /// 级别信息,计算产生
        /// </summary>
        MapLevel        _levels;
        /// <summary>
        /// 存储的数据类型 @PKType
        /// </summary>
        uint            _typeId;
        /// <summary>
        /// 当前打开文件的经纬度范围(单位:弧度)
        /// </summary>
        aabb2dr         _aabb;
        /// <summary>
        /// 互斥体
        /// </summary>
        FEMutex         _mutex;
        /// <summary>
        /// 读文件接口代理
        /// </summary>
        ReadEvent       _readEvent;
        /// <summary>
        /// 解决从磁盘文件读取慢的问题:
        /// 如果绑定了外部函数,则调用该函数完成读取动作
        /// </summary>
        ReadData        _readData;
        /// <summary>
        /// 文件名称
        /// </summary>
        char            _szName[FE_PATH_LENGTH];
        /// <summary>
        /// 当前的投影对象
        /// </summary>
        FEProjection*   _prj;
        void*           _user;
    public:
        FETilePackage();
        ~FETilePackage();
        /// <summary>
        /// 文件句柄独占:禁止拷贝,避免同一组 FILE* 被重复关闭
        /// </summary>
        FETilePackage(const FETilePackage&)            =   delete;
        FETilePackage&  operator = (const FETilePackage&)  =   delete;
        /// <summary>
        /// 设置用户数据
        /// </summary>
        void    setUserData(void* user)
        {
            _user   =   user;
        }
        /// <summary>
        /// 获取用户数据
        /// </summary>
        void*   getUserData() const
        {
            return  _user;
        }
        /// <summary>
        /// 判断当前投影是否是 wgs84 类型(默认是 wgs84 投影)
        /// </summary>
        bool            isWGS84() const;
        /// <summary>
        /// 把当前投影转换成 mercator
        /// </summary>
        /// <param name="bMercator">是否是墨卡托投影</param>
        void            setMercator(bool bMercator);
        /// <summary>
        /// 获取投影
        /// </summary>
        FEProjection*   getPrj();
        /// <summary>
        /// 读取文件函数,外部可以扩展使用(例如下载)
        /// 可以被继承子类重写
        /// </summary>
        /// <param name="tileId">瓦片编号</param>
        /// <param name="fileName">文件名称</param>
        /// <param name="datas">数据读取到给定的缓冲区,缓冲区大小可能大于数据大小,通过返回值判断读取的大小</param>
        /// <param name="task">任务对象</param>
        /// <return>&lt; 0 : 失败,&gt; 0 : 成功读取的字节数</return>
        virtual int     readFile(const int3& tileId,const char* fileName,ArrayByte& datas,FETask* task = 0);
        /// <summary>
        /// 获取读取代理事件
        /// </summary>
        ReadEvent&      getReadEvent();
        /// <summary>
        /// 获取读取代理函数
        /// </summary>
        ReadData&       getReadData()
        {
            return  _readData;
        }
        /// <summary>
        /// 获取文件类型Id
        /// </summary>
        uint            getTypeId();
        /// <summary>
        /// 获取文件名称
        /// </summary>
        const char*     getFileName() const;
        /// <summary>
        /// 获取包围盒大小
        /// </summary>
        /// <return>返回经纬度范围(单位弧度)</return>
        aabb2dr         getAabb() const;
        /// <summary>
        /// 设置文件路径名称
        /// </summary>
        void            setFilePathName(const char* pathName);
        /// <summary>
        /// 设置包围盒大小
        /// </summary>
        /// <param name="aabb">经纬度范围(单位弧度)</param>
        void            setAabb(const aabb2dr& aabb);
        /// <summary>
        /// 设置级别数据
        /// </summary>
        /// <param name="levs">级别数组</param>
        void            setLevels(const ArrayUint& levs);
        /// <summary>
        /// 级别数据转换成字符串
        /// </summary>
        std::string     levToString() const;
        /// <summary>
        /// 加载数据文件,只读方式打开
        /// </summary>
        /// <param name="fileName">文件名称</param>
        /// <param name="cacheIndex">是否把索引数据缓存到内存</param>
        /// <return>true:成功,false:失败</return>
        bool    openForRead(const char* fileName,bool cacheIndex = false);
        /// <summary>
        /// 加载数据文件,为了下载使用
        /// </summary>
        /// <param name="fileName">文件名称</param>
        /// <return>true:成功,false:失败</return>
        bool    openForDownload(const char* fileName);
        /// <summary>
        /// 加载数据文件,为了更新使用
        /// </summary>
        /// <param name="fileName">文件名称</param>
        /// <return>true:成功,false:失败</return>
        bool    openForUpdate(const char* fileName);
        /// <summary>
        /// 读取数据
        /// </summary>
        bool    readTile(int c,int r,int z,ArrayByte& data);
        /// <summary>
        /// 判断给定的瓦片编号是否属于当前数据包
        /// </summary>
        /// <param name="c">列号</param>
        /// <param name="r">行号</param>
        /// <param name="z">级别</param>
        bool    containTile(int c,int r,int z);
        /// <summary>
        /// 判断给定的瓦片编号是否有数据
        /// </summary>
        /// <param name="c">列号</param>
        /// <param name="r">行号</param>
        /// <param name="z">级别</param>
        bool    tileIsStored(int c,int r,int z);
        /// <summary>
        /// 读取瓦片的头信息
        /// 如果被读取的瓦片编号不在文件范围内,返回 false;
        /// 如果文件读取失败返回 false
        /// </summary>
        /// <param name="tileId">瓦片编号</param>
        /// <param name="header">输出的瓦片头信息</param>
        bool    readTileHeader(const int3& tileId,PKTLHeader& header);
        /// <summary>
        /// 读取瓦片的大小
        /// </summary>
        /// <param name="offset">偏移量</param>
        /// <param name="size">输出大小</param>
        /// <return>true:成功,false:失败</return>
        bool    readTileSize(uint64 offset,uint& size);
        /// <summary>
        /// 读取瓦片数据
        /// </summary>
        /// <param name="offset">偏移量</param>
        /// <param name="data">输入缓冲区地址</param>
        /// <param name="length">输入缓冲区长度</param>
        /// <return>失败: -1,0 表示无数据,大于 0 : 读取的长度</return>
        int     readTileData(uint64 offset,void* data,uint length);
        /// <summary>
        /// 将给定经纬度范围的数据以及级别打包
        /// </summary>
        /// <param name="dir">瓦片数据文件夹</param>
        /// <param name="ext">瓦片文件扩展名</param>
        /// <param name="fileName">打包后的文件名</param>
        /// <param name="vStart">开始经纬度</param>
        /// <param name="vEnd">结束经纬度</param>
        /// <param name="levs">要打包的级别</param>
        /// <param name="typeId">数据存储的类型Id</param>
        /// <return>true:成功,false:失败</return>
        bool    startPack(
              const char* dir
            , const char* ext
            , const char* fileName
            , const real2& vStart
            , const real2& vEnd
            , const ArrayUint& levs
            , uint typeId = PK_IMAGE);
        /// <summary>
        /// 解压数据
        /// </summary>
        /// <param name="path">输出路径</param>
        bool    unPack(const char* path);
        /// <summary>
        /// 解压数据
        /// </summary>
        /// <param name="path">输出路径</param>
        /// <param name="levs">解压的级别</param>
        bool    unPack(const char* path,const ArrayUint& levs);
        /// <summary>
        /// 开始收集文件
        /// </summary>
        /// <param name="dir">路径</param>
        /// <param name="ext">扩展名</param>
        void    startCollect(const char* dir,const char* ext);
        /// <summary>
        /// 创建文件
        /// </summary>
        /// <param name="vStart">开始经纬度</param>
        /// <param name="vEnd">结束经纬度</param>
        /// <param name="levs">级别列表</param>
        /// <param name="fileName">保存文件名称</param>
        /// <param name="typeId">数据类型</param>
        /// <param name="wgs84">是否是 wgs84 投影</param>
        /// <return>true:成功,false:失败</return>
        bool    create(const real2& vStart,const real2& vEnd,const ArrayUint& levs,const char* fileName,uint typeId,bool wgs84);
        /// <summary>
        /// 计算级别与范围信息(不写文件)
        /// </summary>
        void    calcMapInfor(const real2& vStart,const real2& vEnd,const ArrayUint& levs,bool wgs84);
        /// <summary>
        /// 把本地瓦片文件添加到数据包
        /// </summary>
        /// <param name="pFileName">瓦片文件路径</param>
        /// <param name="c">列</param>
        /// <param name="r">行</param>
        /// <param name="l">级别</param>
        /// <return>true:成功,false:失败</return>
        bool    addFile(const char* pFileName,int c,int r,int l);
        /// <summary>
        /// 内存数据写入文件
        /// </summary>
        /// <param name="buf">数据地址</param>
        /// <param name="len">数据长度</param>
        /// <param name="c">列</param>
        /// <param name="r">行</param>
        /// <param name="l">级别</param>
        /// <return>true:成功,false:失败</return>
        bool    addData(const char* buf,size_t len, int c, int r, int l);
        /// <summary>
        /// 给定行列号级别,获取索引文件数据的位置
        /// </summary>
        /// <param name="c">列</param>
        /// <param name="r">行</param>
        /// <param name="l">级别</param>
        /// <return>数据在文件中的位置</return>
        uint64  getIndexOffset(int c, int r, int l);
        /// <summary>
        /// 给定行列号级别,获取数据文件数据的位置
        /// </summary>
        /// <param name="c">列</param>
        /// <param name="r">行</param>
        /// <param name="l">级别</param>
        /// <return>数据在文件中的位置</return>
        uint64  getDataOffset(int c, int r, int l);
        /// <summary>
        /// 给定行列号级别,获取瓦片头信息
        /// </summary>
        /// <param name="c">列</param>
        /// <param name="r">行</param>
        /// <param name="l">级别</param>
        /// <param name="header">返回的数据头</param>
        /// <return>获取成功返回 true</return>
        bool    getTileHeader(int c,int r,int l,PKTLHeader& header);
        /// <summary>
        /// 关闭文件,包含数据与索引
        /// </summary>
        void    closeFile();
        /// <summary>
        /// 更新统计数据,影响 getTileCount/hasProcessTiles/hasSucessed/noData
        /// </summary>
        void    updateCounts();
        /// <summary>
        /// 获取瓦片个数,行数 * 列数
        /// </summary>
        uint64  getTileCount() const;
        /// <summary>
        /// 获取已经处理瓦片个数
        /// </summary>
        uint64  hasProcessTiles() const;
        /// <summary>
        /// 获取已经处理成功瓦片个数
        /// </summary>
        uint64  hasSucessed() const;
        /// <summary>
        /// 获取无数据瓦片个数
        /// </summary>
        uint64  noData() const;
        /// <summary>
        /// 获取级别信息
        /// </summary>
        const   MapLevel&   getMapLevel() const;
        /// <summary>
        /// 获取级别信息
        /// </summary>
        MapLevel&           getMapLevel();
        /// <summary>
        /// 获取级别列表
        /// </summary>
        ArrayUint   getLevels() const;
        /// <summary>
        /// 追加层级信息
        /// </summary>
        /// <param name="levels">追加的级别列表</param>
        bool    appendLevels(const ArrayUint& levels);
    public:
        /// <summary>
        /// 向索引文件中追加层级信息(目前只支持 wgs84 投影)
        /// </summary>
        /// <param name="pIndexFile">索引文件全路径</param>
        /// <param name="levels">追加的级别列表</param>
        static  bool    appendLevel(const char* pIndexFile,const ArrayUint& levels);
        /// <summary>
        /// 判断文件是否存在
        /// </summary>
        static  bool    isFileExist(const char* fileName);
        /// <summary>
        /// 读取文件头数据,主要用于获取快照信息
        /// </summary>
        /// <param name="fileName">文件名称</param>
        /// <param name="header">文件头信息</param>
        /// <return>true:成功,false:失败</return>
        static  bool    readFileHeader(const char* fileName,FileHeader& header);
        /// <summary>
        /// 直接读取瓦片头信息
        /// </summary>
        /// <param name="prj">投影对象</param>
        /// <param name="fileName">文件名称</param>
        /// <param name="key">瓦片编号</param>
        /// <param name="header">瓦片的信息头</param>
        /// <return>true:成功,false:失败</return>
        static  bool    readTileHeader(FEProj* prj,const char* fileName,const int3& key,PKTLHeader& header);
        static  bool    readTileHeader(const char* fileName,uint64 off,PKTLHeader& header);
        /// <summary>
        /// 直接读取瓦片数据信息
        /// </summary>
        /// <param name="fileName">文件名称</param>
        /// <param name="key">瓦片编号</param>
        /// <param name="off">数据在文件中的偏移量</param>
        /// <param name="bufs">返回的数据信息</param>
        /// <return>true:成功,false:失败</return>
        static  bool    readTileData(const char* fileName,const int3& key,uint64 off,ArrayByte& bufs);
        /// <summary>
        /// 根据给定的经纬度范围以及级别,获取瓦片范围的大小
        /// </summary>
        /// <param name="prj">投影对象</param>
        /// <param name="aabb">经纬度范围</param>
        /// <param name="lev">级别</param>
        /// <return>范围大小</return>
        static  int2    getTileRangeSize(FEProj* prj,const aabb2dr& aabb,int lev);
        static  int2    getTileRangeSize(FEProj* prj,const real2& vMin,const real2& vMax,int lev);
        /// <summary>
        /// 根据给定的经纬度范围以及级别,获取瓦片起始编号
        /// </summary>
        /// <param name="prj">投影对象</param>
        /// <param name="aabb">经纬度范围</param>
        /// <param name="lev">级别</param>
        /// <return>瓦片开始编号</return>
        static  int2    getTileStart(FEProj* prj,const aabb2dr& aabb,int lev);
        static  int2    getTileStart(FEProj* prj,const real2& vMin,const real2& vMax,int lev);
        /// <summary>
        /// 根据给定的经纬度范围以及级别,获取瓦片结束编号
        /// </summary>
        /// <param name="prj">投影对象</param>
        /// <param name="aabb">经纬度范围</param>
        /// <param name="lev">级别</param>
        /// <return>瓦片结束编号</return>
        static  int2    getTileEnd(FEProj* prj,const aabb2dr& aabb,int lev);
        static  int2    getTileEnd(FEProj* prj,const real2& vMin,const real2& vMax,int lev);
        /// <summary>
        /// 创建目录(递归)
        /// </summary>
        static  bool    createDir(const char* dir);
    protected:
        /// <summary>
        /// 写入级别数据到文件
        /// 内部访问了文件的当前位置信息;
        /// 如果是追加形式增加级别数据,一定要把文件指针移动到文件末尾
        /// </summary>
        /// <param name="prj">投影对象</param>
        /// <param name="wgs84">是否是 wgs84 投影</param>
        /// <param name="pFile">文件句柄</param>
        /// <param name="header">文件头,输入也是输出,增加级别后回写快照</param>
        /// <param name="vStart">开始经纬度</param>
        /// <param name="vEnd">结束经纬度</param>
        /// <param name="lev">级别的信息</param>
        /// <return>返回写入的瓦片个数</return>
        static  uint64  writeLevel(FE::FEProjection* prj,bool wgs84,FILE* pFile,FileHeader& header,const real2& vStart,const real2& vEnd,uint lev,MapLevel* levels = nullptr);
        /// <summary>
        /// 数据写入到文件
        /// </summary>
        /// <param name="buf">数据地址</param>
        /// <param name="len">数据长度</param>
        /// <param name="c">列</param>
        /// <param name="r">行</param>
        /// <param name="l">级别</param>
        /// <return>true:成功,false:失败</return>
        bool    addDataIn(const char* buf,size_t len, int c, int r, int l);
        /// <summary>
        /// 加载数据文件
        /// </summary>
        /// <param name="fileName">文件名称</param>
        /// <param name="mode">打开方式</param>
        /// <param name="cacheIndex">是否缓存索引数据</param>
        bool    openWithMode(const char* fileName,const char* mode = "rb",bool cacheIndex = false);
        /// <summary>
        /// 检查索引文件是否合法
        /// </summary>
        bool    checkIndexFile(FILE* file);
        /// <summary>
        /// 检查数据文件是否合法
        /// </summary>
        bool    checkDataFile(FILE* file);
        /// <summary>
        /// 读取文件中的基本信息(级别、经纬度范围等)
        /// </summary>
        bool    readIndexInfor(bool cacheIndex = false);
        /// <summary>
        /// 创建索引文件
        /// </summary>
        /// <param name="vStart">开始经纬度</param>
        /// <param name="vEnd">结束经纬度</param>
        /// <param name="levs">级别列表</param>
        /// <param name="fileName">索引文件名称</param>
        /// <param name="typeId">数据类型</param>
        /// <return>成功返回文件句柄,失败返回 nullptr</return>
        FILE*   createIndex(const real2& vStart,const real2& vEnd,const ArrayUint& levs,const char* fileName,uint typeId);
        /// <summary>
        /// 临时,或许需要去掉:按文件名推算墨卡托瓦片范围
        /// </summary>
        void    calcStartEndMercator(int2& vStart,int2& vEnd,int lev);
    private:
        /// <summary>
        /// 写入级别数据到文件
        /// 内部访问了文件的当前位置信息;
        /// 如果是追加形式增加级别数据,一定要把文件指针移动到文件末尾
        /// </summary>
        /// <param name="pFile">文件句柄</param>
        /// <param name="header">文件头,输入也是输出,增加级别后回写快照</param>
        /// <param name="vStart">开始经纬度</param>
        /// <param name="vEnd">结束经纬度</param>
        /// <param name="lev">级别的信息</param>
        /// <return>返回是否成功写入</return>
        bool    writeLevel(FILE* pFile, FileHeader& header, const real2& vStart, const real2& vEnd, uint lev);
    };

    using   PackagePtr  =   FERef<FETilePackage>;
}
