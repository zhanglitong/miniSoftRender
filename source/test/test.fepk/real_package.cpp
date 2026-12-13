/// fepk 包验证脚本(由 test.fepk 以命令行参数触发)
/// 用法: test.fepk <world.fepk>
/// 覆盖:文件头/索引头解析、级别与统计、瓦片读取、FETilePackageTool 分级解包、
///       解包结果逐字节比对、按真实数据重新打包并逐字节比对
///
/// 核心函数 runPackageVerification 与具体文件无关,单元测试会用合成包调用它。

#include    <cstdio>
#include    <cstring>
#include    <cmath>
#include    <string>
#include    <vector>
#include    <chrono>
#include    <algorithm>
#include    <filesystem>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/fileFormat/db/fepk/FETilePackage.hpp"
#include    "../../inc/fileFormat/db/fepk/FETilePackageTool.hpp"

using   namespace   FE;

namespace
{
    void    check(bool ok,const char* msg,int& fail,bool verbose)
    {
        if (verbose)
        {
            printf("[%s] %s\n",ok ? "PASS" : "FAIL",msg);
            fflush(stdout);
        }
        if (!ok)
        {
            ++fail;
        }
    }

    bool    writeFile(const std::filesystem::path& file,const std::string& text)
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

    std::string readFile(const std::filesystem::path& file)
    {
        std::string     text;
        FILE*           pFile   =   fopen(file.string().c_str(),"rb");
        if (pFile == nullptr)
        {
            return  text;
        }
        char    buf[4096];
        size_t  n   =   0;
        while ((n = fread(buf,1,sizeof(buf),pFile)) > 0)
        {
            text.append(buf,n);
        }
        fclose(pFile);
        return  text;
    }

    uint64  countStored(FETilePackage& pkg,const LevelInfor& inf)
    {
        uint64  n   =   0;
        for (int r = inf._start.y; r <= inf._end.y; ++r)
        {
            for (int c = inf._start.x; c <= inf._end.x; ++c)
            {
                if (pkg.tileIsStored(c,r,int(inf._lev)))
                {
                    ++n;
                }
            }
        }
        return  n;
    }

    /// <summary>
    /// 全量校验结果:索引声明数量、实际记录数量、数据区字节数与格式分布
    /// </summary>
    struct  TileScanResult
    {
        uint64  inRange     =   0;
        uint64  stored      =   0;
        uint64  errors      =   0;
        uint64  gaps        =   0;
        uint64  payload     =   0;
        uint64  fileSize    =   0;
        uint64  jpeg        =   0;
        uint64  png         =   0;
        uint64  other       =   0;
        uint32  minLen      =   0xFFFFFFFF;
        uint32  maxLen      =   0;
    };

