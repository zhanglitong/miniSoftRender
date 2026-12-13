/// test.fepk
/// FETilePackage / FETilePackageTool 及投影、几何、信号量依赖的纯逻辑单元测试。
/// 覆盖:
///   1. taabb2 / aabb2dr  : 默认值、setExtents 纠正、拷贝、宽度/高度/中心、包含判断
///   2. FECountSemaphore  : 计数消费、超时、批量释放
///   3. FEProjection3DWGS84: 瓦片大小/编号/范围、经纬高与世界坐标互转、法线、包围盒
///   4. FEProjection2DMercator + FESpatialReference: 瓦片大小/编号/范围、经纬度与瓦片互转
///   5. FETilePackage     : 结构体布局、创建/写入/读取、索引头、统计、追加级别、解包、
///                          静态工具函数(读写头/数据、瓦片起止与范围)
///   6. FETilePackageTool : 构造状态、线程打包、同步解包

#include    <cstdio>
#include    <cstring>
#include    <cmath>
#include    <string>
#include    <memory>
#include    <chrono>
#include    <thread>
#include    <vector>
#include    <filesystem>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/fileFormat/db/fepk/FETilePackage.hpp"
#include    "../../inc/fileFormat/db/fepk/FETilePackageTool.hpp"
#include    "../../inc/fileFormat/db/fepk/FEProjection3DWGS84.hpp"
#include    "../../inc/fileFormat/db/fepk/FEProjection2DMercator.hpp"

using   namespace   FE;

/// 真实 fepk 包验证(定义在 real_package.cpp),由命令行参数触发
int     runRealPackageTest(const char* fileName,FEContext& ctx);
/// 与具体文件无关的包验证脚本(定义在 real_package.cpp)
int     runPackageVerification(const char* fileName,FEContext& ctx,bool verbose,bool fullScan);
/// 快速统计(只读索引),定义在 real_package.cpp
int     printPackageStats(const char* fileName);

namespace
{
    int     g_pass  =   0;
    int     g_fail  =   0;

    void    check(bool ok,const char* msg,int line)
    {
        if (ok)
        {
            ++g_pass;
            printf("[PASS] %s\n",msg);
        }
        else
        {
            ++g_fail;
            printf("[FAIL] %s (main.cpp:%d)\n",msg,line);
        }
        fflush(stdout);
    }

    bool    near(real a,real b,real eps = 1e-9)
    {
        return  std::fabs(a - b) <= eps;
    }

    bool    near2(const real2& v,real x,real y,real eps = 1e-9)
    {
        return  near(v.x,x,eps) && near(v.y,y,eps);
    }

    bool    near3(const real3& v,real x,real y,real z,real eps = 1e-9)
    {
        return  near(v.x,x,eps) && near(v.y,y,eps) && near(v.z,z,eps);
    }

    std::string readAll(const std::filesystem::path& file)
    {
        std::string     text;
        FILE*           pFile   =   fopen(file.string().c_str(),"rb");
        if (pFile == nullptr)
        {
            return  text;
        }
        char    buf[256];
        size_t  n   =   0;
        while ((n = fread(buf,1,sizeof(buf),pFile)) > 0)
        {
            text.append(buf,n);
        }
        fclose(pFile);
        return  text;
    }

    bool    writeAll(const std::filesystem::path& file,const std::string& text)
    {
        FILE*   pFile   =   fopen(file.string().c_str(),"wb");
        if (pFile == nullptr)
        {
            return  false;
        }
        bool    ok  =   fwrite(text.data(),1,text.size(),pFile) == text.size();
        fclose(pFile);
        return  ok;
    }

    /// <summary>
    /// 1. 二维包围盒
    /// </summary>
    void    testAabb2()
    {
        aabb2dr box;
        check(near2(box._minimum,-0.5,-0.5) && near2(box._maximum,0.5,0.5)
            ,"aabb2: default extents are -0.5..0.5",__LINE__);

        box.setExtents(real2(1,1),real2(2,3));
        check(near2(box._minimum,1,1) && near2(box._maximum,2,3)
            ,"aabb2: setExtents keeps order",__LINE__);
        check(near(box.width(),1) && near(box.height(),2)
            ,"aabb2: width/height",__LINE__);
        check(near2(box.center(),1.5,2)
            ,"aabb2: center",__LINE__);
        check(box.contain(real2(1.5,2)) && !box.contain(real2(0,0))
            ,"aabb2: contain",__LINE__);

        /// 反向输入应被纠正
        aabb2dr rev;
        rev.setExtents(real2(2,3),real2(1,1));
        check(near2(rev._minimum,1,1) && near2(rev._maximum,2,3)
            ,"aabb2: setExtents normalizes reversed input",__LINE__);

        /// 四参数版本、拷贝与赋值
        aabb2dr quad(3,4,5,6);
        check(near2(quad._minimum,3,4) && near2(quad._maximum,5,6)
            ,"aabb2: 4-arg constructor",__LINE__);
        aabb2dr copy(quad);
        check(near2(copy._minimum,3,4) && near2(copy._maximum,5,6)
            ,"aabb2: copy constructor",__LINE__);
        copy.setExtents(real2(10,10),real2(20,20));
        aabb2dr assign;
        assign     =   copy;
        check(near2(assign._minimum,10,10) && near2(assign._maximum,20,20)
            ,"aabb2: operator=",__LINE__);

        check(quad.getMinimum().x == 3 && quad.getMaximum().y == 6
            ,"aabb2: getMinimum/getMaximum",__LINE__);
    }

