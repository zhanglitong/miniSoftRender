#pragma     once

#include    <cstdint>
#include    <mutex>
#include    <string>
#include    <unordered_map>
#include    <vector>

#include    "../FEDefine.h"
#include    "../FEObject.h"
#include    "../graphic/FETexture.h"
#include    "../node/FENode.hpp"

namespace   FE
{
    /// <summary>
    /// 缓存资源类型。淘汰按依赖倒序执行:先释放贴图,再释放整包内容,
    /// 保证内容包里的材质/网格不会持有已释放的贴图。
    /// </summary>
    enum    class   CacheKind :uint8
    {
        /// <summary>
        /// 内容包:瓦片 .glb 解析结果(节点/网格/材质/贴图的整棵子树)
        /// </summary>
        Content     =   0,
        /// <summary>
        /// 贴图:外部图片按 路径+mtime+采样/格式参数 复用,跳过解码与上传
        /// </summary>
        Texture     =   1,
    };
    /// <summary>
    /// 缓存资源类型的种类数
    /// </summary>
    constexpr   uint32  kCacheKindCount  =   2;

    /// <summary>
    /// 一条缓存记录。内容包条目使用 nodes,贴图条目使用 texture,两者互斥。
    /// </summary>
    struct  CacheEntry
    {
        /// <summary>
        /// 资源类型
        /// </summary>
        CacheKind   kind        =   CacheKind::Content;
        /// <summary>
        /// 贴图型条目持有的引用
        /// </summary>
        TexPtr      texture;
        /// <summary>
        /// 内容包条目持有的节点子树
        /// </summary>
        Nodes       nodes;
        /// <summary>
        /// 记账字节数(内容包 = glb 原始字节 + 解码后纹理估算)
        /// </summary>
        uint64      bytes       =   0;
        /// <summary>
        /// 内容版本(文件 mtime + size 摘要),用于判断缓存是否仍与磁盘一致
        /// </summary>
        uint64      version     =   0;
        /// <summary>
        /// 最近一次命中/挂接的逻辑时钟,LRU 淘汰依据
        /// </summary>
        uint64      lastUse     =   0;
        /// <summary>
        /// 外部挂接引用计数:大于 0 表示正被使用,淘汰时跳过
        /// </summary>
        uint32      refs        =   0;
        /// <summary>
        /// 累计命中次数
        /// </summary>
        uint32      hits        =   0;
        /// <summary>
        /// 是否只有缓存持有(没有外部引用)
        /// </summary>
        bool        cacheOnly   =   true;
    };

    /// <summary>
    /// 缓存记账统计快照
    /// </summary>
    struct  CacheStats
    {
        /// <summary>
        /// 命中次数
        /// </summary>
        uint64      hits        =   0;
        /// <summary>
        /// 未命中次数
        /// </summary>
        uint64      misses      =   0;
        /// <summary>
        /// 各类型的命中次数(0=内容包, 1=贴图)
        /// </summary>
        uint64      hitsOf[kCacheKindCount]     =   {};
        /// <summary>
        /// 各类型的未命中次数
        /// </summary>
        uint64      missesOf[kCacheKindCount]   =   {};
        /// <summary>
        /// 真正释放的条目数(含 LRU 淘汰与水位裁剪)
        /// </summary>
        uint64      evicts      =   0;
        /// <summary>
        /// 淘汰后仍未回到水线以下的次数(全部条目都被引用/单条超预算)
        /// </summary>
        uint64      evictFails  =   0;
        /// <summary>
        /// 因单条超过整份预算而拒绝入队的次数
        /// </summary>
        uint64      rejected    =   0;
        /// <summary>
        /// 累计释放字节数
        /// </summary>
        uint64      evictBytes  =   0;
        /// <summary>
        /// 当前占用字节
        /// </summary>
        uint64      bytes       =   0;
        /// <summary>
        /// 当前条目数
        /// </summary>
        uint32      count       =   0;
        /// <summary>
        /// 各类型的占用字节
        /// </summary>
        uint64      bytesOf[kCacheKindCount]    =   {};
        /// <summary>
        /// 各类型的条目数
        /// </summary>
        uint32      countOf[kCacheKindCount]    =   {};
    };