    /// <summary>
    /// 顺序扫描数据文件:逐条校验瓦片记录(c/r/l 与索引一致、长度合法、偏移连续无空洞/重叠),
    /// 并统计 payload 字节数与文件头(JPEG/PNG)分布
    /// </summary>
    TileScanResult  scanPackageTiles(const char* fileName,FETilePackage& pkg)
    {
        struct  Entry
        {
            uint64  offset;
            uint16  idxSize;
            int     c;
            int     r;
            int     l;
        };
        TileScanResult      res;
        std::vector<Entry>  entries;

        const   FETilePackage::MapLevel&    levels  =   pkg.getMapLevel();
        for (auto itr = levels.begin(); itr != levels.end(); ++itr)
        {
            const   LevelInfor& inf =   itr->second;
            res.inRange +=  inf._allTiles;
            for (int r = inf._start.y; r <= inf._end.y; ++r)
            {
                for (int c = inf._start.x; c <= inf._end.x; ++c)
                {
                    PKTLHeader  head;
                    if (!pkg.getTileHeader(c,r,int(inf._lev),head) || head._offset == 0)
                    {
                        continue;
                    }
                    Entry   e;
                    e.offset    =   head._offset;
                    e.idxSize   =   head._dataSize;
                    e.c         =   c;
                    e.r         =   r;
                    e.l         =   int(inf._lev);
                    entries.push_back(e);
                }
            }
        }
        res.stored  =   entries.size();

        std::sort(entries.begin(),entries.end(),[](const Entry& a,const Entry& b)
        {
            return  a.offset < b.offset;
        });

        std::error_code ec;
        res.fileSize    =   std::filesystem::file_size(fileName,ec);
        if (ec)
        {
            ++res.errors;
            return  res;
        }

        FILE*   pFile   =   fopen(fileName,"rb");
        if (pFile == nullptr)
        {
            ++res.errors;
            return  res;
        }

        uint64  pos     =   512;
        char    magic[8]    =   {0};
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const   Entry&  e   =   entries[i];
            if (e.offset != pos)
            {
                ++res.gaps;
            }
            if (_fseeki64(pFile,(__int64)e.offset,SEEK_SET) != 0)
            {
                ++res.errors;
                continue;
            }
            int4    xyzw;
            if (fread(&xyzw,sizeof(xyzw),1,pFile) != 1)
            {
                ++res.errors;
                pos =   e.offset + sizeof(int4);
                continue;
            }
            /// 索引行列号必须与数据记录内的编号一致
            if (xyzw.x != e.c || xyzw.y != e.r || xyzw.z != e.l)
            {
                ++res.errors;
            }
            if (xyzw.w <= 0)
            {
                ++res.errors;
                pos =   e.offset + sizeof(int4);
                continue;
            }
            const   uint32  len =   uint32(xyzw.w);
            if (e.offset + sizeof(int4) + len > res.fileSize)
            {
                ++res.errors;
            }
            /// 索引头里的长度校验(0xFFFF 或未填写时跳过)
            if (e.idxSize > sizeof(int4) && e.idxSize != len + sizeof(int4))
            {
                ++res.errors;
            }

            memset(magic,0,sizeof(magic));
            const   size_t  want    =   (len < sizeof(magic)) ? len : sizeof(magic);
            if (want > 0)
            {
                fread(magic,1,want,pFile);
            }
            const   unsigned char*  m   =   (const unsigned char*)magic;
            if (want >= 2 && m[0] == 0xFF && m[1] == 0xD8)
            {
                ++res.jpeg;
            }
            else if (want >= 4 && m[0] == 0x89 && m[1] == 'P' && m[2] == 'N' && m[3] == 'G')
            {
                ++res.png;
            }
            else
            {
                ++res.other;
            }

            res.payload +=  len;
            if (len < res.minLen)
            {
                res.minLen  =   len;
            }
            if (len > res.maxLen)
            {
                res.maxLen  =   len;
            }
            pos =   e.offset + sizeof(int4) + len;
        }
        if (pos != res.fileSize)
        {
            ++res.gaps;
        }
        fclose(pFile);
        return  res;
    }
}

