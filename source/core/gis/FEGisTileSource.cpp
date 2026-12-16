#include    "../../inc/gis/FEGisTileSource.hpp"

#include    <algorithm>
#include    <cstdio>
#include    <filesystem>
#include    <map>
#include    <mutex>

#include    "../../inc/fileFormat/db/fepk/FETilePackage.hpp"
#include    "../../inc/FEContext.hpp"

namespace   FE
{
    namespace
    {
        /// <summary>
        /// fepk 影像瓦片源:按 fepk 级别表判断瓦片存在性并读取压缩后的影像字节
        /// </summary>
        class   GisFepkSource : public FEGisTileSource
        {
        public:
            /// <summary>
            /// 构造 fepk 数据源
            /// </summary>
            /// <param name="ctx">引擎上下文</param>
            /// <param name="fileName">fepk 文件路径</param>
            GisFepkSource(FEContext& ctx,const String& fileName)
                : _ctx(ctx), _fileName(fileName)
            {}
            /// <summary>
            /// 打开 fepk 并统计级别范围
            /// </summary>
            /// <param name="error">失败原因</param>
            /// <returns>是否成功</returns>
            virtual bool    open(String& error) override
            {
                _pkg   =   std::make_unique<FETilePackage>();
                if (!_pkg->openForRead(_fileName.c_str(),true))
                {
                    error   =   "open fepk failed: " + _fileName;
                    _pkg.reset();
                    return  false;
                }
                const   auto&   levels  =   _pkg->getMapLevel();
                _minLevel   =   99;
                _maxLevel   =   -1;
                for (const auto& item : levels)
                {
                    if (item.second._end.x < item.second._start.x ||
                        item.second._end.y < item.second._start.y)
                    {
                        continue;
                    }
                    LOG_INF("gis.fepk: level=%u cols=[%d,%d] rows=[%d,%d]"
                            ,item.first
                            ,item.second._start.x,item.second._end.x
                            ,item.second._start.y,item.second._end.y);
                    _minLevel   =   std::min(_minLevel,int(item.first));
                    _maxLevel   =   std::max(_maxLevel,int(item.first));
                }
                if (_maxLevel < _minLevel)
                {
                    error   =   "fepk has no tile level";
                    return  false;
                }
                LOG_INF("gis.fepk: %s levels=[%d,%d] wgs84=%d"
                        ,_fileName.c_str(),_minLevel,_maxLevel,int(_pkg->isWGS84()));
                return  true;
            }
            /// <summary>
            /// 判断瓦片是否存在
            /// </summary>
            /// <param name="id">瓦片编号</param>
            /// <returns>是否存在</returns>
            virtual bool    hasTile(const GisTileId& id) override
            {
                if (_pkg == nullptr)
                    return  false;
                LockGuard lock(_mutex);
                if (!_pkg->containTile(int32(id._x),int32(id._y),int32(id._z)))
                    return  false;
                return  _pkg->tileIsStored(int32(id._x),int32(id._y),int32(id._z));
            }
            /// <summary>
            /// 读取瓦片影像字节
            /// </summary>
            /// <param name="id">瓦片编号</param>
            /// <param name="bytes">输出字节</param>
            /// <returns>是否成功</returns>
            virtual bool    readTile(const GisTileId& id,std::vector<uint8>& bytes) override
            {
                if (_pkg == nullptr)
                    return  false;
                LockGuard lock(_mutex);
                FETilePackage::ArrayByte    data;
                if (!_pkg->readTile(int32(id._x),int32(id._y),int32(id._z),data))
                    return  false;
                bytes.resize(data.size());
                if (!data.empty())
                    memcpy(bytes.data(),data.data(),data.size());
                return  !bytes.empty();
            }
            /// <summary>
            /// 数据源描述
            /// </summary>
            /// <returns>描述文本</returns>
            virtual String info() const override
            {
                return  "fepk:" + _fileName;
            }
            /// <summary>
            /// 最小级别
            /// </summary>
            /// <returns>最小可用级别</returns>
            virtual int32   minLevel() const override
            {
                return  _minLevel;
            }
            /// <summary>
            /// 最大级别
            /// </summary>
            /// <returns>最大可用级别</returns>
            virtual int32   maxLevel() const override
            {
                return  _maxLevel;
            }
        private:
            FEContext&                          _ctx;
            String                         _fileName;
            std::unique_ptr<FETilePackage>      _pkg;
            Mutex                          _mutex;
            int32                               _minLevel   =   0;
            int32                               _maxLevel   =   -1;
        };

