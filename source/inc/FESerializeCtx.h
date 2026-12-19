#pragma     once

#include    <type_traits>
#include    <functional>
#include    <algorithm>
#include    <unordered_set>
#include    <variant>
#include    <array>
#include    <vector>
#include    "FEDefine.h"
#include    "FEUuid.h"


namespace   FE
{
    class   FEObject;
    using   Object          =   SharedPtr<FEObject>;
    class   FEAllocator;
    class   FEContext;
    using   FECreator       =   std::function<Object(FEContext&,const FEAllocator&)>;
    using   HTag            =   void*;
    /// <summary>
    /// 纹理实例缓存基类:按来源对象与采样参数复用同一次读取中已创建的纹理。
    /// 具体键与存储由材质反序列化实现,避免公共头文件依赖图形类型
    /// </summary>
    struct  DeserializeTextureCache : public FEReference<uint32>
    {
        virtual ~DeserializeTextureCache()  =   default;
    };
    /// <summary>
    /// 纹理实例缓存指针别名
    /// </summary>
    using   TexCache    =   SharedPtr<DeserializeTextureCache>;

    /// <summary>
    /// 网格实例缓存基类:按内容指纹复用同一次读取中已解析的网格。
    /// 具体键与存储由网格反序列化实现,避免公共头文件依赖网格类型
    /// </summary>
    struct  DeserializeMeshCache : public FEReference<uint32>
    {
        virtual ~DeserializeMeshCache()  =   default;
    };
    /// <summary>
    /// 网格实例缓存指针别名
    /// </summary>
    using   MeshCache   =   SharedPtr<DeserializeMeshCache>;

    /// <summary>
    /// 反序列化上下文:保存进度统计、类创建器缓存与对象查询回调,
    /// 供读取器解析对象引用、登记延迟引用和统计加载进度
    /// </summary>
    struct  FESerializeCtx
    {
        /// <summary>
        /// 查询模式:决定 query 回调按 id 返回什么结果
        /// </summary>
        enum    Option: uint32_t
        {
            /// <summary>
            /// 按 id 查询已有对象,返回对象指针及其索引
            /// </summary>
            O_Query,
            /// <summary>
            /// 按 id 查询对象在对象表中的类索引,找不到时返回空结果
            /// </summary>
            O_QueryClassIndex,
            /// <summary>
            /// 把对象登记进上下文缓存,返回对象自身及其索引
            /// </summary>
            O_Cache,
            /// <summary>
            /// 获取进度对象(FEProgress)
            /// </summary>
            O_Progress,
            /// <summary>
            /// 按当前读取进度更新进度对象
            /// </summary>
            O_UpdateProgress,
        };
    public:
        using   QResult             =   std::pair<FEObject*,uint32_t>;
        /// <summary>
        /// 1. option == O_Query,           则使用id,查询,如果查询到了，返回对象以及对象索引
        /// 2. option == O_QueryClassIndex, 则使用id,查询,如果查询到了，返回索引,<0,没有找到,对象 == nullptr;
        /// 3. option == O_Cache,           则使用id,object 会被cache到上下文，返回值是对象自身以及索引
        /// 4. option == O_Progress,        返回object,是FEProgress对象
        /// 5. option == O_UpdateProgress,  更新进度
        /// </summary>
        using   QueryObject         =   std::function<QResult(const FEUuid& id,FEObject* object,Option option)>;