/// <summary>
/// 验证任意 fepk 包的读写与工具解包/重打包;与具体文件无关,供命令行与单元测试共用
/// </summary>
/// <param name="fileName">fepk 文件全路径</param>
/// <param name="ctx">引擎上下文,用于创建任务对象</param>
/// <param name="verbose">是否输出过程信息</param>
/// <returns>失败项数量,0 表示全部通过</returns>
int     runPackageVerification(const char* fileName,FEContext& ctx,bool verbose,bool fullScan)
{
    int     fail    =   0;
    if (verbose)
    {
        printf("=== package verification: %s ===\n",fileName);
    }

    const   std::filesystem::path   pkgPath(fileName);
    const   std::filesystem::path   idxPath(pkgPath.string() + ".idx");
    const   std::filesystem::path   workDir =   std::filesystem::temp_directory_path() / "msr_fepk_real";
    std::error_code ec;
    std::filesystem::remove_all(workDir,ec);
    std::filesystem::create_directories(workDir,ec);

    /// ---- 文件头 / 索引头 ----
    FETilePackage::FileHeader   header;
    if (!FETilePackage::readFileHeader(fileName,header))
    {
        if (verbose)
        {
            printf("[FAIL] cannot read file header\n");
        }
        return  1;
    }
    if (verbose)
    {
        printf("data header : magic=%s version=0x%08X type=%u wgs84=%u\n"
            , header.szMagic, header.version, header.typeId, header.wgs84);
        printf("data range  : (%.9f, %.9f) - (%.9f, %.9f)\n"
            , header.vStart.x, header.vStart.y, header.vEnd.x, header.vEnd.y);
    }

    FETilePackage::FileHeader   idxHeader;
    check(FETilePackage::readFileHeader(idxPath.string().c_str(),idxHeader)
        ,"read index header",fail,verbose);
    if (verbose)
    {
        printf("index snapshots:");
        for (size_t i = 0; i < sizeof(idxHeader.levOff) / sizeof(idxHeader.levOff[0]); ++i)
        {
            if (idxHeader.levOff[i]._lev == 0xff)
            {
                break;
            }
            printf(" L%u@%llu",(uint)idxHeader.levOff[i]._lev,(unsigned long long)idxHeader.levOff[i]._offset);
        }
        printf("\n");
    }

    /// ---- 打开并统计 ----
    FETilePackage   pkgFile;
    check(pkgFile.openForRead(fileName),"open package for read",fail,verbose);

    const   FETilePackage::MapLevel&    levels  =   pkgFile.getMapLevel();
    if (verbose)
    {
        printf("levels      : %zu (%s)\n",levels.size(),pkgFile.levToString().c_str());
        for (auto itr = levels.begin(); itr != levels.end(); ++itr)
        {
            const   LevelInfor& inf =   itr->second;
            printf("  L%-2u range c[%d..%d] r[%d..%d] tiles=%llu\n"
                , inf._lev, inf._start.x, inf._end.x, inf._start.y, inf._end.y
                , (unsigned long long)inf._allTiles);
        }
    }

    const   auto    tCount0 =   std::chrono::steady_clock::now();
    pkgFile.updateCounts();
    const   auto    tCount1 =   std::chrono::steady_clock::now();
    if (verbose)
    {
        printf("statistics  : tiles=%llu stored=%llu nodata=%llu (%.1f ms)\n"
            , (unsigned long long)pkgFile.hasProcessTiles()
            , (unsigned long long)pkgFile.hasSucessed()
            , (unsigned long long)pkgFile.noData()
            , std::chrono::duration<double,std::milli>(tCount1 - tCount0).count());
    }

    /// ---- 全量扫描:索引声明的数量与实际数据记录是否一致 ----
    if (fullScan)
    {
        const   auto    tScan0  =   std::chrono::steady_clock::now();
        const   TileScanResult  scan    =   scanPackageTiles(fileName,pkgFile);
        const   auto    tScan1  =   std::chrono::steady_clock::now();
        if (verbose)
        {
            printf("full scan   : inRange=%llu stored=%llu payload=%llu file=%llu gaps=%llu errors=%llu (%.1f ms)\n"
                , (unsigned long long)scan.inRange
                , (unsigned long long)scan.stored
                , (unsigned long long)scan.payload
                , (unsigned long long)scan.fileSize
                , (unsigned long long)scan.gaps
                , (unsigned long long)scan.errors
                , std::chrono::duration<double,std::milli>(tScan1 - tScan0).count());
            if (scan.stored > 0)
            {
                printf("tile bytes  : min=%u max=%u avg=%llu\n"
                    , scan.minLen, scan.maxLen
                    , (unsigned long long)(scan.payload / scan.stored));
            }
            printf("tile magic  : jpeg=%llu png=%llu other=%llu\n"
                , (unsigned long long)scan.jpeg
                , (unsigned long long)scan.png
                , (unsigned long long)scan.other);
        }
        check(scan.errors == 0,"full scan: tile records valid",fail,verbose);
        check(scan.gaps == 0,"full scan: records contiguous",fail,verbose);
        check(scan.stored + pkgFile.noData() == scan.inRange
            ,"full scan: stored + nodata equals declared tiles",fail,verbose);
        check(scan.payload + scan.stored * sizeof(int4) + 512 == scan.fileSize
            ,"full scan: payload covers data file",fail,verbose);
        check(pkgFile.hasSucessed() == scan.stored,"full scan: statistics agree with index",fail,verbose);
    }

    /// ---- 选取最低的、有数据的级别 ----
    uint    lev     =   0;
    uint64  stored  =   0;
    for (auto itr = levels.begin(); itr != levels.end(); ++itr)
    {
        uint64  n   =   countStored(pkgFile,itr->second);
        if (n > 0)
        {
            lev     =   itr->first;
            stored  =   n;
            break;
        }
    }
    check(stored > 0,"find a level with stored tiles",fail,verbose);
    if (stored == 0)
    {
        pkgFile.closeFile();
        return  fail;
    }
    const   LevelInfor& inf     =   levels.find(lev)->second;
    if (verbose)
    {
        printf("test level  : L%u tiles=%llu\n",lev,(unsigned long long)stored);
    }
    check(stored <= 20000,"level tile count is small enough for round trip",fail,verbose);

    /// ---- 抽样读取 ----
    {
        int     nRead   =   0;
        uint64  bytes   =   0;
        for (int r = inf._start.y; r <= inf._end.y && nRead < 5; ++r)
        {
            for (int c = inf._start.x; c <= inf._end.x && nRead < 5; ++c)
            {
                if (!pkgFile.tileIsStored(c,r,int(lev)))
                {
                    continue;
                }
                FETilePackage::ArrayByte   data;
                if (!pkgFile.readTile(c,r,int(lev),data) || data.empty())
                {
                    check(false,"readTile from package",fail,verbose);
                    continue;
                }
                PKTLHeader  head;
                uint        size    =   0;
                pkgFile.getTileHeader(c,r,int(lev),head);
                pkgFile.readTileSize(head._offset,size);
                if (head._offset == 0 || size != uint(data.size()))
                {
                    check(false,"tile header matches payload size",fail,verbose);
                }
                bytes   +=  data.size();
                ++nRead;
            }
        }
        if (verbose)
        {
            printf("sample read : %d tiles, %llu bytes\n",nRead,(unsigned long long)bytes);
        }
        check(nRead > 0,"sample tiles read",fail,verbose);
    }

    /// ---- FETilePackageTool:按级别解包 ----
    const   std::filesystem::path   outDir  =   workDir / "unpack";
    int     unpackEvtCnt    =   0;
    int     unpackFinishCnt =   0;
    {
        FETilePackageTool   tool(ctx);
        tool._unPackEvt =   [&unpackEvtCnt](FETilePackageTool*,const int3&,const char*)
        {
            ++unpackEvtCnt;
        };
        tool._unPackFinish  =   [&unpackFinishCnt](FETilePackageTool*,const int3&,const char*)
        {
            ++unpackFinishCnt;
        };
        const   auto    t0  =   std::chrono::steady_clock::now();
        check(tool.unPackStart(fileName,outDir.string().c_str(),".jpg",{lev},nullptr)
            ,"FETilePackageTool::unPackStart",fail,verbose);
        check(tool._finished.wait(60000),"unpack finished signal",fail,verbose);
        const   auto    t1  =   std::chrono::steady_clock::now();
        if (verbose)
        {
            printf("unpack      : events=%d (%.1f ms)\n"
                , unpackEvtCnt
                , std::chrono::duration<double,std::milli>(t1 - t0).count());
        }
        check(unpackEvtCnt == int(stored),"unpack event count matches stored tiles",fail,verbose);
        check(unpackFinishCnt == 1,"unpack finish event fired once",fail,verbose);
        tool.stop();
    }

    /// ---- 解包结果逐字节比对 ----
    {
        int     nSame   =   0;
        int     nDiff   =   0;
        int     nMiss   =   0;
        for (int r = inf._start.y; r <= inf._end.y; ++r)
        {
            for (int c = inf._start.x; c <= inf._end.x; ++c)
            {
                const   std::filesystem::path   file    =   outDir / std::to_string(lev)
                                                         / std::to_string(c) / (std::to_string(r) + ".jpg");
                if (!pkgFile.tileIsStored(c,r,int(lev)))
                {
                    /// 无数据瓦片不应产生文件
                    if (std::filesystem::exists(file))
                    {
                        ++nDiff;
                    }
                    continue;
                }
                FETilePackage::ArrayByte    data;
                pkgFile.readTile(c,r,int(lev),data);
                const   std::string unpacked    =   readFile(file);
                if (!std::filesystem::exists(file))
                {
                    ++nMiss;
                }
                else if (unpacked == std::string(data.begin(),data.end()))
                {
                    ++nSame;
                }
                else
                {
                    ++nDiff;
                }
            }
        }
        if (verbose)
        {
            printf("compare     : same=%d diff=%d miss=%d\n",nSame,nDiff,nMiss);
        }
        check(nSame == int(stored) && nDiff == 0 && nMiss == 0
            ,"unpacked tiles match package bytes",fail,verbose);
    }

    /// ---- 重新打包并逐字节比对 ----
    const   std::filesystem::path   packSrc =   workDir / "pack_src";
    {
        int     nWrite  =   0;
        for (int r = inf._start.y; r <= inf._end.y; ++r)
        {
            for (int c = inf._start.x; c <= inf._end.x; ++c)
            {
                if (!pkgFile.tileIsStored(c,r,int(lev)))
                {
                    continue;
                }
                FETilePackage::ArrayByte    data;
                if (!pkgFile.readTile(c,r,int(lev),data))
                {
                    continue;
                }
                /// 打包工具约定源目录为 <src>\<lev+1>\<c>\<r><ext>
                const   std::filesystem::path   file    =   packSrc / std::to_string(lev + 1)
                                                         / std::to_string(c) / (std::to_string(r) + ".jpg");
                std::filesystem::create_directories(file.parent_path());
                if (writeFile(file,std::string(data.begin(),data.end())))
                {
                    ++nWrite;
                }
            }
        }
        if (verbose)
        {
            printf("prepare src : %d tiles\n",nWrite);
        }
        check(nWrite == int(stored),"prepare all stored tiles as pack source",fail,verbose);
    }

    const   std::filesystem::path   repackPath  =   workDir / "repack.fepk";
    {
        FETilePackage   newPkg;
        check(newPkg.create(header.vStart,header.vEnd,{lev},repackPath.string().c_str()
                ,header.typeId,header.wgs84 != 0)
            ,"create repack package",fail,verbose);
        newPkg.closeFile();
    }

    {
        FETilePackageTool   tool(ctx);
        int     packEvtCnt  =   0;
        int     packFinishCnt   =   0;
        tool._packEvt   =   [&packEvtCnt](FETilePackageTool*,const int3&)
        {
            ++packEvtCnt;
        };
        tool._packFinish    =   [&packFinishCnt](FETilePackageTool*,const int3&)
        {
            ++packFinishCnt;
        };
        const   auto    t0  =   std::chrono::steady_clock::now();
        check(tool.startThreadForPack(repackPath.string().c_str(),packSrc.string().c_str(),".jpg",nullptr,2)
            ,"FETilePackageTool::startThreadForPack",fail,verbose);
        check(tool._finished.wait(120000),"pack finished signal",fail,verbose);
        const   auto    t1  =   std::chrono::steady_clock::now();
        if (verbose)
        {
            printf("repack      : events=%d (%.1f ms)\n"
                , packEvtCnt
                , std::chrono::duration<double,std::milli>(t1 - t0).count());
        }
        check(packEvtCnt == int(inf._allTiles),"pack event count matches attempted tiles",fail,verbose);
        check(packFinishCnt == 1,"pack finish event fired once",fail,verbose);
        tool.stop();
    }

    {
        FETilePackage   newPkg;
        int     nSame   =   0;
        int     nDiff   =   0;
        if (newPkg.openForRead(repackPath.string().c_str()))
        {
            for (int r = inf._start.y; r <= inf._end.y; ++r)
            {
                for (int c = inf._start.x; c <= inf._end.x; ++c)
                {
                    if (!pkgFile.tileIsStored(c,r,int(lev)))
                    {
                        continue;
                    }
                    FETilePackage::ArrayByte    src;
                    FETilePackage::ArrayByte    dst;
                    if (!pkgFile.readTile(c,r,int(lev),src) || !newPkg.readTile(c,r,int(lev),dst))
                    {
                        ++nDiff;
                        continue;
                    }
                    if (src == dst)
                    {
                        ++nSame;
                    }
                    else
                    {
                        ++nDiff;
                    }
                }
            }
            newPkg.closeFile();
        }
        if (verbose)
        {
            printf("repack chk  : same=%d diff=%d\n",nSame,nDiff);
        }
        check(nSame == int(stored) && nDiff == 0,"repacked tiles match original bytes",fail,verbose);
    }

    pkgFile.closeFile();
    std::filesystem::remove_all(workDir,ec);

    if (verbose)
    {
        printf("=== package verification: %s (%d failed) ===\n",fail == 0 ? "PASS" : "FAIL",fail);
    }
    return  fail;
}

