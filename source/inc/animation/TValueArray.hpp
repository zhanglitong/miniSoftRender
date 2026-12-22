#pragma     once
#include    <type_traits>
#include    "../FEMath.hpp"
#include    "../FEObject.h"
#include    "../FEUserObject.hpp"
#include    "../FEWriterHelper.hpp"
#include    "../FEReaderHelper.hpp"

namespace   FE
{
    /// <summary>
    /// 插值用的单个关键帧(时间 + 值)
    /// </summary>
    struct  FrameValue
    {
        /// <summary>
        /// 关键帧时间
        /// </summary>
        real    _t  =   0;
        /// <summary>
        /// 关键帧值
        /// </summary>
        KFValue _v  =   {};
    };
    /// <summary>
    /// 关键帧列表
    /// </summary>
    using   FrameValues     =   std::vector<FrameValue>;
    /// <summary>
    /// 值数组元素的标量类型:标量元素取自身,glm 向量/四元数取 value_type,
    /// 用于把 real3/uint4 等元素按标量展平后写成可读文本
    /// </summary>
    template<class T,class = void>
    struct  TValueScalar
    {
        /// <summary>
        /// 标量类型(标量元素即自身)
        /// </summary>
        using   Type    =   T;
    };
    /// <summary>
    /// glm 向量/四元数特化:取 value_type 作为标量类型
    /// </summary>
    template<class T>
    struct  TValueScalar<T,std::void_t<typename T::value_type>>
    {
        /// <summary>
        /// 标量类型(向量/四元数的分量类型)
        /// </summary>
        using   Type    =   typename T::value_type;
    };
    /// <summary>
    /// 标量类型对应的文本编码名,与 FEXMLWriter/FEXMLReader 的
    /// reals/floats/uint8s/int32s/uint32s 分支一一对应
    /// </summary>
    /// <returns>文本写入器使用的类型标记</returns>
    template<class T>
    inline  const   char*   tvalueTypeName()
    {
        if constexpr (std::is_same_v<T,double>)      return  "reals";
        else if constexpr (std::is_same_v<T,float>)  return  "floats";
        else if constexpr (std::is_same_v<T,uint8>)  return  "uint8s";
        else if constexpr (std::is_same_v<T,int32>)  return  "int32s";
        else                                          return  "uint32s";
    }
    /// <summary>
    /// 封装数组对象
    /// </summary>
    /// <typeparam name="TValue"></typeparam>
    template<typename TValue>
    class  TValueArray
        :public FEObject
        ,public FEUserObject
    {
    public:
        /// <summary>
        /// 元素类型
        /// </summary>
        using   ValueType   =   TValue;
        /// <summary>
        /// 元素数组类型
        /// </summary>
        using   Values      =   std::vector<TValue>;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        TValueArray(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源值数组对象</param>
        TValueArray(const TValueArray & other)
            :FEObject(other)
        {
            _values     =   other._values;
        }
        /// <summary>
        /// 析构函数
        /// </summary>
        ~TValueArray()   =   default;

        /// <summary>
        /// 获取值数组
        /// </summary>
        /// <returns>值数组引用</returns>
        Values&         values()
        {
            return  _values;
        }
        /// <summary>
        /// 获取值数组(const)
        /// </summary>
        /// <returns>值数组常量引用</returns>
        const Values&   values() const
        {
            return  _values;
        }

        /// <summary>
        /// 子类实现
        /// </summary>
        /// <param name="writer">写入器</param>
        /// <param name="chunk">数据头，子类可根据情况修改(flags字段)，实现一些优化处理</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        virtual void        serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const override
        {
            UNUSED(chunk, version);
            /// 值数组按标量展开成可读文本(reals/floats/uint8s/int32s/uint32s):
            /// real3/uint4 等元素展平后由读者按字节长度还原个数, 二进制仍为"数量 + 原始字节"
            const   uint32  cnt         =   (uint32)_values.size();
            const   char*   valueType   =   tvalueTypeName<typename TValueScalar<TValue>::Type>();
            writer.write(cnt, FEWriter::Tag{ctx._hTag,"count","uint32",FEWriter::Tag::DD_ATTR});
            if (cnt > 0)
                writer.writeBuffer(_values.data(),sizeof(TValue) * cnt,FEWriter::Tag{ctx._hTag,"values",valueType,FEWriter::Tag::DD_ELEMENT});
        }
        /// <summary>
        /// 子类实现,只关注自己需要读取的数据
        /// </summary>
        /// <param name="reader">读取器</param>
        /// <param name="chunk">数据头，子类可根据chunk._flags字段控制读取</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        virtual void        deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx) override
        {
            UNUSED(chunk, version);
            auto    valueType   =   tvalueTypeName<typename TValueScalar<TValue>::Type>();
            uint32  cnt         =   0;
            reader.read(cnt, FEWriter::Tag{ctx._hTag,"count","uint32",FEWriter::Tag::DD_ATTR});
            _values.resize(cnt);
            if (cnt > 0)
                reader.readBuffer(_values.data(),sizeof(TValue) * cnt,FEWriter::Tag{ctx._hTag,"values",valueType,FEWriter::Tag::DD_ELEMENT});
        }
    protected:
        /// <summary>
        /// 值数组
        /// </summary>
        Values  _values;
    };

    /// <summary>
    /// 声明一个值数组对象,用于替代重复的 TValueArray 空壳子类
    /// </summary>
    /// <param name="ObjectClass">类名</param>
    /// <param name="AliasName">智能指针别名</param>
    /// <param name="ValueT">元素类型</param>
    /// <param name="uuid">类UUID,不要修改</param>
    #define FE_DEFINE_VALUE_ARRAY_OBJECT(ObjectClass, AliasName, ValueT, uuid) \
        DEFINE_CLASS_UUID(ObjectClass, uuid);                                  \
        class   FE_API  ObjectClass :public TValueArray<ValueT>                \
        {                                                                      \
            IMPLEMENT_CLASS_REFLECT(ObjectClass)                               \
        public:                                                                \
            ObjectClass(FEContext& ctx)                                        \
                :TValueArray(ctx)                                              \
            {}                                                                 \
            ObjectClass(const ObjectClass& other)                              \
                :TValueArray(other)                                            \
            {}                                                                 \
            ~ObjectClass()  =   default;                                       \
        };                                                                     \
        using   AliasName   =   SharedPtr<ObjectClass>
}