        /// <summary>
        /// 延迟引用回填函数:返回 true 表示已成功绑定,该登记从队列移除;
        /// 返回 false(目标类型不符等)则保留,最终计入 pendingCount()
        /// </summary>
        using   RefBinder           =   std::function<bool(Object object)>;
        /// <summary>
        /// 容量提示回调:预先告知即将读取的对象数量
        /// </summary>
        using   ReserveHint         =   std::function<void(size_t)>;
        /// <summary>
        /// 回填完成通知回调:所有延迟引用处理完后执行
        /// </summary>
        using   ResolveNotify       =   std::function<void()>;
        /// <summary>
        /// 待回填引用:记录目标对象 id 与绑定回调
        /// </summary>
        struct  PendingRef
        {
            /// <summary>
            /// 目标对象的唯一 id
            /// </summary>
            FEUuid      _id;
            /// <summary>
            /// 对象可用时执行的绑定回调,返回 false 表示类型不符需继续等待
            /// </summary>
            RefBinder   _binder;
        };
        using   PendingRefs         =   std::vector<PendingRef>;
        using   ResolveNotifies     =   std::vector<ResolveNotify>;
        /// <summary>
        /// 加载数据总大小
        /// </summary>
        uint64      allByte         =   0;
        /// <summary>
        /// 已经处理的大小
        /// </summary>
        uint64      doByte          =   0;
        /// <summary>
        /// 加载数据是否有改动
        /// </summary>
        bool        change          =   false;
        /// <summary>
        /// 缓存上一次读取classId
        /// </summary>
        FEUuid      preCLSId;
        /// <summary>
        /// 上一次的创建器,如果读取到clsId == preCLSId preCreator 可以直接使用，避免重复查询
        /// </summary>
        FECreator   preCreator;
        /// <summary>
        /// 本次读取共享的纹理实例表,为空时由贴图槽位读取按需创建。
        /// 生命周期跟随上下文,同一批对象读取中相同来源与采样参数的纹理只创建一次
        /// </summary>
        TexCache    _textureCache;
        /// <summary>
        /// 本次读取共享的网格实例表:键为内容指纹,
        /// 同一批对象读取中相同内容的网格只创建一次
        /// </summary>
        MeshCache   _meshCache;
        /// <summary>
        /// 预分配对象表容量(容量提示,可选)
        /// </summary>
        ReserveHint reserve;
        /// <summary>
        /// 上下文查询函数
        /// </summary>
        QueryObject query   =   [](const FEUuid& id,FEObject* object,Option option)->QResult
        {
            UNUSED(id);
            UNUSED(object);
            UNUSED(option);
            return  {};
        };
        /// <summary>
        /// 用来标记当前读取器的类型,文本格式输出键名与类型,二进制写入器忽略
        /// </summary>
        HTag        _hTag   =   nullptr;
        