    /// <summary>
    /// 3D 资源统一缓存记账层(进程内单例)。
    /// - 只做记账、LRU 排序与预算裁剪,不参与资源创建/解析;
    /// - 资源"释放"时登记入队,真正内存释放只发生在预算超限淘汰或 clear();
    /// - 条目被取走后所有权交给调用者,缓存不再持有,不会被重复复用;
    /// - 所有接口内部加锁,但载荷(节点/纹理/材质)的析构一律在锁外完成,
    ///   避免在持锁状态下进入设备 gpuMutex 形成锁序倒置。
    /// </summary>
    class   FE_API  FEAssetCache
    {
    public:
        /// <summary>
        /// 全局单例
        /// </summary>
        /// <returns>缓存实例引用</returns>
        static  FEAssetCache&   instance();
        /// <summary>
        /// 设置缓存字节预算(缩小预算时会立即按 LRU 裁剪)
        /// </summary>
        /// <param name="bytes">预算字节数</param>
        void    setBudget(uint64 bytes);
        /// <summary>
        /// 当前缓存字节预算
        /// </summary>
        /// <returns>预算字节数</returns>
        uint64  budget() const;
        /// <summary>
        /// 当前缓存占用字节
        /// </summary>
        /// <returns>占用字节数</returns>
        uint64  bytes() const;
        /// <summary>
        /// 当前缓存条目数
        /// </summary>
        /// <returns>条目数</returns>
        uint32  count() const;
        /// <summary>
        /// 记账统计快照
        /// </summary>
        /// <returns>统计副本</returns>
        CacheStats  stats() const;
        /// <summary>
        /// 强制淘汰直到占用不超过指定字节数
        /// </summary>
        /// <param name="keepBytes">保留字节数上限</param>
        /// <returns>被释放的条目数</returns>
        uint32  trimTo(uint64 keepBytes);
        /// <summary>
        /// 清空全部条目并释放资源(由使用方在自身销毁时调用)
        /// </summary>
        /// <returns>释放的字节数</returns>
        uint64  clear();
    public:
        /// <summary>
        /// 内容包入缓存,超出预算时按 LRU 淘汰(先材质、再贴图、最后内容)
        /// </summary>
        /// <param name="key">缓存键(须包含内容版本)</param>
        /// <param name="nodes">内容包节点子树,入队后所有权归缓存</param>
        /// <param name="bytes">记账字节数</param>
        /// <param name="version">内容版本</param>
        /// <returns>true 表示已入队</returns>
        bool    insertContent(const String& key,Nodes&& nodes,uint64 bytes,uint64 version);
        /// <summary>
        /// 取走命中的内容包:条目移出缓存,所有权交给调用者
        /// </summary>
        /// <param name="key">缓存键</param>
        /// <param name="nodes">输出节点子树</param>
        /// <param name="bytes">输出记账字节数</param>
        /// <returns>true 表示命中</returns>
        bool    takeContent(const String& key,Nodes& nodes,uint64& bytes);
        /// <summary>
        /// 对象型资源(贴图)入缓存
        /// </summary>
        /// <param name="key">缓存键(须包含内容版本 + 采样/格式参数)</param>
        /// <param name="texture">贴图引用</param>
        /// <param name="bytes">记账字节数</param>
        /// <param name="version">内容版本</param>
        /// <returns>true 表示已入队</returns>
        bool    insertTexture(const String& key,const TexPtr& texture,uint64 bytes,uint64 version);
        /// <summary>
        /// 命中贴图:返回强引用但不移出条目,调用方可跨线程安全使用
        /// (条目之后被淘汰也不会影响调用方持有的对象)
        /// </summary>
        /// <param name="key">缓存键</param>
        /// <param name="texture">输出贴图引用</param>
        /// <returns>true 表示命中</returns>
        bool    acquireTexture(const String& key,TexPtr& texture);
        /// <summary>
        /// 取走命中的贴图:条目移出缓存,所有权交给调用者
        /// </summary>
        /// <param name="key">缓存键</param>
        /// <param name="texture">输出贴图引用</param>
        /// <param name="bytes">输出记账字节数</param>
        /// <returns>true 表示命中</returns>
        bool    takeTexture(const String& key,TexPtr& texture,uint64& bytes);
        /// <summary>
        /// 记录一次未命中。缓存探测是高频操作(每帧每个候选瓦片都要查),
        /// 命中率应按"真实加载尝试"统计,因此未命中由调用方在确定走回退路径时登记
        /// </summary>
        /// <param name="kind">资源类型</param>
        void    noteMiss(CacheKind kind);
        /// <summary>
        /// 设置条目的外部引用计数:大于 0 表示正被使用,淘汰时跳过;归零后可淘汰
        /// </summary>
        /// <param name="key">缓存键</param>
        /// <param name="refs">引用计数</param>
        /// <returns>true 表示条目存在</returns>
        bool    setRefs(const String& key,uint32 refs);
    public:
        /// <summary>
        /// 构造内容包缓存键:文件路径 + mtime + 文件大小 + 加载选项。
        /// 版本(mtime + size 摘要)同时输出,便于条目侧记录与调试。
        /// </summary>
        /// <param name="uri">内容文件路径</param>
        /// <param name="options">加载选项串(解析参数不同的内容不能互相复用)</param>
        /// <param name="key">输出缓存键</param>
        /// <param name="version">输出内容版本</param>
        /// <returns>true 表示文件信息可读(否则不应参与缓存)</returns>
        static  bool    contentKey(const String& uri,const String& options,String& key,uint64& version);
    protected:
        FEAssetCache()  =   default;
        CacheEntry* findEntry(CacheKind kind,const String& key);
        /// <summary>
        /// 从缓存释放条目(调用方须持有锁),载荷移入 released 由锁外析构
        /// </summary>
        void    releaseLocked(std::unordered_map<String,CacheEntry>::iterator itr,std::vector<CacheEntry>& released);
        /// <summary>
        /// 按依赖倒序淘汰直到占用不超过目标字节(调用方须持有锁)
        /// </summary>
        uint32  evictLocked(uint64 target,std::vector<CacheEntry>& released);
        /// <summary>
        /// 记录条目增加/减少的记账数据(调用方须持有锁)
        /// </summary>
        void    accountLocked(CacheKind kind,uint64 bytes,int sign);
    protected:
        /// <summary>
        /// 保护条目表与统计的互斥锁
        /// </summary>
        mutable std::mutex                  _mutex;
        /// <summary>
        /// 键 → 条目
        /// </summary>
        std::unordered_map<String,CacheEntry>   _entries;
        /// <summary>
        /// 逻辑时钟:每次命中/挂接入队自增,LRU 比较依据
        /// </summary>
        uint64                              _clock      =   0;
        /// <summary>
        /// 当前占用字节
        /// </summary>
        uint64                              _bytes      =   0;
        /// <summary>
        /// 缓存字节预算
        /// </summary>
        uint64                              _budget     =   64ull * 1024ull * 1024ull;
        /// <summary>
        /// 统计
        /// </summary>
        CacheStats                          _stats;
    };