    /// <summary>
    /// 2. 计数信号量
    /// </summary>
    void    testSemaphore()
    {
        FECountSemaphore sem(10,0);
        check(!sem.wait(1),"semaphore: wait on empty times out",__LINE__);

        sem.set(2);
        check(sem.wait(0) && sem.wait(0),"semaphore: consumes released count",__LINE__);
        check(!sem.wait(1),"semaphore: count exhausted",__LINE__);

        sem.create(10,1);
        check(sem.wait(100),"semaphore: create resets count",__LINE__);
    }

    /// <summary>
    /// 3. WGS84 投影
    /// </summary>
    void    testWgs84()
    {
        FEProjection3DWGS84 prj;

        check(near2(prj.getTileSize(0),PI,PI) && near2(prj.getTileSize(1),PI * 0.5,PI * 0.5)
            ,"wgs84: tile size per level",__LINE__);

        int2 id0    =   prj.getTileId(real2(0,0),0);
        check(id0.x == 1 && id0.y == 0,"wgs84: tile id at (0,0) level 0",__LINE__);

        int2 idEdge =   prj.getTileId(real2(PI,HALF_PI),0);
        check(idEdge.x == 1 && idEdge.y == 0,"wgs84: tile id clamps east/north edge",__LINE__);

        int2 idSouth   =   prj.getTileId(real2(-PI,-HALF_PI * 0.5),1);
        check(idSouth.x == 0 && idSouth.y == 1,"wgs84: tile id in south hemisphere",__LINE__);

        /// 范围取中间点
        int2 idMid  =   prj.getTileId(real2(-0.5,-0.5),real2(0.5,0.5),0);
        check(idMid.x == 1 && idMid.y == 0,"wgs84: tile id from range center",__LINE__);

        aabb2dr range   =   prj.getRange(int3(0,0,0));
        check(near(range._minimum.x,-PI) && near(range._maximum.x,0)
            && near(range._minimum.y,-HALF_PI) && near(range._maximum.y,HALF_PI)
            ,"wgs84: getRange of tile (0,0,0)",__LINE__);

        /// 经纬高 <-> 世界坐标
        real3   lla(0.5,0.3,123.4);
        real3   world   =   prj.longLatToWorld(lla);
        real3   back    =   prj.worldToLongLat(world);
        check(near3(back,lla.x,lla.y,lla.z,1e-4)
            ,"wgs84: longLat->world->longLat round trip",__LINE__);

        real3   world2;
        prj.longLatToWorld(lla,world2);
        check(near3(world2,world.x,world.y,world.z)
            ,"wgs84: out-param overload matches return overload",__LINE__);

        /// 法线指向球心
        real3   up  =   prj.normalize(world);
        real    len =   std::sqrt(up.x * up.x + up.y * up.y + up.z * up.z);
        real    dot =   up.x * world.x + up.y * world.y + up.z * world.z;
        check(near(len,1.0,1e-9) && dot < 0,"wgs84: normalize points inward",__LINE__);

        /// getUp 与位置同向
        real3   upPos   =   prj.getUp(real2(lla.x,lla.y));
        real    dotUp   =   upPos.x * world.x + upPos.y * world.y + upPos.z * world.z;
        check(dotUp > 0,"wgs84: getUp agrees with position",__LINE__);

        aabb3dr aabb    =   prj.getAabb();
        check(aabb._maximum.x >= WGS_84_RADIUS_EQUATOR - 1.0
            && aabb._minimum.z <= -WGS_84_RADIUS_EQUATOR + 1.0
            ,"wgs84: getAabb covers earth",__LINE__);
        check(prj.isSphere() && !prj.isMercator()
            ,"wgs84: projection flags",__LINE__);
    }