        /// <summary>
        /// 目录 DEM 瓦片源:路径 {root}/{z}/{x}/{2^z-1-y}.terrain
        /// </summary>
        class   GisTerrainDirSource : public FEGisTileSource
        {
        public:
            /// <summary>
            /// 构造目录数据源
            /// </summary>
            /// <param name="ctx">引擎上下文</param>
            /// <param name="root">瓦片根目录</param>
            GisTerrainDirSource(FEContext& ctx,const String& root)
                : _ctx(ctx), _root(root)
            {}
            /// <summary>
            /// 扫描级别 0~24 确定可用范围
            /// </summary>
            /// <param name="error">失败原因</param>
            /// <returns>是否成功</returns>
            virtual bool    open(String& error) override
            {
                std::error_code ec;
                if (!std::filesystem::is_directory(_root,ec))
                {
                    error   =   "dem dir not found: " + _root;
                    return  false;
                }
                _minLevel   =   99;
                _maxLevel   =   -1;
                for (int z = 0; z <= 24; ++z)
                {
                    const   auto    dir =   std::filesystem::path(_root) / std::to_string(z);
                    if (!std::filesystem::is_directory(dir,ec))
                        continue;
                    _minLevel   =   std::min(_minLevel,z);
                    _maxLevel   =   std::max(_maxLevel,z);
                    LOG_INF("gis.dem: level=%d dir=%s",z,dir.string().c_str());
                }
                if (_maxLevel < _minLevel)
                {
                    error   =   "dem dir has no level: " + _root;
                    return  false;
                }
                LOG_INF("gis.dem: %s levels=[%d,%d]",_root.c_str(),_minLevel,_maxLevel);
                return  true;
            }
            /// <summary>
            /// 判断瓦片文件是否存在(带负缓存)
            /// </summary>
            /// <param name="id">瓦片编号</param>
            /// <returns>是否存在</returns>
            virtual bool    hasTile(const GisTileId& id) override
            {
                if (int32(id._z) < _minLevel || int32(id._z) > _maxLevel)
                    return  false;
                const   uint64    key =   tileKey(id);
                {
                    LockGuard lock(_mutex);
                    const   auto    it  =   _present.find(key);
                    if (it != _present.end())
                        return  it->second;
                }
                std::error_code ec;
                const   bool    exists  =   std::filesystem::is_regular_file(pathOf(id),ec);
                {
                    LockGuard lock(_mutex);
                    _present[key]   =   exists;
                }
                return  exists;
            }
            /// <summary>
            /// 读取 .terrain 原始字节
            /// </summary>
            /// <param name="id">瓦片编号</param>
            /// <param name="bytes">输出字节</param>
            /// <returns>是否成功</returns>
            virtual bool    readTile(const GisTileId& id,std::vector<uint8>& bytes) override
            {
                if (!hasTile(id))
                    return  false;
                FILE*   fp  =   nullptr;
                const   auto    fileName    =   pathOf(id).string();
                if (fopen_s(&fp,fileName.c_str(),"rb") != 0 || fp == nullptr)
                    return  false;
                fseek(fp,0,SEEK_END);
                const   long    length  =   ftell(fp);
                fseek(fp,0,SEEK_SET);
                if (length <= 0)
                {
                    fclose(fp);
                    return  false;
                }
                bytes.resize(size_t(length));
                const   size_t  read    =   fread(bytes.data(),1,bytes.size(),fp);
                fclose(fp);
                bytes.resize(read);
                return  read > 0;
            }
            /// <summary>
            /// 数据源描述
            /// </summary>
            /// <returns>描述文本</returns>
            virtual String info() const override
            {
                return  "terrain:" + _root;
            }
            /// <summary>
            /// 最小级别
            /// </summary>
            /// <returns>最小可用级别</returns>
            virtual int32   minLevel() const override
            {
                return  _minLevel;
            }
            /// <summary>
            /// 最大级别
            /// </summary>
            /// <returns>最大可用级别</returns>
            virtual int32   maxLevel() const override
            {
                return  _maxLevel;
            }
        private:
            /// <summary>
            /// 瓦片键(用于负缓存)
            /// </summary>
            /// <param name="id">瓦片编号</param>
            /// <returns>64 位键</returns>
            static  uint64    tileKey(const GisTileId& id)
            {
                return  (uint64(uint32(id._z)) << 48)
                      | (uint64(uint32(id._y)) << 24)
                      |  uint64(uint32(id._x));
            }
            /// <summary>
            /// 瓦片文件路径:文件行号按南向北存储
            /// </summary>
            /// <param name="id">瓦片编号</param>
            /// <returns>路径</returns>
            std::filesystem::path   pathOf(const GisTileId& id) const
            {
                const   uint64  rows    =   uint64(1) << id._z;
                const   uint64  fileRow =   rows - 1 - id._y;
                return  std::filesystem::path(_root)
                        / std::to_string(id._z)
                        / std::to_string(id._x)
                        / (std::to_string(fileRow) + ".terrain");
            }
            String                     _root;
            FEContext&                      _ctx;
            Mutex                      _mutex;
            std::map<uint64,bool>         _present;
            int32                           _minLevel   =   0;
            int32                           _maxLevel   =   -1;
        };
    }

    GisTileSourcePtr    gisCreateFepkSource(FEContext& ctx,const String& fileName,String& error)
    {
        auto    source  =   std::make_shared<GisFepkSource>(ctx,fileName);
        if (!source->open(error))
            return  nullptr;
        return  source;
    }

    GisTileSourcePtr    gisCreateTerrainSource(FEContext& ctx,const String& dir,String& error)
    {
        auto    source  =   std::make_shared<GisTerrainDirSource>(ctx,dir);
        if (!source->open(error))
            return  nullptr;
        return  source;
    }

    bool    gisDecodeTerrain(const std::vector<uint8>& raw,int32& size,std::vector<float>& heights,
                             real scale,real bias)
    {
        std::vector<uint8>    inflated;
        const   uint8*          data    =   raw.data();
        size_t                  length  =   raw.size();
        if (length >= 2 && raw[0] == 0x1F && raw[1] == 0x8B)
        {
            if (!gisGunzip(raw.data(),raw.size(),inflated))
                return  false;
            data    =   inflated.data();
            length  =   inflated.size();
        }
        const   int     edge    =   65;
        const   size_t  need    =   size_t(edge * edge * 2);
        if (length < need)
            return  false;
        size    =   edge;
        heights.resize(size_t(edge * edge));
        for (int i = 0; i < edge * edge; ++i)
        {
            const   int16 v   =   int16(uint16(data[i * 2]) | (uint16(data[i * 2 + 1]) << 8));
            real    h   =   real(v) * scale + bias;
            if (h < 0.0)
                h   =   0.0;
            heights[size_t(i)]  =   float(h);
        }
        return  true;
    }
}
