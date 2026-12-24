#pragma     once

#include    <type_traits>
#include    <functional>
#include    <unordered_set>
#include    <variant>
#include    <array>
#include    "FEDefine.h"
#include    "FEReference.hpp"
#include    "FEUuid.h"
#include    "FEFlags.hpp"
#include    "FEMath.hpp"
#include    "FEKeyValues.hpp"
#include    "FEChunkInf.hpp"
#include    "FESerializeCtx.h"
#include    "FEPropertyIndex.hpp"

namespace   FE
{
    class   FEWriter;
    class   FEReader;
    class   FEContext;
    class   FEAllocator;
    class   FEObject;

    using   Object          =   SharedPtr<FEObject>;
    using   CLSId           =   FEUuid;
    using   OBJId           =   FEUuid;
    using   FECreator       =   std::function<Object(FEContext&,const FEAllocator&)>;
    using   CLSVar          =   std::variant<std::monostate,bool,int16,uint16,int32,uint32,int64,uint64,float,float2,float3,float4,quatf,real,real2,real3,real4,quatr,String,Strings,Object,FEUuid>;
    using   CLSProp         =   FEKeyValues<String,CLSVar,std::unordered_map<String,CLSVar>>;
    using   AtomicInt64     =   std::atomic<int64>;

    /// <summary>
    /// 类属性容器: 保存类 ID 与该类的共享属性表(同类所有实例共享一份)
    /// </summary>
    struct  CLSProperty
    {
        /// <summary>
        /// 构造类属性容器
        /// </summary>
        /// <param name="id">类的唯一 ID</param>
        CLSProperty(const CLSId& id)
        {
            _id =   id;
        }
        /// <summary>
        /// 类ID
        /// </summary>
        /// <returns>类 ID 常量引用</returns>
        const   CLSId&      classId() const
        {
            return  _id;
        }
        inline  int64       count() const
        {
            return  _count.load(std::memory_order_relaxed);
        }   
        inline  void        inc(int64 n = 1)
        {
            _count.fetch_add(n,std::memory_order_relaxed);
        }
        inline  void        dec(int64 n = 1)
        {
            _count.fetch_sub(n,std::memory_order_relaxed);
        }
        /// <summary>
        /// 类属性
        /// </summary>
        /// <returns>类属性表引用</returns>
        inline  CLSProp&    property()
        {
            return  _property;
        }
    protected:
        /// <summary>
        /// 类 ID
        /// </summary>
        CLSId       _id;
        /// <summary>
        /// 记录实例化对象的数量, 由 FEObject 构造/析构时自动维护
        /// </summary>
        AtomicInt64 _count;
        /// <summary>
        /// 该类共享的属性表, 所有实例共用
        /// </summary>
        CLSProp     _property;
    };

    /// <summary>
    /// 向全局注册表登记类 ID 对应的构建器, 供反序列化时按类型创建对象
    /// </summary>
    /// <param name="id">类的唯一 ID</param>
    /// <param name="creator">该类的对象构建器</param>
    extern  FE_API  void    systemRegCreator(const FEUuid& id,const FECreator& creator);

    /// <summary>
    /// 类 ID 与类属性表的萃取模板: 默认实现返回零 ID 的空属性表,
    /// 由 DEFINE_CLASS_UUID 特化后返回真实 ID
    /// </summary>
    /// <typeparam name="CLASS">需要查询反射信息的类类型</typeparam>
    template<class CLASS>
    struct  UUIDTraits :public std::false_type
    {
        /// <summary>
        /// 获取类属性容器(未注册类型返回零 ID 的静态实例)
        /// </summary>
        /// <returns>类属性容器引用</returns>
        static CLSProperty&    property()
        {
            static  CLSProperty sData(FEUuid::zero());
            return  sData;
        }
    };

    #define UUIDOF(CLASS)       FE::UUIDTraits<CLASS>::property().classId()

    #define CLS_PROPERTY(CLASS) FE::UUIDTraits<CLASS>::property().property()