        /// <summary>
        /// 清空纹理实例表:纹理对象由材质持有,这里只释放缓存索引。
        /// 在资源加载流程结束时调用,避免缓存跨流程存活
        /// </summary>
        inline  void    clearTextureCache()
        {
            _textureCache   =   nullptr;
        }
        /// <summary>
        /// 清空网格实例表:网格对象由节点持有,这里只释放缓存索引。
        /// 在资源加载流程结束时调用,避免缓存跨流程存活
        /// </summary>
        inline  void    clearMeshCache()
        {
            _meshCache  =   nullptr;
        }
    public:
        /// <summary>
        /// 映射表未命中时的索引值
        /// </summary>
        static  constexpr   uint32  InvalidIndex    =   0xFFFFFFFF;
        /// <summary>
        /// 由索引值决定存储标识:0 完整 UUID,1 uint8 索引,2 uint16 索引,3 uint32 索引
        /// </summary>
        /// <param name="index">映射表索引</param>
        /// <returns>存储标识</returns>
        inline  static  uint8   codeOfIndex(uint32 index)
        {
            if (index == InvalidIndex)  return  0;
            if (index < 0x100)          return  1;
            if (index < 0x10000)        return  2;
            return  3;
        }
        /// <summary>
        /// 按存储标识把索引值写入流:每个分支都带上 Tag, 文本格式据此输出键名与类型,
        /// 二进制写入器忽略 Tag(与不传 Tag 行为一致)
        /// </summary>
        /// <typeparam name="TWriter">写入器类型</typeparam>
        /// <param name="writer">写入器</param>
        /// <param name="code">存储标识</param>
        /// <param name="index">映射表索引</param>
        /// <param name="name">标签名, 文本格式的键名; 空串表示不写入文本格式</param>
        /// <returns>写入的字节数</returns>
        template<class TWriter>
        inline  static  size_t  writeIndex(TWriter& writer,uint8 code,uint32 index,const char* name = "")
        {
            switch(code)
            {
            case 1:
                {
                    const   uint8   value   =   uint8(index);
                    return  size_t(writer.write(value,typename TWriter::Tag{nullptr,name,"uint8",TWriter::Tag::DD_ATTR}));
                }
            case 2:
                {
                    const   uint16  value   =   uint16(index);
                    return  size_t(writer.write(value,typename TWriter::Tag{nullptr,name,"uint16",TWriter::Tag::DD_ATTR}));
                }
            case 3:
                {
                    const   uint32  value   =   index;
                    return  size_t(writer.write(value,typename TWriter::Tag{nullptr,name,"uint32",TWriter::Tag::DD_ATTR}));
                }
            }
            return  0;
        }
        /// <summary>
        /// 按存储标识从流中读取索引值
        /// </summary>
        /// <typeparam name="TReader">读取器类型</typeparam>
        /// <param name="reader">读取器</param>
        /// <param name="code">存储标识</param>
        /// <returns>读取到的索引值,标识非法时返回 InvalidIndex</returns>
        template<class TReader>
        inline  static  uint32  readIndex(TReader& reader,uint8 code)
        {
            switch(code)
            {
            case 1:
                {
                    uint8   value   =   0;
                    reader.read(value);
                    return  value;
                }
            case 2:
                {
                    uint16  value   =   0;
                    reader.read(value);
                    return  value;
                }
            case 3:
                {
                    uint32  value   =   0;
                    reader.read(value);
                    return  value;
                }
            }
            return  InvalidIndex;
        }
        /// <summary>
        /// 设置类映射表:写入前按类 id 升序排序,下标即索引
        /// </summary>
        /// <param name="list">类 id 列表</param>
        inline  void    setClassTable(Uuids list)
        {
            std::sort(list.begin(),list.end());
            _classTable =   std::move(list);
        }
        /// <summary>
        /// 设置对象引用映射表:写入前按对象 id 升序排序,下标即索引
        /// </summary>
        /// <param name="list">对象 id 列表</param>
        inline  void    setObjectTable(Uuids list)
        {
            std::sort(list.begin(),list.end());
            _objectTable    =   std::move(list);
        }
        /// <summary>
        /// 清空两张映射表
        /// </summary>
        inline  void    clearTables()
        {
            _classTable.clear();
            _objectTable.clear();
        }
        /// <summary>
        /// 查询类 id 对应的映射表索引
        /// </summary>
        /// <param name="id">类 id</param>
        /// <returns>映射表索引,未登记返回 InvalidIndex</returns>
        inline  uint32  classIndex(const FEUuid& id) const
        {
            return  lookup(_classTable,id);
        }
        /// <summary>
        /// 由映射表索引还原类 id
        /// </summary>
        /// <param name="index">映射表索引</param>
        /// <returns>对应的类 id,越界返回全零</returns>
        const   FEUuid& classIdOf(uint32 index) const
        {
            return  at(_classTable,index);
        }
        /// <summary>
        /// 查询对象 id 对应的映射表索引
        /// </summary>
        /// <param name="id">对象 id</param>
        /// <returns>映射表索引,未登记返回 InvalidIndex</returns>
        inline  uint32  objectIndex(const FEUuid& id) const
        {
            return  lookup(_objectTable,id);
        }
        /// <summary>
        /// 由映射表索引还原对象 id
        /// </summary>
        /// <param name="index">映射表索引</param>
        /// <returns>对应的对象 id,越界返回全零</returns>
        const   FEUuid& objectIdOf(uint32 index) const
        {
            return  at(_objectTable,index);
        }
        /// <summary>
        /// 把两张映射表写入流:先写数量,再逐条写 UUID
        /// </summary>
        /// <typeparam name="TWriter">写入器类型</typeparam>
        /// <param name="writer">写入器</param>
        /// <returns>写入的字节数</returns>
        template<class TWriter>
        inline  size_t  writeTables(TWriter& writer) const
        {
            size_t  nSize   =   0;
            const   uint32  nClass  =   uint32(_classTable.size());
            nSize   +=  size_t(writer.write(nClass));
            for (auto& var : _classTable)
                nSize   +=  size_t(writer.write(var));
            const   uint32  nObject =   uint32(_objectTable.size());
            nSize   +=  size_t(writer.write(nObject));
            for (auto& var : _objectTable)
                nSize   +=  size_t(writer.write(var));
            return  nSize;
        }
        /// <summary>
        /// 从流中读取两张映射表,数量异常(超出剩余字节)时失败并清空
        /// </summary>
        /// <typeparam name="TReader">读取器类型</typeparam>
        /// <param name="reader">读取器</param>
        /// <returns>true 表示两张表都读取成功</returns>
        template<class TReader>
        inline  bool    readTables(TReader& reader)
        {
            clearTables();
            if (!readList(reader,_classTable) || !readList(reader,_objectTable))
            {
                clearTables();
                return  false;
            }
            return  true;
        }
        /// <summary>
        /// 登记一个当前查不到目标的引用。反序列化是单遍顺序流,目标对象可能写在后面
        /// (如蒙皮关节节点在依赖数据之后),由读取器在所有对象读完、对象表完整后
        /// 调用 resolvePending() 统一回填
        /// </summary>
        /// <param name="id">目标对象的唯一 id</param>
        /// <param name="binder">对象可用时执行的绑定回调</param>
        inline  void    bindLater(const FEUuid& id,RefBinder binder)
        {
            if (id == FEUuid::zero() || !binder)
                return;
            _pendingRefs.push_back({id,std::move(binder)});
        }