/// <summary>
/// 快速统计:只读文件头与索引,不扫描数据区
/// </summary>
/// <param name="fileName">fepk 文件全路径</param>
/// <returns>0 成功,非 0 失败</returns>
int     printPackageStats(const char* fileName)
{
    printf("=== package statistics: %s ===\n",fileName);

    FETilePackage::FileHeader   header;
    if (!FETilePackage::readFileHeader(fileName,header))
    {
        printf("[FAIL] cannot read file header\n");
        return  1;
    }
    printf("data header : magic=%s version=0x%08X type=%u wgs84=%u\n"
        , header.szMagic, header.version, header.typeId, header.wgs84);
    printf("data range  : (%.9f, %.9f) - (%.9f, %.9f)\n"
        , header.vStart.x, header.vStart.y, header.vEnd.x, header.vEnd.y);

    std::error_code ec;
    const   uint64  dataSize    =   std::filesystem::file_size(fileName,ec);
    const   uint64  idxSize     =   std::filesystem::file_size(std::string(fileName) + ".idx",ec);
    printf("file size   : data=%llu idx=%llu\n"
        , (unsigned long long)dataSize, (unsigned long long)idxSize);

    FETilePackage   pkgFile;
    if (!pkgFile.openForRead(fileName))
    {
        printf("[FAIL] cannot open package\n");
        return  1;
    }

    const   auto    t0  =   std::chrono::steady_clock::now();
    pkgFile.updateCounts();
    const   auto    t1  =   std::chrono::steady_clock::now();
    printf("levels      : %zu (%s), scan %.1f ms\n"
        , pkgFile.getMapLevel().size()
        , pkgFile.levToString().c_str()
        , std::chrono::duration<double,std::milli>(t1 - t0).count());

    printf("  %-4s %-24s %10s %10s %8s\n","lev","range c[r]","tiles","stored","nodata");
    const   FETilePackage::MapLevel&    levels  =   pkgFile.getMapLevel();
    for (auto itr = levels.begin(); itr != levels.end(); ++itr)
    {
        const   LevelInfor& inf =   itr->second;
        char    range[64];
        sprintf(range,"c[%d..%d] r[%d..%d]",inf._start.x,inf._end.x,inf._start.y,inf._end.y);
        printf("  L%-3u %-24s %10llu %10llu %8llu\n"
            , inf._lev, range
            , (unsigned long long)inf._allTiles
            , (unsigned long long)inf._sucess
            , (unsigned long long)inf._noData);
    }

    const   uint64  stored  =   pkgFile.hasSucessed();
    const   uint64  empty   =   pkgFile.noData();
    printf("total       : tiles=%llu stored=%llu nodata=%llu\n"
        , (unsigned long long)pkgFile.getTileCount()
        , (unsigned long long)stored
        , (unsigned long long)empty);
    if (dataSize > 512 + stored * sizeof(int4))
    {
        printf("payload     : %llu bytes (avg %llu/tile)\n"
            , (unsigned long long)(dataSize - 512 - stored * sizeof(int4))
            , (unsigned long long)(stored > 0 ? (dataSize - 512 - stored * sizeof(int4)) / stored : 0));
    }
    pkgFile.closeFile();
    return  0;
}

/// <summary>
/// 命令行入口:校验真实 fepk 包
/// </summary>
int     runRealPackageTest(const char* fileName,FEContext& ctx)
{
    return  runPackageVerification(fileName,ctx,true,true);
}