    /// <summary>
    /// 4. 墨卡托投影与空间参考
    /// </summary>
    void    testMercator()
    {
        FEProjection2DMercator prj;

        check(near2(prj.getTileSize(0),TWO_PI,PI) && near2(prj.getTileSize(1),PI,PI * 0.5)
            ,"mercator: tile size per level",__LINE__);

        int2    id0 =   prj.getTileId(real2(0,0),0);
        check(id0.x == 0 && id0.y == 0,"mercator: tile id at (0,0) level 0",__LINE__);

        int2    id1 =   prj.getTileId(real2(0,0),1);
        check(id1.x == 1 && id1.y == 1,"mercator: tile id at (0,0) level 1",__LINE__);

        /// 接口输入为弧度:90 度经度在第 2 级应落在第 3 列
        int2    idRad   =   prj.getTileId(real2(DEG2RAD(90),0),2);
        check(idRad.x == 3 && idRad.y == 2,"mercator: tile id converts radians to degrees",__LINE__);

        /// 世界坐标 -> 经纬度往返(不能有整数截断)
        real2   lonlatIn(DEG2RAD(30),DEG2RAD(20));
        real3   worldIn =   prj.longLatToWorld(real3(lonlatIn.x,lonlatIn.y,0));
        real3   lonlatBack  =   prj.worldToLongLat(worldIn);
        check(near(lonlatBack.x,lonlatIn.x,1e-9) && near(lonlatBack.y,lonlatIn.y,1e-9)
            ,"mercator: longLat->world->longLat round trip",__LINE__);

        /// 世界坐标原点应映射到经纬度原点
        real3   world   =   prj.longLatToWorld(real3(0,0,0));
        check(near2(real2(world.x,world.y),0,0,1e-6)
            ,"mercator: origin maps to world origin",__LINE__);

        real2   size    =   prj.worldSize();
        check(size.x > 0 && size.y > 0,"mercator: world size is positive",__LINE__);

        aabb2dr range   =   prj.getRange(int3(0,0,1));
        real2   tile    =   size * 0.5;
        check(near(range.width(),tile.x,1e-6) && near(range.height(),tile.y,1e-6)
            ,"mercator: getRange size equals world/2 at level 1",__LINE__);

        check(!prj.isSphere() && prj.isMercator()
            ,"mercator: projection flags",__LINE__);

        /// 经度范围 -180..180 度(弧度)
        real2   longRange   =   prj.longRange();
        check(near(longRange.x,DEG2RAD(-180),1e-9) && near(longRange.y,DEG2RAD(180),1e-9)
            ,"mercator: longRange",__LINE__);

        /// FESpatialReference 静态换算
        check(FESpatialReference::long2tilex(-180,0) == 0
            && FESpatialReference::long2tilex(179.9,0) == 0
            ,"spatial: long2tilex level 0",__LINE__);
        check(FESpatialReference::long2tilex(0,2) == 2 && FESpatialReference::lat2tiley(0,2) == 2
            ,"spatial: tile index at level 2",__LINE__);
        check(near(FESpatialReference::tilex2long(0,0),-180,1e-9)
            && near(FESpatialReference::tilex2long(1,0),180,1e-9)
            && near(FESpatialReference::tiley2lat(0,0),85.05112878,1e-4)
            ,"spatial: tile->longitude/latitude",__LINE__);

        real2   lonlat  =   FESpatialReference::tile2lonlat(1,1,1);
        check(near2(lonlat,0,0,1e-9),"spatial: tile2lonlat",__LINE__);

        /// 越界经纬度会被钳制
        int2    key     =   FESpatialReference::getKey(1,-200,100);
        check(key.x == 0 && key.y == 0,"spatial: getKey clamps out-of-range",__LINE__);

        check(FESpatialReference::getTileNumber(3) == 8
            ,"spatial: tile number per level",__LINE__);

        /// getKey/meters 系列以角度为单位:经纬度 -> 瓦片 -> 经纬度应落在同一瓦片范围内
        const   real    lon     =   116.39;
        const   real    lat     =   39.91;
        const   int     zoom    =   12;
        int2    tileId  =   FESpatialReference::getKey(zoom,lon,lat);
        real2   nw      =   FESpatialReference::tile2lonlat(tileId.x,tileId.y,zoom);
        real2   se      =   FESpatialReference::tile2lonlat(tileId.x,tileId.y + 1,zoom);
        real2   ne      =   FESpatialReference::tile2lonlat(tileId.x + 1,tileId.y,zoom);
        check(lon >= nw.x && lon <= ne.x && lat <= nw.y && lat >= se.y
            ,"spatial: long/lat falls inside its tile",__LINE__);
    }