    #define DEFINE_CLASS_UUID(CLASS, uuid)                          \
    class   CLASS;                                                  \
    template <> struct UUIDTraits<CLASS> :public std::true_type    \
    {                                                               \
    public:                                                         \
        static  CLSProperty&    property()                          \
        {                                                           \
            static  CLSProperty sData(FEUuid::from(uuid));          \
            return  sData;                                          \
        }                                                           \
    }                                                               \

    /// <summary>
    /// 类实例计数守卫:构造/拷贝构造时给该类的全局属性计数器 +1,析构时 -1,
    /// 使"存活实例数"随对象创建销毁实时变化,取代各资源类在构造/析构里手写成对调用 inc/dec。
    /// 无成员、无虚函数,作为空基类使用不增加对象尺寸(EBO);
    /// 基类先于派生类构造、晚于派生类析构,派生类构造抛异常时计数也能自动回滚
    /// </summary>
    /// <typeparam name="CLASS">需要统计存活实例数的类类型</typeparam>
    template<class CLASS>
    struct  FECountGuard
    {
    protected:
        /// <summary>
        /// 构造:计入一个新的存活实例
        /// </summary>
        FECountGuard()
        {
            UUIDTraits<CLASS>::property().inc();
        }
        /// <summary>
        /// 拷贝构造:拷贝出的同样是新的存活实例
        /// </summary>
        /// <param name="other">源对象(本类无状态,不复制任何数据)</param>
        FECountGuard(const FECountGuard&)
        {
            UUIDTraits<CLASS>::property().inc();
        }
        /// <summary>
        /// 析构:存活实例 -1
        /// </summary>
        ~FECountGuard()
        {
            UUIDTraits<CLASS>::property().dec();
        }
    };

    ///
    /// 统一使用该宏定义,继承了FEObject 的类使用
    /// 不包含clone函数,如果有需要自定义实现clone函数的情况下
    /// 使用该宏定义
    ///
    #define IMPLEMENT_CLASS_REFLECT_MINI(class_name)                \
    public:                                                         \
        virtual const char*     className() const override          \
        {                                                           \
            return  #class_name;                                    \
        }                                                           \
        virtual const CLSId&    classId() const override            \
        {                                                           \
            return  UUIDOF(class_name);                             \
        }                                                           \
       virtual const CLSProp&  property() const  override           \
        {                                                           \
            return  CLS_PROPERTY(class_name);                       \
        }                                                           \
        virtual CLSProp&        property() override                 \
        {                                                           \
            return  CLS_PROPERTY(class_name);                       \
        }                                                           \


    ///
    /// 统一使用该宏定义,继承了FEObject 的类使用
    ///
    #define IMPLEMENT_CLASS_REFLECT(class_name)                     \
    public:                                                         \
        virtual const char*     className() const override          \
        {                                                           \
            return  #class_name;                                    \
        }                                                           \
        virtual const CLSId&    classId() const override            \
        {                                                           \
            return  UUIDOF(class_name);                             \
        }                                                           \
        virtual Object          clone() const  override             \
        {                                                           \
            return  new class_name(*this);                          \
        }                                                           \
        virtual const CLSProp&  property() const  override          \
        {                                                           \
            return  CLS_PROPERTY(class_name);                       \
        }                                                           \
        virtual CLSProp&        property() override                 \
        {                                                           \
            return  CLS_PROPERTY(class_name);                       \
        }                                                           \


    #define DEFINE_CLASS_CREATOR(class_name)                        \
        systemRegCreator( UUIDOF(class_name)                        \
                        ,[](FEContext&ctx,const FEAllocator&)   {   \
        return  new class_name(ctx);                                \
        })                                                          \

    #define USING_PLUGIN(name)                                      \
    extern          uint    loadPlugin_##name();                    \
    static const    uint    PLUGIN_##name   =  loadPlugin_##name()  \


