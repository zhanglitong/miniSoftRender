#pragma     once
#include    <atomic>
#include    <mutex>
#include    <vector>
#include    "../../../FEStreamReader.hpp"
#include    "../../../FEDateTime.hpp"
#include    "../../../FEReaderHelper.hpp"
#include    "../../../FEEntryList.hpp"
#include    "../../../FEFileInfor.hpp"
#include    "../../../node/FENode.hpp"
#include    "../../../node/FENodeTree.hpp"
#include    "../../../mesh/FEMeshOptimizer.hpp"
#include    "../../../material/FEMaterialOptimizer.hpp"
#include    "FEFormatFepj.hpp"
namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatFepjReader,"{D66C720A-3FB9-4794-B139-D360231E46E5}");

    class   FEFormatFepjReader :public FEStreamReader
    {
    public:
        using   Header  =   FEFepjHeader;
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatFepjReader)
    public:
        /// <summary>
        /// 构造读取器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatFepjReader(FEContext& ctx)
            :FEStreamReader(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">被拷贝的读取器</param>
        FEFormatFepjReader(const FEFormatFepjReader& other)
            :FEStreamReader(other)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>格式列表</returns>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 接口调用加载文件
        /// </summary>
        /// <param name="files">要读取的文件路径列表</param>
        /// <returns>成功读取的对象列表</returns>
        virtual Objects readFiles(const Strings& files) override
        {
            FESerializeCtx  xsCtx;
            ObjectCache     objectMap;
            Objects         result;
            xsCtx.query     =   [&](const OBJId& id,FEObject* object,FESerializeCtx::Option option)->FESerializeCtx::QResult
            {
                switch(option)
                {
                case FESerializeCtx::O_Query:
                    return  {objectMap.find(id),0};
                case FESerializeCtx::O_Cache:
                    objectMap.set(id,object);
                    return  {object,0};
                case FESerializeCtx::O_Progress:
                    return  {(FEProgress*)this,0};
                default:
                    return  {};
                }
            };
            xsCtx.reserve   =   [&](size_t count)
            {
                objectMap.reserve(objectMap.size() + count);
            };
            /// 计算所有文件大小
            for (auto& var : files)
            {
                xsCtx.allByte +=  FEFileInfor::fileSize(var);
            }
            /// 先收集场景中已加载的网格,本次解析遇到相同内容直接复用
            collectSceneMeshes(xsCtx);
            setParam(TBCXSerialize,&xsCtx);
            for (auto& file : files)
            {
                /// 任务取消:立即停止,不再打开后续文件
                if (isCanceled())
                {
                    LOG_INF("fepj: task canceled, stop before %s",file.c_str());
                    break;
                }
                /// 默认整文件读入内存后解析:对象反序列化需要频繁 seek,
                /// 内存读取器避免每次定位都回落到磁盘
                Buffer          buffer  =   FEBuffer::loadFile(_ctx,file.c_str());
                if (buffer == nullptr)
                {
                    LOG_ERR("fepj: cannot open %s",file.c_str());
                    continue;
                }
                FEReaderMemory  reader(_ctx,buffer);
                auto            temp    =   readReader(reader,&xsCtx);
                if (isCanceled())
                    break;
                result.insert(result.end(),temp.begin(),temp.end());
            }
            /// 多文件时跨文件引用可能在读后面的文件时才齐,统一在全部读完后告警
            const   size_t  unresolved  =   xsCtx.resolvePending();
            if (unresolved > 0)
                LOG_WAR("fepj: %zu pending reference(s) unresolved",unresolved);
            /// 所有引用回填完成后再做材质内容去重
            dedupObjects(result);
            /// 本次加载结束,释放纹理复用缓存(纹理实例本身由材质持有)
            xsCtx.clearTextureCache();
            /// 网格复用缓存同样只服务本次读取
            xsCtx.clearMeshCache();
            /// 参数里存的是栈上 xsCtx 的地址,离开作用域前必须清掉,
            /// 否则 reader 之后直接调用 readBuffers 会取到悬垂指针
            setParam(TBCXSerialize,TaskParam{});
            return  result;
        }
        /// <summary>
        /// 输入多个buffer,从多个buffer中读取对象数据
        /// </summary>
        /// <param name="buffers">待解析的内存缓冲区列表</param>
        /// <returns>成功读取的对象列表</returns>
        virtual Objects readBuffers(const Buffers& buffers) override
        {
            FESerializeCtx  newCtx;
            FESerializeCtx* pCtx    =   &newCtx;
            ObjectCache     objectMap;
            for (auto var : buffers)
            {
                if (var == nullptr)
                    continue;
                newCtx.allByte   +=  var->length();
            }
            /// 查询函数
            newCtx.query        =   [&](const OBJId& id,FEObject* object,FESerializeCtx::Option option)->FESerializeCtx::QResult
            {
                switch(option)
                {
                case FESerializeCtx::O_Query:
                    return  {objectMap.find(id),0};
                case FESerializeCtx::O_Cache:
                    objectMap.set(id,object);
                    return  {object,0};
                case FESerializeCtx::O_Progress:
                    return  {(FEProgress*)this,0};
                default:
                    return  {};
                }
            };
            newCtx.reserve      =   [&](size_t count)
            {
                objectMap.reserve(objectMap.size() + count);
            };
            /// 先查找是否已经设置了
            auto            parCtx =   param(TBCXSerialize);
            /// 如果已经设置，则使用设置的
            if (!std::holds_alternative<std::monostate>(parCtx))
            {
                pCtx    =   std::get<FESerializeCtx*>(parCtx);
            }
            /// 首次进入读取流程时收集场景已加载网格,后续批次共享同一份索引
            collectSceneMeshes(*pCtx);
            Objects         results;
            for (auto var : buffers)
            {
                /// 空缓冲区直接跳过,避免解引用空句柄
                if (var == nullptr)
                    continue;
                /// 任务取消:立即放弃剩余 buffer
                if (isCanceled())
                {
                    LOG_INF("fepj: task canceled, stop reading buffers");
                    return  {};
                }
                FEReaderMemory  reader(_ctx,var);
                auto            temp    =   readReader(reader,pCtx);
                if (isCanceled())
                    return  {};
                results.insert(results.end(),temp.begin(),temp.end());
            }
            /// 所有对象读完、对象表完整后,统一回填反序列化期间登记的前向引用
            /// 使用外部 ctx(多文件场景)时由 readFiles 在全部读完后统一告警
            const   bool    ownCtx      =   pCtx == &newCtx;
            const   size_t  unresolved  =   pCtx->resolvePending(ownCtx);
            if (unresolved > 0 && ownCtx)
                LOG_WAR("fepj: %zu pending reference(s) unresolved",unresolved);
            /// 外部上下文由多批次共享,无法判断终批,只在自有上下文时收口去重
            if (ownCtx)
            {
                /// 材质内容去重(网格已在对象流中按指纹复用)
                dedupObjects(results);
                /// 本次加载结束,释放纹理复用缓存(纹理实例本身由材质持有)
                pCtx->clearTextureCache();
                /// 网格复用缓存同样只服务本次读取
                pCtx->clearMeshCache();
            }
            return  results;
        }
    protected:
        /// <summary>
        /// 反序列化对象表:开放寻址的扁平哈希表(键为对象 id,值为对象句柄)。
        /// 相比 std::unordered_map 省掉每个条目的独立节点分配,查找只访问连续内存;
        /// 百万级对象下逐个释放哈希节点是加载尾段的主要停顿,这里随槽表一次性释放。
        /// 分片加锁支持并行解析时共享读写,单线程路径不加锁
        /// </summary>
        class   ObjectCache
        {
        public:
            /// <summary>
            /// 分片数量(并行解析时降低锁竞争)
            /// </summary>
            static  constexpr   size_t  ShardCount  =   8;
            /// <summary>
            /// 哈希槽:占用状态由 _used 标记,id 全零的对象同样可以正常入表
            /// </summary>
            struct  Entry
            {
                /// 对象 id
                FEUuid      _id;
                /// 对象句柄
                Object      _object;
                /// 是否已占用
                bool        _used   =   false;
            };
            /// <summary>
            /// 哈希槽列表
            /// </summary>
            using   Entries     =   std::vector<Entry>;
            /// <summary>
            /// 分片:一张槽表、一把锁与已用槽数
            /// </summary>
            struct  Shard
            {
                /// 槽表,容量为 2 的幂
                Entries             _slots;
                /// 保护槽表(仅并行模式下使用)
                mutable std::mutex  _mutex;
                /// 已用槽数
                size_t              _count  =   0;
            };
        public:
            /// <summary>
            /// 设置是否加锁:并行解析前后切换
            /// </summary>
            /// <param name="locking">true 表示共享读写需要加锁</param>
            inline  void    setLocking(bool locking)
            {
                _locking    =   locking;
            }
            /// <summary>
            /// 按预期对象数一次性预留容量,避免加载过程中反复扩容
            /// </summary>
            /// <param name="count">预期对象总数</param>
            void    reserve(size_t count)
            {
                if (count == 0)
                    return;
                const   size_t  perShard    =   count / ShardCount + 1;
                size_t          want        =   1024;
                /// 负载因子不超过 0.7
                while (want * 7 / 10 < perShard)
                    want    <<=   1;
                for (auto& shard : _shards)
                {
                    std::unique_lock<std::mutex>    lock(shard._mutex,std::defer_lock);
                    if (_locking)
                        lock.lock();
                    if (shard._slots.size() >= want)
                        continue;
                    if (shard._slots.empty())
                    {
                        shard._slots.resize(want);
                        continue;
                    }
                    /// 扩容会改变掩码,已有条目必须按新掩码重新插入,
                    /// 否则旧的探测起点全部偏移,这些对象将再也查不到
                    while (shard._slots.size() < want)
                        grow(shard);
                }
            }
            /// <summary>
            /// 按 id 查询对象
            /// </summary>
            /// <param name="id">对象 id</param>
            /// <returns>命中的对象指针,未命中返回 nullptr</returns>
            FEObject*   find(const FEUuid& id)
            {
                const   uint64  hash    =   std::hash<FEUuid>()(id);
                Shard&          shard   =   _shards[hash % ShardCount];
                std::unique_lock<std::mutex>    lock(shard._mutex,std::defer_lock);
                if (_locking)
                    lock.lock();
                /// 槽表判空与掩码必须在加锁后读取:并行解析时其他线程可能正在扩容
                if (shard._slots.empty())
                    return  nullptr;
                const   size_t  mask    =   shard._slots.size() - 1;
                size_t          idx     =   size_t(hash >> 3) & mask;
                for (;;)
                {
                    Entry&  entry   =   shard._slots[idx];
                    if (!entry._used)
                        return  nullptr;
                    if (entry._id == id)
                        return  entry._object.get();
                    idx =   (idx + 1) & mask;
                }
            }
            /// <summary>
            /// 登记一个对象:同 id 已登记时覆盖
            /// </summary>
            /// <param name="id">对象 id</param>
            /// <param name="object">对象指针</param>
            void    set(const FEUuid& id,FEObject* object)
            {
                /// 零 id 表示"无对象 id",引用解析也不会按零 id 查找,不进入查找表
                if (id.isZero())
                    return;
                const   uint64  hash    =   std::hash<FEUuid>()(id);
                Shard&          shard   =   _shards[hash % ShardCount];
                std::unique_lock<std::mutex>    lock(shard._mutex,std::defer_lock);
                if (_locking)
                    lock.lock();
                if (shard._slots.empty())
                    shard._slots.resize(1024);
                else if ((shard._count + 1) * 10 >= shard._slots.size() * 7)
                    grow(shard);
                insert(shard,hash,id,object);
            }
            /// <summary>
            /// 已登记对象数
            /// </summary>
            /// <returns>对象总数</returns>
            inline  size_t  size() const
            {
                size_t  total   =   0;
                for (auto& shard : _shards)
                {
                    std::unique_lock<std::mutex>    lock(shard._mutex,std::defer_lock);
                    if (_locking)
                        lock.lock();
                    total   +=  shard._count;
                }
                return  total;
            }
        protected:
            /// <summary>
            /// 在容量足够的槽表中插入或覆盖
            /// </summary>
            /// <param name="shard">目标分片</param>
            /// <param name="hash">id 的哈希值</param>
            /// <param name="id">对象 id</param>
            /// <param name="object">对象指针</param>
            static  void    insert(Shard& shard,uint64 hash,const FEUuid& id,FEObject* object)
            {
                const   size_t  mask    =   shard._slots.size() - 1;
                size_t          idx     =   size_t(hash >> 3) & mask;
                for (;;)
                {
                    Entry&  entry   =   shard._slots[idx];
                    if (!entry._used)
                    {
                        entry._id       =   id;
                        entry._object   =   Object(object);
                        entry._used     =   true;
                        ++ shard._count;
                        return;
                    }
                    if (entry._id == id)
                    {
                        entry._object   =   Object(object);
                        return;
                    }
                    idx =   (idx + 1) & mask;
                }
            }
            /// <summary>
            /// 槽表扩容一倍并重排已有条目
            /// </summary>
            /// <param name="shard">目标分片</param>
            static  void    grow(Shard& shard)
            {
                Entries     olds;
                olds.swap(shard._slots);
                shard._slots.resize(olds.size() * 2);
                shard._count    =   0;
                for (auto& entry : olds)
                {
                    if (!entry._used)
                        continue;
                    insert(shard,std::hash<FEUuid>()(entry._id),entry._id,entry._object.get());
                }
            }
        protected:
            /// 分片表
            Shard               _shards[ShardCount];
            /// 是否并行模式(并行解析时共享读写需要加锁)
            std::atomic<bool>   _locking    =   false;
        };
    protected:
        /// <summary>
        /// 收集当前场景(节点树)中已带指纹的网格并登记到反序列化上下文,
        /// 供本次解析遇到相同内容网格时直接复用;上下文已有网格表时
        /// 说明是同一读取流程的后续批次,不重复收集
        /// </summary>
        /// <param name="ctx">反序列化上下文</param>
        void    collectSceneMeshes(FESerializeCtx& ctx)
        {
            if (ctx._meshCache)
                return;
            MeshUSet    seen;
            Meshs       meshes;
            for (auto& root : _ctx.nodeTree().topLevelNodes())
                collectNodeMeshes(root,seen,meshes);
            FEMesh::registerDeserialize(ctx,meshes);
        }
        /// <summary>
        /// 递归收集节点引用的已指纹网格(同一网格只登记一次)
        /// </summary>
        /// <param name="node">遍历起点节点</param>
        /// <param name="seen">已收集集合,避免重复登记共享网格</param>
        /// <param name="meshes">输出的网格列表</param>
        static  void    collectNodeMeshes(const Node& node,MeshUSet& seen,Meshs& meshes)
        {
            if (node == nullptr)
                return;
            Mesh    mesh    =   node->mesh();
            if (mesh != nullptr && mesh->hasFingerprint() && seen.emplace(mesh).second)
                meshes.push_back(mesh);
            for (auto& child : node->children())
                collectNodeMeshes(child,seen,meshes);
        }
        /// <summary>
        /// 收集读取结果中的节点根(内容去重的遍历入口)
        /// </summary>
        /// <param name="objects">读取得到的根对象列表</param>
        /// <returns>节点根列表</returns>
        static  Nodes   rootNodes(const Objects& objects)
        {
            Nodes   roots;
            roots.reserve(objects.size());
            for (auto var : objects)
            {
                Node    node    =   var ? var->cast<FENode>() : nullptr;
                if (node != nullptr)
                    roots.push_back(node);
            }
            return  roots;
        }
        /// <summary>
        /// 是否启用网格内容去重:默认开启。网格指纹随文件落盘,复用只需一次查表;
        /// 未带指纹的网格(旧文件/参数化网格)不参与复用,不会触发顶点数据的重新哈希
        /// </summary>
        /// <returns>true 表示启用</returns>
        bool    meshDedupEnabled()
        {
            auto    value   =   param(TBCXMeshDedup);
            if (std::holds_alternative<bool>(value))
                return  std::get<bool>(value);
            return  true;
        }
        /// <summary>
        /// 是否启用材质内容去重:默认开启,可通过 TBCXDedupMaterials 参数关闭
        /// </summary>
        /// <returns>true 表示启用</returns>
        bool    dedupMaterialsEnabled()
        {
            auto    value   =   param(TBCXDedupMaterials);
            if (std::holds_alternative<bool>(value))
                return  std::get<bool>(value);
            return  true;
        }
        /// <summary>
        /// 对读取结果做材质内容去重:必须在延迟引用回填完成后调用,
        /// 保证贴图来源都已就绪。网格去重在对象流解析阶段按内容指纹
        /// 直接复用已有实例,这里不再扫描节点树
        /// </summary>
        /// <param name="objects">读取得到的根对象列表</param>
        void    dedupObjects(const Objects& objects)
        {
            /// 材质内容去重:同参数、同贴图内容的材质共享实例
            if (!dedupMaterialsEnabled())
                return;
            Nodes   roots   =   rootNodes(objects);
            /// 没有节点根时无需去重(如仅读取播放器/材质)
            if (roots.empty())
                return;
            FEMaterialOptimizer::dedup(roots);
        }
        /// <summary>
        /// 在一个可定位的读取器上解析一个 fepj 数据块(磁盘文件流与内存缓冲共用)
        /// 要求读取器支持 seek:对象反序列化前需要回到块首
        /// </summary>
        /// <param name="reader">已定位到数据块起始位置的读取器</param>
        /// <param name="pCtx">反序列化上下文</param>
        /// <returns>该数据块中 FEEntryList 声明的入口对象列表</returns>
        Objects readReader(FEReader& reader,FESerializeCtx* pCtx)
        {
            Objects         results;
            Header          header(false);
            auto            res     =   header.read(reader);
            /// 头部长度和 magic 必须匹配,否则不进入对象流
            if (res < sizeof(FEFepjHeader::Header) || !header.isValid())
            {
                LOG_ERR("fepj: invalid header (read %llu of %zu bytes)",(uint64)res,sizeof(FEFepjHeader::Header));
                return  results;
            }
            /// 主版本不一致时无法保证布局兼容,直接拒绝
            if (((header._header._version >> 24) & 0xFF) != ((FEFepjHeader::Header()._version >> 24) & 0xFF))
            {
                LOG_ERR("fepj: unsupported version 0x%08X",header._header._version);
                return  results;
            }
            /// 用头部对象总数预分配对象表;计数异常(超过总字节数)时忽略,避免损坏文件触发超大分配
            const   uint64  totalObjects    =   header._header.totalObjects();
            if (pCtx->reserve && totalObjects > 0 && totalObjects < pCtx->allByte)
                pCtx->reserve(size_t(totalObjects));
            /// 入口对象列表按数据块独立收集,避免多块时重复返回
            Objects         entryList;
            pCtx->preCLSId          =   CLSId();
            pCtx->preCreator        =   {};
            pCtx->change            =   true;
            /// 还原类映射表与对象引用映射表,后续对象头与引用都按索引解析
            if (!pCtx->readTables(reader))
            {
                LOG_ERR("fepj: failed to read map tables");
                return  results;
            }
            /// 进度基准:文件头记录的对象总数,每完成约 1% 的对象上报一次
            const   uint64  progressStep    =   totalObjects > 100 ? totalObjects / 100 : 1;
            /// 以总长度为界而不是依赖 end():判断已读到末尾依赖读游标越过末尾,
            /// 不能作为循环条件
            uint64          objectCnt   =   0;
            while (reader.tell() < reader.length())
            {
                /// 任务取消:对象流立即中断,放弃剩余对象与结果
                if (isCanceled())
                {
                    LOG_INF("fepj: task canceled in object stream");
                    return  {};
                }
                const   uint64  pos     =   reader.tell();
                uint            nVer    =   0;
                Object          object  =   FEObjectHelper::readObject(_ctx,reader,nVer,*pCtx);
                if (object == nullptr)
                {
                    /// 读指针没有前进说明剩余字节不足以组成一个对象块,
                    /// 再 continue 会原地死循环
                    if (reader.tell() == pos)
                        break;
                    continue;
                }
                ++objectCnt;
                /// 进度按已处理对象数换算:每完成 progressStep 个对象上报一次,
                /// 避免逐对象回调拖慢解析
                if (totalObjects > 0 && (objectCnt % progressStep) == 0)
                    setProgress(real(double(objectCnt) / double(totalObjects)));
                /// 网格对象按内容指纹做对象级复用:命中已加载网格时改用已有实例,
                /// 但仍按本文件内的对象 id 登记,后续节点引用解析到共享实例
                const   OBJId   objectId =   object->objectId();
                if (object->cast<FEMesh>() != nullptr)
                {
                    /// 指纹随文件落盘时复用只需一次查表;旧文件无指纹不参与复用
                    if (meshDedupEnabled())
                        object  =   FEMesh::dedupDeserialize(*pCtx,object);
                }
                pCtx->query(objectId,object.get(),FESerializeCtx::O_Cache);
                /// 检测是不是FEEntryList
                /// 该对象定义了要返回哪些对象
                if (object->cast<FEEntryList>() != nullptr)
                {
                    entryList.push_back(object);
                }
            }
            setProgress(real(1));
            for (auto& var : entryList)
            {
                auto        pList   =   var->cast<FEEntryList>();
                if (pList == nullptr)
                    continue;
                Objects&    eList   =   pList->entryList();
                results.insert(results.end(),eList.begin(),eList.end());
            }
            return  results;
        }
    public:
    public:
        /// <summary>
        /// 获取组件支持的格式列表
        /// </summary>
        /// <returns>格式列表</returns>
        static  Formats formatList()
        {
            return  FEFepjFormat::formats(UUIDOF(FEFormatFepjReader));
        }
    };
}