    /// <summary>
    /// 5. 瓦片包:布局、往返读写、索引、追加、解包、静态工具
    /// </summary>
    void    testPackage(const std::filesystem::path& root)
    {
        /// ---- 结构布局:文件格式依赖固定大小 ----
        static_assert(sizeof(FE::PKTLHeader) == 10,"PKTLHeader must stay 10 bytes");
        static_assert(sizeof(FE::LevInf) == 256,"LevInf must stay 256 bytes");
        static_assert(sizeof(FE::FETilePackage::FileHeader) == 512,"FileHeader must stay 512 bytes");
        check(true,"package: on-disk structure sizes",__LINE__);

        const   std::filesystem::path   pkg     =   root / "unit.fepk";
        const   std::filesystem::path   pkgIdx  =   root / "unit.fepk.idx";
        const   real2                   vStart(0.1,0.3);
        const   real2                   vEnd(0.2,0.4);

        FETilePackage::ArrayUint    levs    =   { 0, 1 };
        std::string                 payload0=   "level0-payload";
        std::string                 payload1=   "level1-payload-different";

        /// ---- 创建并写入 ----
        {
            FETilePackage pkgFile;
            check(pkgFile.isWGS84(),"package: default projection is wgs84",__LINE__);
            check(pkgFile.create(vStart,vEnd,levs,pkg.string().c_str(),FETilePackage::PK_IMAGE,true)
                ,"package: create",__LINE__);

            check(pkgFile.addData(payload0.data(),payload0.size(),1,0,0)
                ,"package: addData level 0",__LINE__);
            check(pkgFile.addData(payload1.data(),payload1.size(),2,0,1)
                ,"package: addData level 1",__LINE__);
            check(!pkgFile.addData(payload0.data(),payload0.size(),1,0,0)
                ,"package: duplicate addData is rejected",__LINE__);

            check(pkgFile.getTileCount() == 2,"package: tile count",__LINE__);
            check(pkgFile.getLevels().size() == 2,"package: levels",__LINE__);
            check(pkgFile.levToString() == "0,1","package: levels to string",__LINE__);
            check(pkgFile.containTile(1,0,0) && pkgFile.containTile(2,0,1)
                && !pkgFile.containTile(0,0,0) && !pkgFile.containTile(2,1,1)
                ,"package: containTile",__LINE__);

            pkgFile.closeFile();

            /// 关闭后读取应安全返回失败,而不是访问空句柄
            FETilePackage::ArrayByte    closedData;
            check(!pkgFile.readTile(1,0,0,closedData)
                ,"package: readTile after close is rejected",__LINE__);
        }

        check(FETilePackage::isFileExist(pkg.string().c_str()),"package: data file exists",__LINE__);
        check(FETilePackage::isFileExist(pkgIdx.string().c_str()),"package: index file exists",__LINE__);

        /// ---- 文件头 ----
        {
            /// 数据文件头只记录 magic/版本/类型/范围,不写级别快照
            FETilePackage::FileHeader   header;
            check(FETilePackage::readFileHeader(pkg.string().c_str(),header)
                ,"package: readFileHeader",__LINE__);
            check(header.version == FEPK_FILE_VERSION
                && header.typeId == FETilePackage::PK_IMAGE
                && header.wgs84 == 1
                ,"package: file header content",__LINE__);
            check(near2(header.vStart,vStart.x,vStart.y) && near2(header.vEnd,vEnd.x,vEnd.y)
                ,"package: file header range",__LINE__);

            /// 级别快照在索引文件头中
            FETilePackage::FileHeader   idxHeader;
            check(FETilePackage::readFileHeader(pkgIdx.string().c_str(),idxHeader)
                && idxHeader.levOff[0]._lev == 0
                && idxHeader.levOff[1]._lev == 1
                && idxHeader.levOff[0]._offset != 0
                ,"package: index header level snapshots",__LINE__);
        }

        /// ---- 静态几何工具 ----
        FEProjection3DWGS84    prj;
        aabb2dr                 aabb(vStart,vEnd);
        int2    tileStart   =   FETilePackage::getTileStart(&prj,aabb,0);
        int2    tileEnd     =   FETilePackage::getTileEnd(&prj,aabb,0);
        int2    tileRange   =   FETilePackage::getTileRangeSize(&prj,aabb,0);
        check(tileStart.x == 1 && tileStart.y == 0
            && tileEnd.x == 1 && tileEnd.y == 0
            && tileRange.x == 1 && tileRange.y == 1
            ,"package: static tile start/end/range",__LINE__);

        /// ---- 读取与索引 ----
        uint64  level0Offset    =   0;
        uint64  level1Offset    =   0;
        {
            FETilePackage pkgFile;
            check(pkgFile.openForRead(pkg.string().c_str(),true),"package: openForRead",__LINE__);

            FETilePackage::ArrayByte   data;
            check(pkgFile.readTile(1,0,0,data)
                && std::string(data.begin(),data.end()) == payload0
                ,"package: readTile level 0",__LINE__);
            check(pkgFile.readTile(2,0,1,data)
                && std::string(data.begin(),data.end()) == payload1
                ,"package: readTile level 1",__LINE__);
            check(!pkgFile.readTile(0,0,0,data),"package: readTile outside range",__LINE__);

            check(pkgFile.tileIsStored(1,0,0) && !pkgFile.tileIsStored(0,0,0)
                ,"package: tileIsStored",__LINE__);

            PKTLHeader  header;
            check(pkgFile.getTileHeader(1,0,0,header)
                && header._offset != 0 && header._stored == 1
                ,"package: getTileHeader",__LINE__);
            level0Offset    =   header._offset;

            uint    size    =   0;
            check(pkgFile.readTileSize(header._offset,size)
                && size == uint(payload0.size())
                ,"package: readTileSize",__LINE__);

            char    buffer[64]  =   {0};
            int     readLen     =   pkgFile.readTileData(header._offset,buffer,(uint)sizeof(buffer));
            check(readLen == int(payload0.size())
                && std::string(buffer,int(payload0.size())) == payload0
                ,"package: readTileData from offset",__LINE__);

            PKTLHeader  header1;
            check(pkgFile.getTileHeader(2,0,1,header1) && header1._offset != 0
                ,"package: getTileHeader level 1",__LINE__);
            level1Offset    =   header1._offset;

            pkgFile.updateCounts();
            check(pkgFile.hasSucessed() == 2 && pkgFile.hasProcessTiles() == 2
                && pkgFile.noData() == 0
                ,"package: updateCounts statistics",__LINE__);

            /// ---- 静态读取接口 ----
            PKTLHeader  staticHeader;
            check(FETilePackage::readTileHeader(&prj,pkgIdx.string().c_str(),int3(2,0,1),staticHeader)
                && staticHeader._offset == level1Offset
                ,"package: static readTileHeader by index",__LINE__);

            PKTLHeader  staticHeader2;
            uint64      indexOffset =   pkgFile.getIndexOffset(1,0,0);
            check(FETilePackage::readTileHeader(pkgIdx.string().c_str(),indexOffset,staticHeader2)
                && staticHeader2._offset == level0Offset
                ,"package: static readTileHeader by offset",__LINE__);

            FETilePackage::ArrayByte   staticData;
            check(FETilePackage::readTileData(pkg.string().c_str(),int3(2,0,1),level1Offset,staticData)
                && std::string(staticData.begin(),staticData.end()) == payload1
                ,"package: static readTileData",__LINE__);

            pkgFile.closeFile();
        }

        /// ---- 解包到目录 ----
        {
            FETilePackage   pkgFile;
            const   std::filesystem::path   outDir  =   root / "unpack";
            check(pkgFile.openForRead(pkg.string().c_str()),"package: openForRead for unpack",__LINE__);
            check(pkgFile.unPack(outDir.string().c_str()),"package: unPack",__LINE__);

            const   std::filesystem::path   file0   =   outDir / "0" / "1" / "0.jpg";
            const   std::filesystem::path   file1   =   outDir / "1" / "2" / "0.jpg";
            check(std::filesystem::exists(file0) && readAll(file0) == payload0
                ,"package: unPack level 0 file",__LINE__);
            check(std::filesystem::exists(file1) && readAll(file1) == payload1
                ,"package: unPack level 1 file",__LINE__);
            pkgFile.closeFile();
        }

        /// ---- startPack:新建包与已存在包(跳过已有瓦片) ----
        {
            const   std::filesystem::path   packSrc =   root / "pack_src";
            const   std::filesystem::path   packPkg =   root / "pack.fepk";

            /// 源瓦片路径规则:<src>\<lev+1>\<c>\<r><ext>
            const   std::filesystem::path   srcL0   =   packSrc / "1" / "1" / "0.jpg";
            const   std::filesystem::path   srcL1   =   packSrc / "2" / "2" / "0.jpg";
            std::filesystem::create_directories(srcL0.parent_path());
            std::filesystem::create_directories(srcL1.parent_path());
            writeAll(srcL0,"PACK-L0");
            writeAll(srcL1,"PACK-L1");

            FETilePackage   pkgFile;
            check(pkgFile.startPack(packSrc.string().c_str(),".jpg",packPkg.string().c_str()
                    ,vStart,vEnd,{0,1},FETilePackage::PK_IMAGE)
                ,"package: startPack creates package",__LINE__);

            FETilePackage::ArrayByte    data;
            check(pkgFile.readTile(1,0,0,data)
                && std::string(data.begin(),data.end()) == "PACK-L0"
                && pkgFile.readTile(2,0,1,data)
                && std::string(data.begin(),data.end()) == "PACK-L1"
                ,"package: startPack wrote both levels",__LINE__);
            pkgFile.closeFile();

            /// 再次调用应识别已有数据并跳过,内容保持不变
            FETilePackage   again;
            check(again.startPack(packSrc.string().c_str(),".jpg",packPkg.string().c_str()
                    ,vStart,vEnd,{0,1},FETilePackage::PK_IMAGE)
                ,"package: startPack on existing package",__LINE__);
            data.clear();
            check(again.readTile(1,0,0,data)
                && std::string(data.begin(),data.end()) == "PACK-L0"
                ,"package: startPack does not overwrite existing tile",__LINE__);
            again.closeFile();
        }

        /// ---- 追加级别 ----
        {
            FETilePackage   pkgFile;
            check(pkgFile.openForUpdate(pkg.string().c_str()),"package: openForUpdate",__LINE__);
            check(pkgFile.getMapLevel().size() == 2,"package: levels after open",__LINE__);
            check(pkgFile.appendLevels({2}),"package: appendLevels",__LINE__);
            check(pkgFile.getMapLevel().size() == 3 && pkgFile.getMapLevel().count(2) == 1
                ,"package: appended level exists",__LINE__);

            PKTLHeader  header;
            check(pkgFile.getTileHeader(4,1,2,header) && header._offset == 0
                ,"package: appended level index records",__LINE__);
            pkgFile.closeFile();
        }

        {
            FETilePackage   pkgFile;
            check(pkgFile.openForRead(pkg.string().c_str()),"package: reopen after append",__LINE__);
            check(pkgFile.getLevels().size() == 3,"package: appended level persists",__LINE__);
            pkgFile.closeFile();
        }

        /// ---- 投影切换 ----
        {
            FETilePackage   mercatorPkg;
            mercatorPkg.setMercator(true);
            check(!mercatorPkg.isWGS84(),"package: setMercator switches projection",__LINE__);
            mercatorPkg.setMercator(false);
            check(mercatorPkg.isWGS84(),"package: setMercator(false) restores wgs84",__LINE__);

            FETilePackage   wgsPkg;
            wgsPkg.setMercator(false);
            check(wgsPkg.isWGS84(),"package: setMercator(false) keeps wgs84",__LINE__);
        }
    }