    /// <summary>
    /// 对象状态标志位: 按位组合存放在 FEFlags 中, 子类可从 FLAG_LAST 继续扩展
    /// </summary>
    enum    ObjectFlag :uint32_t
    {
        /// <summary>
        /// 是否可见
        /// </summary>
        FLAG_VISIBLE        =   (1<<0),
        /// <summary>
        /// 是否可用，处于活动状态
        /// </summary>
        FLAG_ENABLED        =   ((FLAG_VISIBLE)      <<1),
        /// <summary>
        /// 是否被选中
        /// </summary>
        FLAG_SELECTED       =   ((FLAG_ENABLED)      <<1),
        /// <summary>
        /// 是否支持序列化
        /// </summary>
        FLAG_SERIALIZABLE   =   ((FLAG_SELECTED)     <<1),
        /// <summary>
        /// 状态
        /// </summary>
        FLAG_EXPANDED       =   ((FLAG_SERIALIZABLE) <<1),
        /// 是否支持是否可以被拾取
        /// </summary>
        FLAG_PICKABLE       =   ((FLAG_EXPANDED)     <<1),
        /// <summary>
        /// 是否需要更新
        /// </summary>
        FLAG_NEEDS_UPDATE   =   ((FLAG_PICKABLE)     <<1),
        /// <summary>
        /// <summary>
        /// 必须在最后，其他的子定义会从该值开始
        /// </summary>
        FLAG_LAST           =   (FLAG_NEEDS_UPDATE   <<1)
    };

    using   Flags       =   FEFlags<ObjectFlag,uint32_t>;

