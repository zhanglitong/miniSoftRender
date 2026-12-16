#include    "../../inc/cache/FEAssetCache.hpp"

#include    <algorithm>
#include    <filesystem>
#include    <system_error>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 版本摘要混合常量(FNV-64 偏移基)
        /// </summary>
        constexpr   uint64  kHashSeed  =   1469598103934665603ull;
        /// <summary>
        /// 版本摘要混合常量(FNV-64 质数)
        /// </summary>
        constexpr   uint64  kHashPrime =   1099511628211ull;
        /// <summary>
        /// 版本摘要混合
        /// </summary>
        uint64  mixVersion(uint64 h,uint64 v)
        {
            return  (h ^ v) * kHashPrime;
        }
        /// <summary>
        /// LRU 比较:最近使用更早的优先淘汰;同一时刻优先释放占用更大的条目
        /// </summary>
        bool    lruLess(const CacheEntry& a,const CacheEntry& b)
        {
            if (a.lastUse != b.lastUse)
                return  a.lastUse < b.lastUse;
            return  a.bytes > b.bytes;
        }
    }

    FEAssetCache&   FEAssetCache::instance()
    {
        static  FEAssetCache    sCache;
        return  sCache;
    }
    void    FEAssetCache::setBudget(uint64 bytes)
    {
        std::vector<CacheEntry> released;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _budget =   bytes;
            evictLocked(_budget,released);
        }
        /// 载荷在锁外析构:纹理/材质的析构会进入设备 gpuMutex,不能持缓存锁进行
    }
    uint64  FEAssetCache::budget() const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return  _budget;
    }
    uint64  FEAssetCache::bytes() const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return  _bytes;
    }
    uint32  FEAssetCache::count() const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return  uint32(_entries.size());
    }
    CacheStats  FEAssetCache::stats() const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return  _stats;
    }
    void    FEAssetCache::accountLocked(CacheKind kind,uint64 bytes,int sign)
    {
        const   uint32  index   =   uint32(kind);
        if (index >= kCacheKindCount)
            return;
        if (sign > 0)
        {
            _bytes          +=  bytes;
            ++ _stats.countOf[index];
            ++ _stats.count;
            _stats.bytesOf[index]   +=  bytes;
            _stats.bytes            +=  bytes;
        }
        else
        {
            _bytes          -=  (std::min)(_bytes,bytes);
            if (_stats.countOf[index] > 0)
                --  _stats.countOf[index];
            if (_stats.count > 0)
                --  _stats.count;
            _stats.bytesOf[index]   -=  (std::min)(_stats.bytesOf[index],bytes);
            _stats.bytes            -=  (std::min)(_stats.bytes,bytes);
        }
    }
    CacheEntry* FEAssetCache::findEntry(CacheKind kind,const String& key)
    {
        auto    itr =   _entries.find(key);
        if (itr == _entries.end() || itr->second.kind != kind)
            return  nullptr;
        return  &itr->second;
    }
    void    FEAssetCache::releaseLocked(std::unordered_map<String,CacheEntry>::iterator itr,std::vector<CacheEntry>& released)
    {
        if (itr == _entries.end())
            return;
        const   uint64  bytes   =   itr->second.bytes;
        accountLocked(itr->second.kind,bytes,-1);
        ++  _stats.evicts;
        _stats.evictBytes   +=  bytes;
        /// 载荷所有权移出条目表,真正的析构由调用方在锁外完成
        released.emplace_back(std::move(itr->second));
        _entries.erase(itr);
    }
    uint32  FEAssetCache::evictLocked(uint64 target,std::vector<CacheEntry>& released)
    {
        uint32  count   =   0;
        if (_bytes <= target)
            return  0;
        /// 依赖倒序:先淘汰贴图,再淘汰整包内容
        const   CacheKind   order[kCacheKindCount]   =   {   CacheKind::Texture
                                                          ,   CacheKind::Content };
        for (uint32 k = 0; k < kCacheKindCount; ++k)
        {
            while (_bytes > target)
            {
                auto    best    =   _entries.end();
                for (auto itr = _entries.begin(); itr != _entries.end(); ++itr)
                {
                    const   CacheEntry& entry   =   itr->second;
                    if (entry.kind != order[k] || entry.refs != 0)
                        continue;
                    if (best == _entries.end() || lruLess(entry,best->second))
                        best    =   itr;
                }
                if (best == _entries.end())
                    break;
                releaseLocked(best,released);
                ++  count;
            }
            if (_bytes <= target)
                break;
        }
        /// 全部条目都被引用或单条即超预算:记录一次未达标,便于观察
        if (_bytes > target)
            ++  _stats.evictFails;
        return  count;
    }
    uint32  FEAssetCache::trimTo(uint64 keepBytes)
    {
        std::vector<CacheEntry> released;
        uint32  count   =   0;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            count   =   evictLocked(keepBytes,released);
        }
        return  count;
    }
    uint64  FEAssetCache::clear()
    {
        std::vector<CacheEntry> released;
        uint64  bytes   =   0;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            bytes   =   _bytes;
            released.reserve(_entries.size());
            for (auto& kv : _entries)
                released.emplace_back(std::move(kv.second));
            _entries.clear();
            _bytes      =   0;
            _stats.bytes    =   0;
            _stats.count    =   0;
            for (uint32 i = 0; i < kCacheKindCount; ++i)
            {
                _stats.bytesOf[i]   =   0;
                _stats.countOf[i]   =   0;
            }
        }
        /// released 在此处析构,设备资源在锁外、且在设备销毁之前归还
        return  bytes;
    }
    bool    FEAssetCache::insertContent(const String& key,Nodes&& nodes,uint64 bytes,uint64 version)
    {
        if (key.empty() || nodes.empty())
            return  false;
        std::vector<CacheEntry> released;
        bool    ok  =   false;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            /// 同一内容只允许一份:重复入队说明所有权管理出错,丢弃新数据
            if (_entries.find(key) != _entries.end())
                return  false;
            /// 单条即超过整份预算:入队后会被自己淘汰,直接拒绝
            if (bytes > _budget)
            {
                ++  _stats.rejected;
                return  false;
            }
            evictLocked(_budget - bytes,released);
            CacheEntry  entry;
            entry.kind      =   CacheKind::Content;
            entry.nodes     =   std::move(nodes);
            entry.bytes     =   bytes;
            entry.version   =   version;
            entry.lastUse   =   ++_clock;
            entry.refs      =   0;
            entry.cacheOnly =   true;
            accountLocked(entry.kind,entry.bytes,1);
            _entries.emplace(key,std::move(entry));
            ok  =   true;
        }
        return  ok;
    }
    bool    FEAssetCache::takeContent(const String& key,Nodes& nodes,uint64& bytes)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        CacheEntry* entry   =   findEntry(CacheKind::Content,key);
        if (entry == nullptr || entry->nodes.empty())
            return  false;
        nodes   =   std::move(entry->nodes);
        bytes   =   entry->bytes;
        entry->lastUse  =   ++_clock;
        entry->cacheOnly    =   false;
        ++  entry->hits;
        ++  _stats.hits;
        ++  _stats.hitsOf[uint32(CacheKind::Content)];
        /// 条目被取走:缓存不再持有,避免两个瓦片同时复用同一份节点子树
        accountLocked(entry->kind,entry->bytes,-1);
        _entries.erase(_entries.find(key));
        return  true;
    }
    bool    FEAssetCache::insertTexture(const String& key,const TexPtr& texture,uint64 bytes,uint64 version)
    {
        if (key.empty() || texture == nullptr)
            return  false;
        std::vector<CacheEntry> released;
        bool    ok  =   false;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            if (_entries.find(key) != _entries.end())
                return  false;
            if (bytes > _budget)
            {
                ++  _stats.rejected;
                return  false;
            }
            evictLocked(_budget - bytes,released);
            CacheEntry  entry;
            entry.kind      =   CacheKind::Texture;
            entry.texture   =   texture;
            entry.bytes     =   bytes;
            entry.version   =   version;
            entry.lastUse   =   ++_clock;
            entry.refs      =   0;
            entry.cacheOnly =   true;
            accountLocked(entry.kind,entry.bytes,1);
            _entries.emplace(key,std::move(entry));
            ok  =   true;
        }
        return  ok;
    }
    bool    FEAssetCache::acquireTexture(const String& key,TexPtr& texture)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        CacheEntry* entry   =   findEntry(CacheKind::Texture,key);
        if (entry == nullptr || entry->texture == nullptr)
        {
            ++  _stats.misses;
            ++  _stats.missesOf[uint32(CacheKind::Texture)];
            return  false;
        }
        /// 命中即刷新 LRU;条目保留,其它瓦片仍可继续命中同一张贴图
        entry->lastUse  =   ++_clock;
        entry->cacheOnly    =   false;
        ++  entry->hits;
        ++  _stats.hits;
        ++  _stats.hitsOf[uint32(CacheKind::Texture)];
        texture =   entry->texture;
        return  true;
    }
    bool    FEAssetCache::takeTexture(const String& key,TexPtr& texture,uint64& bytes)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        CacheEntry* entry   =   findEntry(CacheKind::Texture,key);
        if (entry == nullptr || entry->texture == nullptr)
        {
            ++  _stats.misses;
            ++  _stats.missesOf[uint32(CacheKind::Texture)];
            return  false;
        }
        texture =   entry->texture;
        bytes   =   entry->bytes;
        entry->lastUse  =   ++_clock;
        entry->cacheOnly    =   false;
        ++  entry->hits;
        ++  _stats.hits;
        ++  _stats.hitsOf[uint32(CacheKind::Texture)];
        accountLocked(entry->kind,entry->bytes,-1);
        /// 先把引用置空再删条目,保证对象不会在缓存锁内析构
        entry->texture  =   nullptr;
        _entries.erase(_entries.find(key));
        return  true;
    }
    void    FEAssetCache::noteMiss(CacheKind kind)
    {
        const   uint32  index   =   uint32(kind);
        if (index >= kCacheKindCount)
            return;
        std::lock_guard<std::mutex> lock(_mutex);
        ++  _stats.misses;
        ++  _stats.missesOf[index];
    }
    bool    FEAssetCache::setRefs(const String& key,uint32 refs)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        auto    itr =   _entries.find(key);
        if (itr == _entries.end())
            return  false;
        itr->second.refs        =   refs;
        itr->second.cacheOnly   =   (refs == 0);
        itr->second.lastUse     =   ++_clock;
        return  true;
    }
    bool    FEAssetCache::contentKey(const String& uri,const String& options,String& key,uint64& version)
    {
        key.clear();
        version =   0;
        if (uri.empty())
            return  false;
        namespace   fs  =   std::filesystem;
        std::error_code ec;
        const   auto    size    =   fs::file_size(uri,ec);
        if (ec)
            return  false;
        const   auto    mtime   =   fs::last_write_time(uri,ec);
        if (ec)
            return  false;
        const   uint64  stamp   =   uint64(int64(mtime.time_since_epoch().count()));
        version =   mixVersion(mixVersion(kHashSeed,stamp),uint64(size));
        /// 键必须包含版本(路径 + mtime + 大小 + 加载选项):
        /// 文件被替换或解析参数变化后,旧内容不能命中
        key     =   uri;
        key     +=  '|';
        key     +=  std::to_string(stamp);
        key     +=  '|';
        key     +=  std::to_string(uint64(size));
        key     +=  '|';
        key     +=  options;
        return  true;
    }

    bool    FEAssetCacheSession::acquireTexture(const String& key,TexPtr& texture)
    {
        return  FEAssetCache::instance().acquireTexture(key,texture);
    }
    void    FEAssetCacheSession::stageTexture(const String& key,const TexPtr& texture,uint64 bytes,uint64 version)
    {
        if (key.empty() || texture == nullptr)
            return;
        Staged  item;
        item.key        =   key;
        item.texture    =   texture;
        item.bytes      =   bytes;
        item.version    =   version;
        std::lock_guard<std::mutex> lock(_mutex);
        _staged.emplace_back(std::move(item));
    }
    uint32  FEAssetCacheSession::flush()
    {
        std::vector<Staged> staged;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            if (_staged.empty())
                return  0;
            staged.swap(_staged);
        }
        uint32  inserted    =   0;
        for (auto& item : staged)
        {
            if (FEAssetCache::instance().insertTexture(item.key,item.texture,item.bytes,item.version))
                ++  inserted;
        }
        return  inserted;
    }
    void    FEAssetCacheSession::discard()
    {
        std::vector<Staged> staged;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            staged.swap(_staged);
        }
        /// staged 在此处析构:贴图在设备销毁前归还
    }
    uint32  FEAssetCacheSession::pending() const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        return  uint32(_staged.size());
    }
}
