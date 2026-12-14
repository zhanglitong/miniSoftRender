#pragma     once
#include    "../../../FEStreamReader.hpp"
#include    "../../../FEDateTime.hpp"
#include    "../../../FEReaderHelper.hpp"
#include    "../../../FEEntryList.hpp"
#include    "../../../FEFileInfor.hpp"
#include    "../../../node/FENode.hpp"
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
            ObjectUMap      objectMap;
            Objects         result;
            FEReader*       pReader =   nullptr;
            uint64          offset  =   0;
            xsCtx.query     =   [&](const OBJId& id,FEObject* object,FESerializeCtx::Option option)->FESerializeCtx::QResult
            {
                switch(option)
                {
                case FESerializeCtx::O_Query:
                    {
                        auto    itr =   objectMap.find(id);
                        if (itr != objectMap.end())
                            return  {itr->second.get(),0};
                        else
                            return  {};
                    }
                    break;
                case FESerializeCtx::O_Cache:
                    objectMap[id]   =   object;
                    return  {object,0};
                case FESerializeCtx::O_Progress:
                    return  {(FEProgress*)this,0};
                case FESerializeCtx::O_UpdateProgress:
                    {
                        FEReader*   reader  =   object ? object->as<FEReader>() : nullptr;
                        if (reader != nullptr && xsCtx.change)
                        {
                            offset          +=  pReader ? pReader->length() : 0;
                            pReader         =   reader;
                            xsCtx.change    =   false;
                        }
                        if (reader)
                            xsCtx.doByte    =  offset   +   reader->tell();
                        auto    per     =   double(xsCtx.doByte)/(std::max)(1.0,double(xsCtx.allByte));
                        setProgress(per);
                    }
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
            setParam(TBCXSerialize,&xsCtx);
            for (auto& file : files)
            {
                /// 任务取消:立即停止,不再打开后续文件
                if (isCanceled())
                {
                    LOG_INF("fepj: task canceled, stop before %s",file.c_str());
                    break;
                }
                FEReaderFile    reader(_ctx,file.c_str());
                if (!reader.isValid())
                {
                    LOG_ERR("fepj: cannot open %s",file.c_str());
                    continue;
                }
                /// 直接在文件流上解析:不再把整个文件读进内存再解析
                auto    temp  =   readReader(reader,&xsCtx);
                if (isCanceled())
                    break;
                result.insert(result.end(),temp.begin(),temp.end());
            }
            /// 多文件时跨文件引用可能在读后面的文件时才齐,统一在全部读完后告警
            const   size_t  unresolved  =   xsCtx.resolvePending();
            if (unresolved > 0)
                LOG_WAR("fepj: %zu pending reference(s) unresolved",unresolved);
            /// 所有引用回填完成后再做网格/材质内容去重
            dedupObjects(result);
            /// 本次加载结束,释放纹理复用缓存(纹理实例本身由材质持有)
            xsCtx.clearTextureCache();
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
            ObjectUMap      objectMap;
            FEReader*       pReader =   nullptr;
            uint64          offset  =   0;
            for (auto var : buffers)
            {
                newCtx.allByte   +=  var->length();
            }
            /// 查询函数
            newCtx.query        =   [&](const OBJId& id,FEObject* object,FESerializeCtx::Option option)->FESerializeCtx::QResult
            {
                switch(option)
                {
                case FESerializeCtx::O_Query:
                    {
                        auto    itr =   objectMap.find(id);
                        if (itr != objectMap.end())
                            return  {itr->second.get(),0};
                        else
                            return  {};
                    }
                    break;
                case FESerializeCtx::O_Cache:
                    objectMap[id]   =   object;
                    return  {object,0};
                case FESerializeCtx::O_Progress:
                    return  {(FEProgress*)this,0};
                case FESerializeCtx::O_UpdateProgress:
                    {
                        FEReader*   reader  =   object ? object->as<FEReader>() : nullptr;
                        if (reader != nullptr && pCtx->change)
                        {
                            offset          +=  pReader ? pReader->length() : 0;
                            pReader         =   reader;
                            pCtx->change    =   false;
                        }
                        if (reader)
                            pCtx->doByte    =   offset   +   reader->tell();
                        auto    per     =   double(pCtx->doByte)/(std::max)(1.0,double(pCtx->allByte));
                        setProgress(per);
                    }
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
            auto        parCtx  =   param(TBCXSerialize);
            /// 如果已经设置，则使用设置的
            if (!std::holds_alternative<std::monostate>(parCtx))
            {
                pCtx    =   std::get<FESerializeCtx*>(parCtx);
            }
            Objects         results;
            for (auto var : buffers)
            {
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
                /// 网格/材质内容去重
                dedupObjects(results);
                /// 本次加载结束,释放纹理复用缓存(纹理实例本身由材质持有)
                pCtx->clearTextureCache();
            }
            return  results;
        }
    protected:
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
        /// 保证贴图来源都已就绪。网格内容去重不在此进行,重复网格由导出阶段的
        /// tool.optimize 合并,加载端不再重复扫描顶点数据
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
            /// 用头部计数预分配对象表;计数异常(超过总字节数)时忽略,避免损坏文件触发超大分配
            if (pCtx->reserve && header._header._objectCnt > 0 && header._header._objectCnt < pCtx->allByte)
                pCtx->reserve(size_t(header._header._objectCnt));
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
            /// 以总长度为界而不是依赖 end():文件流的 end() 依赖 feof,
            /// 只有读过末尾之后才为真,不能作为循环条件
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
                pCtx->query(object->objectId(),object.get(),FESerializeCtx::O_Cache);
                /// 检测是不是FEEntryList
                /// 该对象定义了要返回哪些对象
                if (object->cast<FEEntryList>() != nullptr)
                {
                    entryList.push_back(object);
                }
            }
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
        /// <summary>
        /// 进度通知
        /// </summary>
        /// <param name="val">进度值,范围 0~1</param>
        virtual void    onProgress(real val)
        {
            printf("progress:%lf\n", val * 100.0);
        }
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