    /// <summary>
    /// 6. 瓦片包工具:线程打包与同步解包
    /// </summary>
    void    testTool(FEContext& ctx,const std::filesystem::path& root)
    {
        FETilePackageTool   tool(ctx);
        check(tool.status() == FETilePackageTool::ST_NONE,"tool: initial status",__LINE__);
        tool.setMaxTimes(4);
        tool.queue();
        check(tool.status() == FETilePackageTool::ST_WAITING,"tool: queue sets waiting",__LINE__);
        check(tool.getPrj() != nullptr,"tool: has projection",__LINE__);

        const   real2   vStart(0.1,0.3);
        const   real2   vEnd(0.2,0.4);

        /// 源瓦片:<root>/src/1/1/0.jpg(级别 0 的第 1 列第 0 行)
        const   std::filesystem::path   srcDir  =   root / "src";
        const   std::filesystem::path   srcFile =   srcDir / "1" / "1" / "0.jpg";
        std::filesystem::create_directories(srcFile.parent_path());
        {
            std::string content = "TOOL-TILE-L0";
            FILE*   pFile   =   fopen(srcFile.string().c_str(),"wb");
            if (pFile)
            {
                fwrite(content.data(),1,content.size(),pFile);
                fclose(pFile);
            }
        }

        /// 预创建目标包(仅 level 0)
        const   std::filesystem::path   pkgPath =   root / "tool.fepk";
        {
            FETilePackage   pkgFile;
            pkgFile.create(vStart,vEnd,{0},pkgPath.string().c_str(),FETilePackage::PK_IMAGE,true);
            pkgFile.closeFile();
        }

        /// ---- 线程打包 ----
        int     packEvtCount    =   0;
        tool._packEvt   =   [&packEvtCount](FETilePackageTool*,const int3&)
        {
            ++packEvtCount;
        };
        check(tool.startThreadForPack(pkgPath.string().c_str(),srcDir.string().c_str(),".jpg",nullptr)
            ,"tool: startThreadForPack",__LINE__);

        /// 等待任务全部处理完(轮询统计计数,避免依赖线程调度时序)
        bool    packDone    =   false;
        for (int i = 0;i < 500 && !packDone;++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            auto    itr =   tool.getMapLevel().find(0);
            if (itr != tool.getMapLevel().end()
                && itr->second._allTiles > 0
                && itr->second._hasProcess >= itr->second._allTiles)
            {
                packDone    =   true;
            }
        }
        check(packDone,"tool: pack workers finished",__LINE__);
        check(packEvtCount == 1,"tool: per-tile pack event fired",__LINE__);
        tool.stop();

        {
            FETilePackage   pkgFile;
            FETilePackage::ArrayByte    data;
            check(pkgFile.openForRead(pkgPath.string().c_str()),"tool: pack output readable",__LINE__);
            check(pkgFile.readTile(1,0,0,data)
                && std::string(data.begin(),data.end()) == "TOOL-TILE-L0"
                ,"tool: packed tile content",__LINE__);
            pkgFile.closeFile();
        }

        /// ---- 同步解包 ----
        FETilePackageTool   unpackTool(ctx);
        const   std::filesystem::path   outDir  =   root / "tool_unpack";
        check(unpackTool.unPackStart(pkgPath.string().c_str(),outDir.string().c_str(),".jpg",nullptr)
            ,"tool: unPackStart",__LINE__);

        const   std::filesystem::path   outFile =   outDir / "0" / "1" / "0.jpg";
        check(std::filesystem::exists(outFile) && readAll(outFile) == "TOOL-TILE-L0"
            ,"tool: unpacked tile content",__LINE__);

        /// 不存在的包应明确失败
        FETilePackageTool   missingTool(ctx);
        const   std::filesystem::path   missingPkg  =   root / "not_exists.fepk";
        check(!missingTool.unPackStart(missingPkg.string().c_str(),outDir.string().c_str(),".jpg",nullptr)
            ,"tool: unPackStart fails on missing package",__LINE__);
    }