    /// <summary>
    /// 解析会话:解析线程只读命中 + 暂存新建资源,主线程统一入队。
    /// 用于 glTF 解析路径:worker 需要查缓存才能跳过图片解码,但缓存表只允许
    /// 主线程写入,因此 worker 的新资源先进入本会话的暂存队列。
    /// </summary>
    class   FE_API  FEAssetCacheSession
    {
    public:
        /// <summary>
        /// 命中贴图(解析线程):返回强引用,条目保留在缓存中继续供其它瓦片命中
        /// </summary>
        /// <param name="key">缓存键</param>
        /// <param name="texture">输出贴图引用</param>
        /// <returns>true 表示命中</returns>
        bool    acquireTexture(const String& key,TexPtr& texture);
        /// <summary>
        /// 暂存新建贴图(解析线程):不写缓存表,由主线程 flush 统一入队
        /// </summary>
        /// <param name="key">缓存键</param>
        /// <param name="texture">新建的贴图</param>
        /// <param name="bytes">记账字节数</param>
        /// <param name="version">内容版本</param>
        void    stageTexture(const String& key,const TexPtr& texture,uint64 bytes,uint64 version);
        /// <summary>
        /// 提交暂存项(主线程),返回成功入队的条目数
        /// </summary>
        /// <returns>入队条目数</returns>
        uint32  flush();
        /// <summary>
        /// 丢弃全部暂存项(停止/销毁时调用)
        /// </summary>
        void    discard();
        /// <summary>
        /// 当前暂存项数量
        /// </summary>
        /// <returns>暂存项数量</returns>
        uint32  pending() const;
    protected:
        /// <summary>
        /// 待入队的贴图条目
        /// </summary>
        struct  Staged
        {
            String  key;
            TexPtr  texture;
            uint64  bytes   =   0;
            uint64  version =   0;
        };
        /// <summary>
        /// 保护暂存队列的互斥锁(解析线程写入,主线程取走)
        /// </summary>
        mutable std::mutex  _mutex;
        /// <summary>
        /// 暂存队列
        /// </summary>
        std::vector<Staged> _staged;
    };
}