    DEFINE_CLASS_UUID(FEObject,"{00000000-1111-2222-3333-0123456789AB}");
    /// <summary>
    /// 引擎对象基类: 统一提供对象 ID、状态标志、类 ID/类名反射、克隆、
    /// 序列化/反序列化与子对象遍历接口, 所有可序列化对象均由此继承
    /// </summary>
    class   FE_API  FEObject :public FEReference<Flags>
    {
    public:
        using   Object      =   SharedPtr<FEObject>;
        using   Objects     =   std::vector<Object>;
        using   ObjectUSet  =   std::unordered_set<Object>;
    public:
        /// <summary>
        /// 构造对象
        /// </summary>
        /// <param name="ctx">所属应用上下文</param>
        /// <param name="genId">true 时生成新的唯一对象 ID, false 时留空由外部赋值</param>
        FEObject(FEContext& ctx,bool genId = true);
        /// <summary>
        /// 拷贝构造, 复制状态标志并生成新的对象 ID
        /// </summary>
        /// <param name="other">被拷贝的对象</param>
        FEObject(const FEObject& other);
        /// <summary>
        /// 析构对象
        /// </summary>
        virtual ~FEObject()   =   default;
    public:
        /// <summary>
        /// 类Id
        /// </summary>
        /// <returns>类 ID 常量引用</returns>
        virtual const CLSId&    classId() const;
        /// <summary>
        /// 类名
        /// </summary>
        /// <returns>类名字符串, 由反射宏生成</returns>
        virtual const char*     className() const;
        /// <summary>
        /// 函数返回不是对象的属性，是该类的属性，全局静态变量，所有实例共享一份数据
        /// 典型业务应用场景:类别名，类的图标...
        /// 这里之所以不是静态函数，目的是方便使用，使用者不关注对象类型
        /// </summary>
        /// <returns>该类共享的属性表常量引用</returns>
        virtual const CLSProp&  property() const;
        /// <summary>
        /// 获取该类的属性表(可修改), 同样是全局静态数据, 所有实例共享
        /// </summary>
        /// <returns>类属性表引用</returns>
        virtual CLSProp&        property();
        /// <summary>
        /// 克隆对象, 由 IMPLEMENT_CLASS_REFLECT 生成的拷贝构造实现
        /// </summary>
        /// <returns>克隆出的新对象</returns>
        virtual Object          clone() const;
        /// <summary>
        /// 获取所属应用上下文
        /// </summary>
        /// <returns>应用上下文引用</returns>
        inline  FEContext&      ctx()       {   return  _ctx;   }
        /// <summary>
        /// 获取所属应用上下文(只读)
        /// </summary>
        /// <returns>应用上下文常量引用</returns>
        const   FEContext&      ctx() const {   return  _ctx;   }
        /// <summary>
        /// 是否支持序列化
        /// </summary>
        /// <returns>true 表示设置了 FLAG_SERIALIZABLE, 参与序列化</returns>
        inline  bool        supportSerial() const
        {
            return  flags().hasFlag(FLAG_SERIALIZABLE);
        }
        /// <summary>
        /// 对象Id
        /// </summary>
        /// <returns>对象唯一 ID 常量引用</returns>
        const   OBJId&      objectId()  const
        {
            return  _id;
        }
        /// <summary>
        /// 设置对象Id
        /// </summary>
        /// <param name="id">新的对象唯一 ID</param>
        inline  void        setObjectId(const OBJId& id)
        {
            _id =   id;
        }
        /// <summary>
        /// 标记,对象的状态标志(只读),
        /// </summary>
        /// <returns>对象状态标志常量引用</returns>
        const   Flags&      flags()  const
        {
            return  _flags;
        }
        /// <summary>
        /// 标记,对象的状态标志(读写)
        /// </summary>
        /// <returns>对象状态标志引用, 可直接修改</returns>
        inline  Flags&      flags()
        {
            return  _flags;
        }
        /// <summary>
        /// 以指定标志类型只读访问对象标志位
        /// </summary>
        /// <typeparam name="TFlag">目标标志位类型(如子类扩展的 enum)</typeparam>
        /// <returns>目标类型的标志常量引用</returns>
        template<typename TFlag>
        const  TFlag&       flagsAs() const
        {
            return  (TFlag&)_flags;
        }
        /// <summary>
        /// 以指定标志类型读写对象标志位
        /// </summary>
        /// <typeparam name="TFlag">目标标志位类型(如子类扩展的 enum)</typeparam>
        /// <returns>目标类型的标志引用</returns>
        template<typename TFlag>
        inline  TFlag&      flagsAs()
        {
            return  (TFlag&)_flags;
        }
        /// <summary>
        /// 直接转换，有风险，在确定的情况下使用，性能更好
        /// </summary>
        /// <typeparam name="TAsTo">目标指针类型</typeparam>
        /// <returns>指向自身的 TAsTo 指针</returns>
        template<typename TAsTo>
        inline  TAsTo*      as()
        {
            return  (TAsTo*)(this);
        }
        /// <summary>
        /// 直接转换(只读), 与 as() 相同, 不做运行时检查
        /// </summary>
        /// <typeparam name="TAsTo">目标指针类型</typeparam>
        /// <returns>指向自身的 TAsTo 常量指针</returns>
        template<typename TAsTo>
        const   TAsTo*      as() const
        {
            return  (const TAsTo*)(this);
        }
        /// <summary>
        /// 动态类型转换
        /// </summary>
        /// <typeparam name="TCastTo">目标指针类型</typeparam>
        /// <returns>转换成功返回目标指针, 失败返回 nullptr</returns>
        template<typename TCastTo>
        inline  TCastTo*    cast()
        {
            return  dynamic_cast<TCastTo*>(this);
        }
        /// <summary>
        /// 动态类型转换(只读)
        /// </summary>
        /// <typeparam name="TCastTo">目标指针类型</typeparam>
        /// <returns>转换成功返回目标常量指针, 失败返回 nullptr</returns>
        template<typename TCastTo>
        const   TCastTo*    cast() const
        {
            return  dynamic_cast<const TCastTo*>(this);
        }
        /// <summary>
        /// 写入,返回写入的字节数
        /// 基类中实现数据头的写入，以及自身的数据写入
        /// 典型用例:
        ///         1.子类重写，实现对数据的读取控制
        ///         2.子类重写serializeTraits,只关注自己需要写入的数据，无需关注其他
        /// </summary>
        /// <param name="writer">数据写入器</param>
        /// <param name="version">版本号(可被序列化流程更新)</param>
        /// <param name="ctx">序列化上下文</param>
        /// <returns>写入的字节数</returns>
        virtual uint64      serialize(FEWriter& writer,uint& version,FESerializeCtx& ctx) const;
        /// <summary>
        /// 子类实现
        /// </summary>
        /// <param name="writer">数据写入器</param>
        /// <param name="chunk">数据头，子类可根据情况修改(flags字段)，实现一些优化处理</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        /// <returns>无</returns>
        virtual void        serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const;
        /// <summary>
        /// 读取,返回读取的字节数
        /// </summary>
        /// <param name="reader">数据读取器</param>
        /// <param name="version">版本号(可被反序列化流程更新)</param>
        /// <param name="ctx">序列化上下文</param>
        /// <returns>读取的字节数</returns>
        virtual uint64      deserialize(FEReader& reader,uint& version,FESerializeCtx& ctx);
        /// <summary>
        /// 子类实现,只关注自己需要读取的数据
        /// </summary>
        /// <param name="reader">数据读取器</param>
        /// <param name="chunk">数据头，子类可根据chunk._flags字段控制读取</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        /// <returns>无</returns>
        virtual void        deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx);
        /// <summary>
        /// 根据接口名获取接口指针, 用于跨模块访问可选能力
        /// </summary>
        /// <param name="name">接口名称</param>
        /// <returns>接口指针, 不支持时返回 nullptr</returns>
        virtual void*       queryInterface(const char* name);
        /// <summary>
        /// 对象的初始化版本,子类可以升级重写,但不能低于初始化版本
        /// </summary>
        /// <returns>对象当前的数据版本号</returns>
        virtual uint        version() const;
        /// <summary>
        /// 获取依赖的对象,子类实现
        /// </summary>
        /// <param name="uSet">依赖对象输出集合</param>
        /// <returns>返回依赖的对象个数</returns>
        virtual size_t      queryDepends(ObjectUSet& uSet) const;
        /// <summary>
        /// 动画系统独有接口
        /// 通用设置对象属性接口，子类实现
        /// </summary>
        virtual void        beginSetProp()
        {}
        /// <summary>
        /// 动画系统独有接口
        /// 设置属性
        /// </summary>
        /// <param name="prop">属性索引(别名)</param>
        /// <param name="value">属性值</param>
        /// <returns>true,表示修改成功,否则没有修改</returns>
        virtual bool        setProperty(int prop,const KFValue& value)
        {
            UNUSED(prop,value);
            return  false;
        }
        /// <summary>
        /// 获取属性函数
        /// </summary>
        /// <param name="">属性索引(别名)</param>
        /// <returns>属性值, 无该属性时返回空 variant</returns>
        virtual KFValue     getProperty(int) const
        {
            return  {};
        }
        /// <summary>
        /// 对象是否支持绕轴心回放:位置与旋转同时被批量写入后,
        /// 由驱动方按轴心重建位置(圆弧)而不是按位置插值(弦线)
        /// 默认不支持,具备轴心语义的对象(如 FENode)实现
        /// </summary>
        /// <returns>true 表示支持按轴心回放, 默认 false</returns>
        virtual bool        hasRotationPivot() const
        {
            return  false;
        }
        /// <summary>
        /// 动画系统独有接口
        /// @ref setProperty 返回结果作为输入参数，用来决定是否需要更新操作
        /// </summary>
        /// <param name="tm">当前时间(秒)</param>
        /// <param name="bModify">setProperty 的结果, 表示本轮是否有属性被修改</param>
        virtual void        endSetProp(const real& tm,bool bModify)
        {
            UNUSED(tm,bModify);
        }

