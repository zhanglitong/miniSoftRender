#pragma     once

#include    "FEObject.h"
#include    "FEKeyValues.hpp"
#include    "FEReaderHelper.hpp"
#include    "FEWriterHelper.hpp"
#include    "FEComponent.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEProperty,"{92364CA0-EC58-448E-9A16-534A5B2C181C}");

    /// <summary>
    /// 属性组件: 以键值表保存一组可序列化的属性值, 值可为多种类型,
    /// 修改时可通过回调通知外部
    /// </summary>
    class   FEProperty :public FEComponent
    {
    public:
        /// <summary>
        /// 属性值的类型，目前只有如下集中类型
        /// </summary>
        using   Value       =   std::variant<   std::monostate,int64,real
                                                ,String,Strings
                                                ,uint8s,reals
                                                ,Rgba8
                                                ,FEUuid>;
        /// <summary>
        /// 变更通知
        /// </summary>
        using   NChanged    =   std::function<void(const Value& old,const Value&)>;
        /// <summary>
        /// 属性值包装: 保存一个 Value 并在值变化时触发变更回调
        /// </summary>
        class   ValueObject
        {
        public:
            /// <summary>
            /// 构造空值(monostate, 视为无效)
            /// </summary>
            ValueObject()
            {}
            /// <summary>
            /// 拷贝构造
            /// </summary>
            /// <param name="value">初始值</param>
            ValueObject(const Value& value)
            {
                _value  =   value;
            }
            /// <summary>
            /// 移动构造
            /// </summary>
            /// <param name="value">初始值(右值)</param>
            ValueObject(Value&& value)
            {
                _value  =   std::move(value);
            }
            /// <summary>
            /// 获取值
            /// </summary>
            /// <returns>当前值常量引用</returns>
            const   Value&  value() const
            {
                return  _value;
            }
            /// <summary>
            /// 是否有效
            /// </summary>
            /// <returns>true 表示值不是 monostate(已赋过值)</returns>
            inline  bool    isValid() const
            {
                return  !std::holds_alternative<std::monostate>(_value);
            }
            /// <summary>
            /// 设置值
            /// </summary>
            /// <param name="value">新值</param>
            /// <returns>this, 支持链式调用</returns>
            inline   auto&  setValue(const Value& value)
            {
                if (_value != value)
                {
                    if(_notify) _notify(_value,value);
                    _value  =   value;
                }
                return  *this;
            }
        protected:
            /// <summary>
            /// 属性值
            /// </summary>
            Value       _value;
            /// <summary>
            /// 值变更回调, 可选
            /// </summary>
            NChanged    _notify;
        };
        /// <summary>
        /// 属性键值表类型: 名称到属性值的映射
        /// </summary>
        using   KeyValues   =   FEKeyValues<String,ValueObject>;
    public:
        IMPLEMENT_CLASS_REFLECT(FEProperty)
    public:
        /// <summary>
        /// 构造属性组件
        /// </summary>
        /// <param name="ctx">所属应用上下文</param>
        FEProperty(FEContext& ctx)
            :FEComponent(ctx)
        {
            /// 资源统计:属性组件存活数 +1(所有子类都走这里)
            _ctx.stats().addProperty();
        }
        /// <summary>
        /// 拷贝构造, 复制记录名/编码
        /// </summary>
        /// <param name="other">被拷贝的属性组件</param>
        FEProperty(const FEProperty& other)
            :FEComponent(other)
        {
            /// 资源统计:拷贝构造同样是新增存活对象
            _ctx.stats().addProperty();
            _code   =   other._code;
        }
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEProperty()
        {
            /// 资源统计:属性组件存活数 -1
            _ctx.stats().removeProperty();
        }
        /// <summary>
        /// 记录名/编码:外部数据(如 .ATT 属性文件)按该名称与节点关联,
        /// 普通属性对象可为空
        /// </summary>
        /// <returns>记录名/编码字符串</returns>
        inline  const   String& code() const
        {
            return  _code;
        }
        /// <summary>
        /// 设置记录名/编码
        /// </summary>
        /// <param name="code">新的记录名/编码</param>
        inline  void    setCode(const String& code)
        {
            _code   =   code;
        }
        /// <summary>
        /// 设置记录名/编码(移动)
        /// </summary>
        /// <param name="code">新的记录名/编码(右值)</param>
        inline  void    setCode(String&& code)
        {
            _code   =   std::move(code);
        }

        /// <summary>
        /// C++20 下 std::variant 构造函数更严格,需把 int 显式映射到 int64
        /// </summary>
        /// <typeparam name="T">输入值类型</typeparam>
        /// <param name="val">待转换的值</param>
        /// <returns>构造好的属性值(int 会被提升为 int64)</returns>
        template<typename T>
        static  Value       to_value(T&& val)
        {
            using   Decayed =   std::decay_t<T>;
            if constexpr (std::is_same_v<Decayed,int>)
                return  Value((int64)std::forward<T>(val));
            else
                return  Value(std::forward<T>(val));
        }
        /// <summary>
        /// 设置属性值(按名称); 已存在则更新并触发变更回调, 不存在则插入
        /// </summary>
        /// <typeparam name="TValue">属性值类型</typeparam>
        /// <param name="name">属性名</param>
        /// <param name="val">属性值</param>
        /// <returns>属性值对象引用</returns>
        template<typename TValue>
        inline  auto&       setValue(const String& name,const TValue& val)
        {
            static_assert(is_any_type<TValue,int,int64,real,String,Strings,uint8s,reals,Rgba8,FEUuid>);
            ValueObject*    pVal    =   _values.isExist(name);
            if (pVal != nullptr)
            {
                pVal->setValue(to_value(val));
                return  *pVal;
            }
            auto&       kvMap   =   _values.data();
            ValueObject vObject =   to_value(val);
            return  kvMap.insert({name,vObject}).first->second;
        }
        /// <summary>
        /// 设置属性值(按名称, 移动语义); 已存在则更新并触发变更回调, 不存在则插入
        /// </summary>
        /// <typeparam name="TValue">属性值类型</typeparam>
        /// <param name="name">属性名(右值)</param>
        /// <param name="val">属性值(右值)</param>
        /// <returns>属性值对象引用</returns>
        template<typename TValue>
        inline  auto&       setValue(String&& name,TValue&& val)
        {
            ValueObject*    pVal    =   _values.isExist(name);
            if (pVal != nullptr)
            {
                pVal->setValue(to_value(std::forward<TValue>(val)));
                return  *pVal;
            }
            auto&       kvMap   =   _values.data();
            ValueObject vObject =   to_value(std::forward<TValue>(val));
            return  kvMap.insert({std::move(name),std::move(vObject)}).first->second;
        }
        /// <summary>
        /// 获取全部属性键值表(只读)
        /// </summary>
        /// <returns>属性键值表常量引用</returns>
        const   KeyValues&  values() const
        {
            return  _values;
        }
        /// <summary>
        /// 获取全部属性键值表(可修改)
        /// </summary>
        /// <returns>属性键值表引用</returns>
        inline  KeyValues&  values()
        {
            return  _values;
        }
    protected:
        /// <summary>
        /// 子类实现
        /// </summary>
        /// <param name="writer">数据写入器</param>
        /// <param name="chk">数据块头, 此处不使用</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        /// <returns>无</returns>
        virtual void    serializeTraits(FEWriter& writer,FEChunkInf& chk ,uint version,FESerializeCtx& ctx) const override
        {
            UNUSED(chk);
            UNUSED(version);
            /// 记录名/编码写在值集合之前, 读取端按同一顺序取回
            writer.write(_code, FEWriter::Tag{ctx._hTag,"code","string",FEWriter::Tag::DD_ATTR});
            const   auto&   keyVals =   _values.data();
            const   uint    cnt     =   (uint)keyVals.size();
            writer.write(cnt, FEWriter::Tag{ctx._hTag,"count","uint32",FEWriter::Tag::DD_ATTR});
            for (auto& var : keyVals)
            {
                /// 每个键值对单独一个子节点: 文本格式下同名字段不会互相覆盖
                const   auto    hTag    =   writer.beginTag(FEWriter::Tag{ctx._hTag,"item","item",FEWriter::Tag::DD_ATTR});
                const   uint    index   =   (uint)var.second.value().index();
                writer.write(index,      FEWriter::Tag{hTag,"kind","uint32",FEWriter::Tag::DD_ATTR});
                writer.write(var.first,  FEWriter::Tag{hTag,"key", "string",FEWriter::Tag::DD_ATTR});
                switch(index)
                {
                case 1:     writer.write(std::get<int64>(var.second.value()),   FEWriter::Tag{hTag,"v","int64", FEWriter::Tag::DD_ATTR});
                    break;
                case 2:     writer.write(std::get<double>(var.second.value()),  FEWriter::Tag{hTag,"v","real",  FEWriter::Tag::DD_ATTR});
                    break;
                case 3:     writer.write(std::get<String>(var.second.value()),  FEWriter::Tag{hTag,"v","string",FEWriter::Tag::DD_ATTR});
                    break;
                case 4:     writeStrings(writer,std::get<Strings>(var.second.value()),hTag);
                    break;
                case 5:     writer.writeArray(std::get<uint8s>(var.second.value()),
                                              FEWriter::Tag{hTag,"v.count", "uint32",   FEWriter::Tag::DD_ATTR},
                                              FEWriter::Tag{hTag,"v",       "uint8s",   FEWriter::Tag::DD_ELEMENT});
                    break;
                case 6:     writer.writeArray(std::get<reals>(var.second.value()),
                                              FEWriter::Tag{hTag,"v.count", "uint32",   FEWriter::Tag::DD_ATTR},
                                              FEWriter::Tag{hTag,"v",       "reals",    FEWriter::Tag::DD_ELEMENT});
                    break;
                case 7:     writer.write(std::get<Rgba8>(var.second.value()),   FEWriter::Tag{hTag,"v","rgba8", FEWriter::Tag::DD_ATTR});
                    break;
                case 8:     writer.write(std::get<FEUuid>(var.second.value()),  FEWriter::Tag{hTag,"v","uuid",  FEWriter::Tag::DD_ATTR});
                    break;
                default:
                    break;
                }
                writer.endTag(hTag);
            }
        }
        /// <summary>
        /// 子类实现,只关注自己需要读取的数据
        /// </summary>
        /// <param name="reader">数据读取器</param>
        /// <param name="chk">数据块头, 此处不使用</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        /// <returns>无</returns>
        virtual void    deserializeTraits(FEReader& reader,const FEChunkInf& chk ,uint version,FESerializeCtx& ctx) override
        {
            UNUSED(chk);
            UNUSED(version);
            /// 与写入端对称: 记录名/编码在值集合之前
            reader.read(_code, FEWriter::Tag{ctx._hTag,"code","string",FEWriter::Tag::DD_ATTR});
            uint    cnt     =   0;
            reader.read(cnt, FEWriter::Tag{ctx._hTag,"count","uint32",FEWriter::Tag::DD_ATTR});
            for (uint i = 0 ;i < cnt; ++ i)
            {
                /// 与写入端对称: 每个键值对是一个独立子节点
                const   auto    hTag    =   reader.beginTag(FEWriter::Tag{ctx._hTag,"item","item",FEWriter::Tag::DD_ATTR});
                const   uint    index   =   reader.readValue<uint32>(FEWriter::Tag{hTag,"kind","uint32",FEWriter::Tag::DD_ATTR});
                String          key;
                reader.read(key, FEWriter::Tag{hTag,"key","string",FEWriter::Tag::DD_ATTR});
                ValueObject object;
                Value       value;
                switch(index)
                {
                case 1:     value   =   reader.readValue<int64>(FEWriter::Tag{hTag,"v","int64",FEWriter::Tag::DD_ATTR});
                    break;
                case 2:     value   =   reader.readValue<real>(FEWriter::Tag{hTag,"v","real",FEWriter::Tag::DD_ATTR});
                    break;
                case 3:
                    {
                        String  val;
                        reader.read(val,FEWriter::Tag{hTag,"v","string",FEWriter::Tag::DD_ATTR});
                        value   =   std::move(val);
                    }
                    break;
                case 4:
                    {
                        Strings vals;
                        readStrings(reader,vals,hTag);
                        value   =   std::move(vals);
                    }
                    break;
                case 5:
                    {
                        uint8s  vals;
                        reader.readArray(vals,
                                         FEWriter::Tag{hTag,"v.count","uint32",FEWriter::Tag::DD_ATTR},
                                         FEWriter::Tag{hTag,"v","uint8s",FEWriter::Tag::DD_ELEMENT});
                        value   =   std::move(vals);
                    }
                    break;
                case 6:
                    {
                        reals   vals;
                        reader.readArray(vals,
                                         FEWriter::Tag{hTag,"v.count","uint32",FEWriter::Tag::DD_ATTR},
                                         FEWriter::Tag{hTag,"v","reals",FEWriter::Tag::DD_ELEMENT});
                        value   =   std::move(vals);
                    }
                    break;
                case 7:     value   =   reader.readValue<Rgba8>(FEWriter::Tag{hTag,"v","rgba8",FEWriter::Tag::DD_ATTR});
                    break;
                case 8:     value   =   reader.readValue<FEUuid>(FEWriter::Tag{hTag,"v","uuid",FEWriter::Tag::DD_ATTR});
                    break;
                default:
                    break;
                }
                reader.endTag(hTag);
                object.setValue(value);
                _values.add(key,object);
            }
        }
        /// <summary>
        /// 写出字符串数组: 数量带 Tag, 每个元素单独一个子节点。
        /// 二进制布局与"数量 + 逐元素(长度前缀 + 内容)"完全一致
        /// </summary>
        /// <param name="writer">输出写入器</param>
        /// <param name="vals">字符串数组</param>
        /// <param name="handle">所属记录节点句柄</param>
        static  void    writeStrings(FEWriter& writer,const Strings& vals,FEWriter::HTag handle)
        {
            writer.write(uint32(vals.size()), FEWriter::Tag{handle,"v.count","uint32",FEWriter::Tag::DD_ATTR});
            for (auto& var : vals)
            {
                const   auto    hItem   =   writer.beginTag(FEWriter::Tag{handle,"str","str",FEWriter::Tag::DD_ATTR});
                writer.write(var,FEWriter::Tag{hItem,"v","string",FEWriter::Tag::DD_ATTR});
                writer.endTag(hItem);
            }
        }
        /// <summary>
        /// 读回字符串数组(与 writeStrings 对称)
        /// </summary>
        /// <param name="reader">输入读取器</param>
        /// <param name="vals">输出字符串数组</param>
        /// <param name="handle">所属记录节点句柄</param>
        static  void    readStrings(FEReader& reader,Strings& vals,FEWriter::HTag handle)
        {
            const   uint32  cnt =   reader.readValue<uint32>(FEWriter::Tag{handle,"v.count","uint32",FEWriter::Tag::DD_ATTR});
            vals.clear();
            vals.reserve(cnt);
            for (uint32 i = 0; i < cnt; ++i)
            {
                const   auto    hItem   =   reader.beginTag(FEWriter::Tag{handle,"str","str",FEWriter::Tag::DD_ATTR});
                String          val;
                reader.read(val,FEWriter::Tag{hItem,"v","string",FEWriter::Tag::DD_ATTR});
                reader.endTag(hItem);
                vals.push_back(std::move(val));
            }
        }
    protected:
        /// <summary>
        /// 属性键值表: 属性名到属性值的映射
        /// </summary>
        KeyValues   _values;
        /// <summary>
        /// 记录名/编码: 外部数据(如 .ATT 属性文件)按该名称与节点关联, 随属性集合一起序列化
        /// </summary>
        String      _code;
    };

    using   Property    =   SharedPtr<FEProperty>;
    using   Propertys   =   FEVector<Object>;

}

