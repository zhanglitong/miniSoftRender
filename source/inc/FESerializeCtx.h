#pragma     once

#include    <type_traits>
#include    <functional>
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
            O_Progress ,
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
        /// 清空纹理实例表:纹理对象由材质持有,这里只释放缓存索引。
        /// 在资源加载流程结束时调用,避免缓存跨流程存活
        /// </summary>
        inline  void    clearTextureCache()
        {
            _textureCache   =   nullptr;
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
        /// 尚未回填的引用登记表,resolvePending 处理后仍失败者保留在此
        /// </summary>
        PendingRefs     _pendingRefs;
        /// <summary>
        /// 延迟引用全部回填完成后需要执行的通知回调表
        /// </summary>
        ResolveNotifies _resolveNotifies;
    };
}