        class   FETrvsCtx;
        /// <summary>
        /// 第一个参数:  被访问对象
        /// 第二个参数:  父对象(只是组织关系,有可能不是真实的父子关系,外部用来记录访问树的层级(路径栈)
        /// 第三个参数:  FETrvsCtx,对(ObjectVisitor)包装.
        ///              做解耦使用,避免无限制深度递归,用作外部控制递归访问使用
        /// 第四个参数:  栈的深度
        /// </summary>
        using   ObjectVisitor   =   std::function<bool(const FEObject&, const FEObject&, const FETrvsCtx&,uint stackDepth)>;
        /// <summary>
        /// 遍历上下文: 对访问器回调的轻量包装, 供遍历过程中传递控制信息
        /// </summary>
        class   FETrvsCtx
        {
        public:
            /// <summary>
            /// 遍历回调引用
            /// </summary>
            const ObjectVisitor&    callback;
        public:
            /// <summary>
            /// 构造遍历上下文
            /// </summary>
            /// <param name="fun">遍历访问器</param>
            FETrvsCtx(const ObjectVisitor& fun)
                :callback(fun)
            {}
        };
        /// <summary>
        /// 返回子对象个数，用于树形访问遍历使用
        /// 配合traverseObject使用
        /// </summary>
        /// <returns>子对象个数, 基类默认 0</returns>
        virtual size_t  objectCount() const
        {
            return  0;
        }
        /// <summary>
        /// 遍历子对象,如果遍历中断，返回false,否则返回true
        /// 隐藏内部细节：调用者不需要知道 Object 是如何存储的(是 std::vector、std::list，还是复杂的平衡树)。
        /// 可以在不改变外部调用的情况下，随时更换底层的存储结构。
        /// 控制访问权限：通过传递一个 const 引用或特定的 Object 副本，你可以严格控制外部代码对内部数据的修改权限。
        /// 提前退出：std::function 的返回值允许回调函数控制遍历过程。
        /// 返回 true：继续下一个。
        /// 返回 false：立即停止遍历(类似于 break)
        /// 最佳实践参考
        /// FETrvsCtx ctx(fun);
        /// ++depth;
        /// if (_object)
        /// {
        ///     if(!fun(*_object,*this,ctx,depth))
        ///         return  false;
        ///     if(recur && _object->objectCount()!= 0)
        ///         _object->traverseObject(fun,recur,depth);
        /// }
        /// </summary>
        /// <param name="">访问器, 返回 false 可中断遍历</param>
        /// <param name="depth">当前遍历深度(根为 0)</param>
        /// <param name="recur">是否递归遍历子对象</param>
        /// <returns>true 表示遍历完成, false 表示被访问器中断</returns>
        virtual bool    traverseObject(const ObjectVisitor&,uint depth = 0,bool recur = false) const
        {
            UNUSED(depth,recur);
            return  false;
        }
    protected:
        /// <summary>
        /// 所属应用上下文
        /// </summary>
        FEContext&  _ctx;
        /// <summary>
        /// 对象的Id 惟一
        /// </summary>
        FEUuid      _id;
    };

    using   Object      =   SharedPtr<FEObject>;
    using   Objects     =   std::vector<Object>;
    using   ObjectMap   =   std::map<OBJId,Object>;
    using   ObjectUMap  =   std::unordered_map<OBJId,Object>;
    using   ObjectSet   =   std::set<Object>;
    using   ObjectUSet  =   std::unordered_set<Object>;
}

namespace   std
{
    /// <summary>
    /// Object 智能指针的哈希函数, 按裸指针地址计算, 供 unordered 容器使用
    /// </summary>
    template<>
    class   hash<FE::Object>
    {
    public:
        /// <summary>
        /// 计算 Object 的哈希值
        /// </summary>
        /// <param name="key">待哈希的对象指针</param>
        /// <returns>指针地址的哈希值</returns>
        inline  size_t operator()(const FE::Object& key) const noexcept
        {
            std::hash<void*>    data;
            return  data((void*)key.get());
        }
    };

    /// <summary>
    /// FEObject 裸指针的哈希函数, 按指针地址计算, 供 unordered 容器使用
    /// </summary>
    template<>
    class   hash<FE::FEObject*>
    {
    public:
        /// <summary>
        /// 计算 FEObject 指针的哈希值
        /// </summary>
        /// <param name="key">待哈希的对象裸指针</param>
        /// <returns>指针地址的哈希值</returns>
        inline  size_t operator()(const FE::FEObject* key) const noexcept
        {
            std::hash<void*>    data;
            return  data((void*)key);
        }
    };
}