    /// <summary>
    /// 7. 瓦片包工具(FETilePackageTool):状态接口、参数校验、并发打包完成信号、
    ///    暂停/恢复、停止后重启、分级解包与回调
    /// </summary>
    void    testToolAdvanced(FEContext& ctx,const std::filesystem::path& root)
    {
        const   real2   vStart(0.1,0.3);
        const   real2   vEnd(0.2,0.4);

        /// ---- 基本状态接口 ----
        {
            FETilePackageTool   tool(ctx);
            check(tool.status() == FETilePackageTool::ST_NONE
                ,"tool2: initial status is ST_NONE",__LINE__);
            check(tool.statePtr() == nullptr,"tool2: statePtr is null initially",__LINE__);
            check(tool._maxTimes == -1,"tool2: default max times",__LINE__);
            tool.setMaxTimes(7);
            check(tool._maxTimes == 7,"tool2: setMaxTimes",__LINE__);
            check(tool.getPrj() != nullptr,"tool2: projection ready",__LINE__);

            auto    state   =   std::make_shared<FETilePackageTool::CTXStatePack>();
            FETilePackageTool::CTXStatePack*    pState  =   state.get();
            check(pState->_checkerCnt == 3
                && pState->_curTile.x == 0 && pState->_curTile.y == 0 && pState->_curTile.z == 0
                ,"tool2: CTXStatePack default values",__LINE__);
            tool.setState(state);
            check(tool.statePtr() == state,"tool2: setState/statePtr",__LINE__);

            check(!tool.stop(),"tool2: stop on idle tool returns false",__LINE__);
            check(tool.status() == FETilePackageTool::ST_STOP
                ,"tool2: status is ST_STOP after stop",__LINE__);
        }

        /// ---- 参数校验 ----
        const   std::filesystem::path   srcDir  =   root / "adv_src";
        const   std::filesystem::path   missing =   root / "adv_missing.fepk";
        {
            FETilePackageTool   tool(ctx);
            check(!tool.startThreadForPack(nullptr,srcDir.string().c_str(),".jpg",nullptr)
                ,"tool2: startThreadForPack rejects null args",__LINE__);
            check(!tool.startThreadForPack(missing.string().c_str(),srcDir.string().c_str(),".jpg",nullptr)
                ,"tool2: startThreadForPack rejects missing package",__LINE__);
            check(!tool.unPackStart(missing.string().c_str(),(root / "adv_none").string().c_str(),".jpg",nullptr)
                ,"tool2: unPackStart rejects missing package",__LINE__);
        }

        /// ---- 源瓦片:级别 0 的 (1,0) 与级别 1 的 (2,0) ----
        const   std::filesystem::path   srcL0   =   srcDir / "1" / "1" / "0.jpg";
        const   std::filesystem::path   srcL1   =   srcDir / "2" / "2" / "0.jpg";
        std::filesystem::create_directories(srcL0.parent_path());
        std::filesystem::create_directories(srcL1.parent_path());
        writeAll(srcL0,"ADV-L0");
        writeAll(srcL1,"ADV-L1");

        const   std::filesystem::path   pkgPath =   root / "adv.fepk";
        {
            FETilePackage   pkgFile;
            pkgFile.create(vStart,vEnd,{0,1},pkgPath.string().c_str(),FETilePackage::PK_IMAGE,true);
            pkgFile.closeFile();
        }

        /// ---- 2 线程打包:完成信号、逐瓦片回调、暂停/恢复、停止后重启 ----
        {
            FETilePackageTool   tool(ctx);
            int     packEvtCnt  =   0;
            int     finishCnt   =   0;
            tool._packEvt   =   [&packEvtCnt](FETilePackageTool*,const int3&)
            {
                ++packEvtCnt;
            };
            tool._packFinish    =   [&finishCnt](FETilePackageTool*,const int3&)
            {
                ++finishCnt;
            };
            check(tool.startThreadForPack(pkgPath.string().c_str(),srcDir.string().c_str(),".jpg",nullptr,2)
                ,"tool2: startThreadForPack with 2 threads",__LINE__);
            check(tool._finished.wait(5000),"tool2: finished signal after all tasks",__LINE__);
            check(packEvtCnt == 2,"tool2: per-tile event for both tiles",__LINE__);
            check(finishCnt == 1,"tool2: finish event fired once",__LINE__);
            check(tool.status() == FETilePackageTool::ST_RUN
                ,"tool2: status is ST_RUN while alive",__LINE__);

            check(tool.pause(),"tool2: pause",__LINE__);
            check(tool.status() == FETilePackageTool::ST_PAUSE
                ,"tool2: status is ST_PAUSE",__LINE__);
            check(tool.start(true,2),"tool2: resume from pause",__LINE__);
            check(tool.status() == FETilePackageTool::ST_RUN
                ,"tool2: status is ST_RUN after resume",__LINE__);
            check(tool.stop(),"tool2: stop",__LINE__);

            FETilePackage::ArrayByte    data;
            FETilePackage   pkgFile;
            check(pkgFile.openForRead(pkgPath.string().c_str())
                ,"tool2: packed package readable",__LINE__);
            check(pkgFile.readTile(1,0,0,data)
                && std::string(data.begin(),data.end()) == "ADV-L0"
                && pkgFile.readTile(2,0,1,data)
                && std::string(data.begin(),data.end()) == "ADV-L1"
                ,"tool2: both tiles packed",__LINE__);
            pkgFile.closeFile();

            /// stop 之后可再次启动:已有数据的瓦片被跳过,逐瓦片回调不再增加
            check(tool.startThreadForPack(pkgPath.string().c_str(),srcDir.string().c_str(),".jpg",nullptr,1)
                ,"tool2: restart after stop",__LINE__);
            check(tool._finished.wait(5000),"tool2: restart finished signal",__LINE__);
            check(packEvtCnt == 2,"tool2: existing tiles are skipped on restart",__LINE__);
            tool.stop();
        }

        /// ---- 分级解包:仅导出级别 1,并验证回调与状态 ----
        {
            FETilePackageTool   tool(ctx);
            int     unpackEvtCnt    =   0;
            int     finishCnt       =   0;
            tool._unPackEvt =   [&unpackEvtCnt](FETilePackageTool*,const int3&,const char*)
            {
                ++unpackEvtCnt;
            };
            tool._unPackFinish  =   [&finishCnt](FETilePackageTool*,const int3&,const char*)
            {
                ++finishCnt;
            };
            const   std::filesystem::path   outDir  =   root / "adv_unpack";
            check(tool.unPackStart(pkgPath.string().c_str(),outDir.string().c_str(),".jpg",{1},nullptr)
                ,"tool2: unPackStart with level filter",__LINE__);
            check(tool._finished.wait(1000),"tool2: unpack finished signal",__LINE__);

            check(std::filesystem::exists(outDir / "1" / "2" / "0.jpg")
                && readAll(outDir / "1" / "2" / "0.jpg") == "ADV-L1"
                ,"tool2: level 1 tile unpacked",__LINE__);
            check(!std::filesystem::exists(outDir / "0")
                ,"tool2: level 0 not unpacked when filtered",__LINE__);
            check(unpackEvtCnt == 1,"tool2: per-tile unpack event",__LINE__);
            check(finishCnt == 1,"tool2: unpack finish event",__LINE__);
            check(tool.statePtr() != nullptr,"tool2: unpack state recorded",__LINE__);
            tool.stop();
        }
    }