        /// <summary>
        /// 还有多少引用未回填
        /// </summary>
        /// <returns>尚未回填的引用数量</returns>
        inline  size_t  pendingCount() const
        {
            return  _pendingRefs.size();
        }
        /// <summary>
        /// 登记一个在所有延迟引用回填完成后执行的回调。
        /// 用于列表类引用:需要等每个元素都尝试绑定后,再一次性提交容器
        /// </summary>
        /// <param name="notify">回填完成后执行的回调</param>
        inline  void    afterResolve(ResolveNotify notify)
        {
            if (notify)
                _resolveNotifies.push_back(std::move(notify));
        }
        /// <summary>
        /// 用当前对象表回填所有登记的引用,返回仍未解析的数量(0 表示全部成功)。
        /// final == true 时同时执行 afterResolve 登记的回调;
        /// 多文件分批读取时,只有最后一批应传 true
        /// </summary>
        /// <param name="final">true 时同时执行 afterResolve 登记的回调</param>
        /// <returns>仍未解析的引用数量,0 表示全部成功</returns>
        inline  size_t  resolvePending(bool final = true)
        {
            /// 先换出队列,避免回填过程中新增登记导致迭代器失效
            PendingRefs refs;
            refs.swap(_pendingRefs);
            for (auto& ref : refs)
            {
                Object  object  =   query(ref._id,nullptr,O_Query).first;
                if (object == nullptr || !ref._binder(object))
                    _pendingRefs.push_back(std::move(ref));
            }
            if (final)
            {
                ResolveNotifies notifies;
                notifies.swap(_resolveNotifies);
                for (auto& notify : notifies)
                    notify();
            }
            return  _pendingRefs.size();
        }
    protected:
        /// <summary>
        /// 在升序表中二分查询索引,未命中返回 InvalidIndex
        /// </summary>
        /// <param name="list">升序 id 列表</param>
        /// <param name="id">待查询的 id</param>
        /// <returns>映射表索引</returns>
        static  uint32  lookup(const Uuids& list,const FEUuid& id)
        {
            auto    itr =   std::lower_bound(list.begin(),list.end(),id);
            if (itr == list.end() || !(*itr == id))
                return  InvalidIndex;
            return  uint32(itr - list.begin());
        }
        /// <summary>
        /// 按下标取 id,越界返回全零
        /// </summary>
        /// <param name="list">顺序即索引的 id 列表</param>
        /// <param name="index">映射表索引</param>
        /// <returns>对应的 id</returns>
        static  const   FEUuid& at(const Uuids& list,uint32 index)
        {
            static  const   FEUuid  zero;
            return  index < uint32(list.size()) ? list[index] : zero;
        }
        /// <summary>
        /// 从流中读取一张 id 映射表。写入端(setClassTable/setObjectTable)已按 id
        /// 升序排好并在该顺序下分配索引,这里保持原序,不再重复排序
        /// </summary>
        /// <typeparam name="TReader">读取器类型</typeparam>
        /// <param name="reader">读取器</param>
        /// <param name="list">输出的 id 列表</param>
        /// <returns>true 表示读取成功</returns>
        template<class TReader>
        static  bool    readList(TReader& reader,Uuids& list)
        {
            uint32  nCount  =   0;
            reader.read(nCount);
            /// 数量异常(超出剩余字节)时放弃,避免损坏文件触发超大分配
            if (uint64(nCount) * sizeof(FEUuid) > reader.length() - reader.tell())
                return  false;
            list.resize(nCount);
            for (auto& var : list)
            {
                if (reader.read(var) != sizeof(FEUuid))
                    return  false;
            }
            return  true;
        }
    protected:
        /// <summary>
        /// 尚未回填的引用登记表,resolvePending 处理后仍失败者保留在此
        /// </summary>
        PendingRefs     _pendingRefs;
        /// <summary>
        /// 延迟引用全部回填完成后需要执行的通知回调表
        /// </summary>
        ResolveNotifies _resolveNotifies;
        /// <summary>
        /// 类映射表:按类 id 升序,下标为索引,值为类 id
        /// </summary>
        Uuids           _classTable;
        /// <summary>
        /// 对象引用映射表:按对象 id 升序,下标为索引,值为对象 id
        /// </summary>
        Uuids           _objectTable;
    };
}