    /// <summary>
    /// 8. 包验证脚本(runPackageVerification)自检:
    ///    合法合成包应返回 0,缺失包与损坏包应返回非 0
    /// </summary>
    void    testVerificationScript(FEContext& ctx,const std::filesystem::path& root)
    {
        const   std::filesystem::path   pkg     =   root / "verify.fepk";
        const   std::string             payload =   "VERIFY-TILE-0";
        {
            FETilePackage   pkgFile;
            check(pkgFile.create(real2(-0.5,-0.5),real2(0.5,0.5),{0},pkg.string().c_str()
                    ,FETilePackage::PK_IMAGE,true)
                ,"verify: create synthetic package",__LINE__);
            /// 级别 0 范围为 c[0..1] r[0..0]:只写 c=1,c=0 作为无数据空洞
            check(pkgFile.addData(payload.data(),payload.size(),1,0,0)
                ,"verify: fill one tile",__LINE__);
            pkgFile.closeFile();
        }

        check(runPackageVerification(pkg.string().c_str(),ctx,false,false) == 0
            ,"verify: script passes on valid package",__LINE__);

        /// 统计口径:nodata 也应计入已处理数量
        {
            FETilePackage   pkgFile;
            pkgFile.openForRead(pkg.string().c_str());
            pkgFile.updateCounts();
            check(pkgFile.getTileCount() == 2
                && pkgFile.hasProcessTiles() == 2
                && pkgFile.hasSucessed() == 1
                && pkgFile.noData() == 1
                ,"verify: nodata counts as processed",__LINE__);
            pkgFile.closeFile();
        }
        check(runPackageVerification((root / "verify_missing.fepk").string().c_str(),ctx,false,false) != 0
            ,"verify: script reports missing package",__LINE__);

        /// 截断数据文件:索引仍认为有数据,读取应失败并被脚本检出
        const   std::filesystem::path   badPkg  =   root / "verify_bad.fepk";
        {
            FETilePackage   pkgFile;
            pkgFile.create(real2(0.1,0.3),real2(0.2,0.4),{0},badPkg.string().c_str()
                ,FETilePackage::PK_IMAGE,true);
            pkgFile.addData(payload.data(),payload.size(),1,0,0);
            pkgFile.closeFile();
        }
        std::error_code ec;
        std::filesystem::resize_file(badPkg,520,ec);
        check(!ec && runPackageVerification(badPkg.string().c_str(),ctx,false,false) != 0
            ,"verify: script reports corrupted package",__LINE__);
    }
}

int     main(int argc,char* argv[])
{
    /// 带参数时对真实 fepk 包做读写/解包/重打包验证
    if (argc > 1)
    {
        /// 第二个参数为 stats 时只统计索引,不扫描 1x GB 级数据区
        if (argc > 2 && strcmp(argv[2],"stats") == 0)
        {
            return  printPackageStats(argv[1]);
        }
        return  runRealPackageTest(argv[1],FEContext::instance());
    }

    printf("=== test.fepk: tile package & projection ===\n");

    const   std::filesystem::path   root    =   std::filesystem::temp_directory_path() / "miniSoftRender_fepk_test";
    std::error_code ec;
    std::filesystem::remove_all(root,ec);
    std::filesystem::create_directories(root,ec);
    if (!std::filesystem::exists(root))
    {
        printf("[FAIL] cannot create temp directory\n");
        return  1;
    }

    testAabb2();
    testSemaphore();
    testWgs84();
    testMercator();
    testPackage(root);
    testTool(FEContext::instance(),root);
    testToolAdvanced(FEContext::instance(),root);
    testVerificationScript(FEContext::instance(),root);

    std::filesystem::remove_all(root,ec);

    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);
    return  (g_fail == 0) ? 0 : 1;
}
