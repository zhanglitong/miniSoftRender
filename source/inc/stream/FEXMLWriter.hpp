#pragma     once
#include    <sstream>
#include    <algorithm>
#include    "../FEChunkInf.hpp"
#include    "../FEObject.h"
#include    "../FEComponent.hpp"
#include    "../FEString.hpp"
#include    "../FEXML.hpp"
#include    "FEWriter.hpp"

namespace   FE
{
    /// <summary>
    /// XML 写入器, 承担两件事:
    ///   1. beginTag / endTag 负责对象节点边界: 每序列化一个对象建一个元素, 结束后弹栈;
    ///   2. writeBuffer 把带 Tag 的字段按 DD_ATTR / DD_ELEMENT / DD_CDATA 写入当前节点。
    /// 作为 FEWriter 的第三种输出介质, 与 FEMemoryWriter / FEChunkFileWriter 并列。
    /// serializeTraits 中未传 Tag 的调用(长度前缀/内部字节)会被自动跳过, 不影响 DOM 树。
    /// </summary>
    class   FEXMLWriter : public FEWriter
    {
    public:
        /// <summary>
        /// 构造 XML 写入器(使用外部文档)
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="doc">XML 文档对象(rapidxml::xml_document), 对象节点由 beginTag 创建</param>
        FEXMLWriter(FEContext& ctx,XMLDoc& doc)
            :FEWriter(ctx),_doc(doc),_pos(0)
        {}

        /// <summary>
        /// 构造 XML 写入器(自持文档): 标准接口用法, 不需要调用方准备 rapidxml 文档
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="encoding">XML 声明里的编码名, 默认 UTF-8</param>
        explicit FEXMLWriter(FEContext& ctx,const char* encoding = "UTF-8")
            :FEWriter(ctx),_doc(_ownedDoc),_pos(0)
        {
            if (encoding != nullptr)
                _encoding   =   encoding;
        }

        /// <summary>
        /// 析构:释放仍留在层级栈上的句柄(节点本身由文档池托管)
        /// </summary>
        virtual ~FEXMLWriter()
        {}

        /// <summary>
        /// 设置 XML 声明使用的编码名(只影响 str() 输出的声明文本)
        /// </summary>
        /// <param name="encoding">编码名, 如 UTF-8 / GBK / UTF-16</param>
        void    setEncoding(const char* encoding)
        {
            if (encoding != nullptr && *encoding != 0)
                _encoding   =   encoding;
        }

        /// <summary>
        /// 给当前元素设置属性(名称按 XML Name 规则校正, 值在渲染时统一转义);
        /// 同名属性原地改值, 不重复追加(重复同名属性不是合法 XML)
        /// </summary>
        /// <param name="name">属性名, 允许带命名空间前缀(如 xmlns:ns / ns:attr)</param>
        /// <param name="value">属性值</param>
        void    setAttribute(const char* name,const std::string& value)
        {
            if (_stack.empty() || name == nullptr || *name == 0)
                return;
            appendAttribute(_stack.back(),name,value);
        }
        /// <summary>
        /// 闭合当前元素(弹栈), 并把当前节点回退到外层元素
        /// </summary>
        void    endElement()
        {
            if (!_stack.empty())
                _stack.pop_back();
            _current    =   _stack.empty() ? nullptr : _stack.back();
        }

        /// <summary>
        /// 开始一个新节点: 以 Tag.tag 为元素名创建 DOM 节点,
        /// 挂到 Tag.handle 指定的父节点(为空时挂到当前节点, 栈空时挂到文档根)下并压栈
        /// </summary>
        /// <param name="tag">tag 为元素名(为空时使用 "object");
        /// handle 为父对象节点句柄, 来源为外层 beginTag 的返回值</param>
        /// <returns>新节点句柄, 传给配对的 endTag</returns>
        virtual HTag    beginTag(const Tag& tag = {}) override
        {
            const   std::string_view    name    =   tag.tag.empty() ? std::string_view("object") : tag.tag;
            char    nameBuf[kNameCapacity]      =   {};
            sanitizeInto(nameBuf,sizeof(nameBuf),name);
            _current    =   _doc.allocate_node(rapidxml::node_element,_doc.allocate_string(nameBuf));
            XMLNode*    parent  =   nullptr;
            if (tag.handle != nullptr)
            {
                /// 句柄指定的父节点不在栈上时先补入, 保证 endTag 能逐层回退
                parent  =   (XMLNode*)tag.handle;
                if (_stack.empty() || _stack.back() != parent)
                    _stack.push_back(parent);
            }
            else
            {
                parent  =   _stack.empty() ? _doc.first_node() : _stack.back();
            }
            if (parent != nullptr)
                parent->append_node(_current);
            else
                _doc.append_node(_current);
            _stack.push_back(_current);
            return  _current;
        }
        /// <summary>
        /// 结束节点(与 beginTag 配对): 弹到指定句柄所在层级(连同其内层未闭合的节点),
        /// 并把当前节点回退到外层元素; 句柄为空时只弹出最近打开的节点
        /// </summary>
        /// <param name="handle">beginTag 返回的节点句柄</param>
        virtual void    endTag(HTag handle = nullptr) override
        {
            XMLNode*    node    =   (XMLNode*)handle;
            if (node != nullptr)
            {
                /// 找到句柄所在层级, 连同其内层未闭合的节点一起弹出
                auto    it  =   std::find(_stack.begin(),_stack.end(),node);
                if (it != _stack.end())
                    _stack.erase(it,_stack.end());
            }
            else if (!_stack.empty())
                _stack.pop_back();
            _current    =   _stack.empty() ? nullptr : _stack.back();
        }

        /// <summary>
        /// 当前元素栈深度
        /// </summary>
        size_t  depth() const
        {
            return  _stack.size();
        }

        /// <summary>
        /// 覆写 FEWriter 基类的纯虚函数: 把带 Tag 的原始字节写入 beginTag 建立的当前节点。
        /// Tag 为空时(长度前缀等内部数据)直接跳过, 保持与二进制 writer 完全兼容。
        /// </summary>
        /// <param name="data">原始数据地址</param>
        /// <param name="len">数据字节长度</param>
        /// <param name="tag">字段标签: tag=字段名, type=值类型描述, attr=写入位置,
        /// handle=目标对象节点句柄(为空时写入当前打开的节点)</param>
        /// <returns>实际跳过的字节数(供 tell/seek 使用)</returns>
        virtual uint64  writeBuffer(const void* data,uint64 len,const Tag& tag = {}) override
        {
            /// 无 Tag 的内部数据(长度前缀/数组计数值等)不参与 XML 输出
            if (tag.tag.empty())
            {
                _pos += len;
                return  len;
            }
            _pos += len;

            XMLNode*    node    =   tag.handle != nullptr ? (XMLNode*)tag.handle : _current;
            assert(node != nullptr);
            if (node == nullptr)
                return  len;
            const   auto    valStr  =   interpretValue(data,len,tag.type);

            switch (tag.attr)
            {
            case    Tag::DD_ATTR:
                appendAttribute(node,tag.tag,valStr);
                break;
            case    Tag::DD_ELEMENT:
                appendValueNode(node,rapidxml::node_element, tag.tag,valStr);
                break;
            case    Tag::DD_CDATA:
                appendValueNode(node,rapidxml::node_cdata,   tag.tag,valStr);
                break;
            }
            return  len;
        }

        virtual uint64  tell()  const override { return  _pos; }
        virtual uint64  seek(uint64_t p) override
        {
            uint64  old =   _pos;
            _pos =   p;
            return  old;
        }
        /// <summary>
        /// 不是二进制协议层写入器: serializeTraits 里的嵌套 serialize 调用应跳过
        /// </summary>
        virtual bool    isBinary() const override { return  false; }
    private:
        /// <summary>
        /// 属性/元素名缓冲长度:字段名来自编译期字面量, 64 字节足够, 超出部分截断
        /// </summary>
        static  constexpr   size_t  kNameCapacity   =   64;
        /// <summary>
        /// 按 XML Name 规则把名称校正进固定缓冲, 全程不分配堆内存:
        /// 首字符只能是字母/'_'/':'(命名空间前缀), 后续字符允许字母/数字/'-'/'.'/'_'/':' ,
        /// 其它一律替换为 '_'
        /// </summary>
        /// <param name="out">输出缓冲, 至少 cap 字节, 结果以 '\0' 结尾</param>
        /// <param name="cap">输出缓冲长度</param>
        /// <param name="name">原始名称</param>
        static  void    sanitizeInto(char* out,size_t cap,const std::string_view& name)
        {
            size_t  n   =   0;
            for (size_t i = 0; i < name.size() && n + 2 < cap; ++i)
            {
                const   char    ch      =   name[i];
                const   bool    head    =   (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||  ch == '_' || ch == ':';
                const   bool    body    =   head || (ch >= '0' && ch <= '9') || ch == '-' || ch == '.';
                if (i == 0 && !head)
                    out[n++]    =   '_';    ///< 首字符非法时先补一个合法首字符
                out[n++]        =   body ? ch : '_';
            }
            if (n == 0)
                out[n++]    =   '_';
            out[n]          =   '\0';
        }
        /// <summary>
        /// 生成一个数据/CDATA 节点(值由文档池托管, 保证以 '\0' 结尾供渲染读取)
        /// </summary>
        /// <param name="type">节点类型(node_data / node_cdata)</param>
        /// <param name="text">内容</param>
        /// <returns>新建节点</returns>
        XMLNode*    makeValueNode(rapidxml::node_type type,const std::string_view& name,const std::string& text)
        {
            char    nameBuf[kNameCapacity]  =   {};
            sanitizeInto(nameBuf,sizeof(nameBuf),name);
            auto*   node    =   _doc.allocate_node(type);
            node->name(_doc.allocate_string(nameBuf));
            node->value(_doc.allocate_string(text.c_str()));
            return  node;
        }
        /// <summary>
        /// 给指定元素追加一个数据/CDATA 子节点
        /// </summary>
        /// <param name="node">目标元素, 为空时使用当前打开的节点</param>
        /// <param name="type">节点类型(node_data / node_cdata)</param>
        /// <param name="name">子节点名</param>
        /// <param name="text">内容</param>
        void    appendValueNode(XMLNode* node,rapidxml::node_type type,const std::string_view& name,const std::string& text)
        {
            XMLNode*    target  =   node != nullptr ? node : _current;
            if (target == nullptr)
                return;
            target->append_node(makeValueNode(type,name,text));
        }
        /// <summary>
        /// 在指定元素上写属性:同名属性原地改值,不重复追加(重复同名属性不是合法 XML)。
        /// 名称用栈缓冲校正, 只对最终文本分配一次内存
        /// </summary>
        /// <param name="node">目标元素</param>
        /// <param name="name">属性名</param>
        /// <param name="value">属性值(渲染时统一转义)</param>
        void    appendAttribute(XMLNode* node,const std::string_view& name,const std::string& value)
        {
            if (node == nullptr || name.empty())
                return;
            char    nameBuf[kNameCapacity]  =   {};
            sanitizeInto(nameBuf,sizeof(nameBuf),name);
            /// 序列化过程中同一字段可能先后写入两次(如对象头回填), 原地改值保证只有一个属性
            for (auto* attr = node->first_attribute(); attr != nullptr; attr = attr->next_attribute())
            {
                if (strcmp(attr->name(),nameBuf) == 0)
                {
                    attr->value(_doc.allocate_string(value.c_str()));
                    return;
                }
            }
            node->append_attribute(_doc.allocate_attribute(_doc.allocate_string(nameBuf),
                                                           _doc.allocate_string(value.c_str())));
        }
        /// <summary>
        /// 按 Tag.type 把原始字节解释成可读字符串
        /// </summary>
        static  std::string     interpretValue(const void* data,uint64 len,const std::string_view& type)
        {
            /// 直接用 string_view 比较, 避免每次调用都构造一个 std::string
            auto    is  =   [&type](const char* name) { return  type.compare(name) == 0; };
            char    buf[256];
            if      (is("bool"))                 return  (*(const bool*)data)   ? "true":"false";
            else if (is("int8"))                 return  std::to_string(*(const int8*)data);
            else if (is("int16"))                return  std::to_string(*(const int16*)data);
            else if (is("int32"))                return  std::to_string(*(const int32*)data);
            else if (is("uint8"))                return  std::to_string(*(const uint8*)data);
            else if (is("uint16"))               return  std::to_string(*(const uint16*)data);
            else if (is("uint32"))               return  std::to_string(*(const uint32*)data);
            else if (is("int64"))                return  std::to_string(*(const int64*)data);
            else if (is("uint64"))               return  std::to_string(*(const uint64*)data);
            else if (is("float") || is("real"))
            {
                double  v = (len == 8) ? (double)*(const double*)data : (double)*(const float*)data;
                snprintf(buf,sizeof(buf),"%.8g",v);
                return  buf;
            }
            else if (is("double"))
            {
                snprintf(buf,sizeof(buf),"%.16g",*(const double*)data);
                return  buf;
            }
            else if (is("real3"))
            {
                /// real3 既可能承载 double3(24 字节) 也可能承载 float3(12 字节), 按 len 区分
                if (len >= 24)
                {
                    auto*   p   =   (const double*)data;
                    snprintf(buf,sizeof(buf),"%.17g %.17g %.17g",p[0],p[1],p[2]);
                }
                else
                {
                    auto*   p   =   (const float*)data;
                    snprintf(buf,sizeof(buf),"%.9g %.9g %.9g",p[0],p[1],p[2]);
                }
                return  buf;
            }
            else if (is("real4"))
            {
                if (len >= 32)
                {
                    auto*   p   =   (const double*)data;
                    snprintf(buf,sizeof(buf),"%.17g %.17g %.17g %.17g",p[0],p[1],p[2],p[3]);
                }
                else
                {
                    auto*   p   =   (const float*)data;
                    snprintf(buf,sizeof(buf),"%.9g %.9g %.9g %.9g",p[0],p[1],p[2],p[3]);
                }
                return  buf;
            }
            else if (is("quatf"))
            {
                auto*   p   =   (const float*)data;
                snprintf(buf,sizeof(buf),"%.6g %.6g %.6g %.6g",p[0],p[1],p[2],p[3]);
                return  buf;
            }
            else if (is("string"))
            {
                /// 字符串在 serializeTraits 里被 FEString::write(len+c_str) 两次 writeBuffer,
                /// 这里拿到的是整个字符串的内容(已经把长度前缀消耗在 Tag 为空的 writeBuffer 里)
                return  std::string((const char*)data,size_t(len));
            }
            else if (is("ref"))
            {
                /// 对象引用: 16 字节 FEUuid → UUID 字符串(Writer/Reader 对称)
                const FEUuid*   id  =   (const FEUuid*)data;
                return  id->toString().c_str();
            }
            else if (is("uuid"))
            {
                /// FEUuid: 16 字节 → UUID 字符串; 与 ref 的区别是始终按字段(属性)输出
                const FEUuid*   id  =   (const FEUuid*)data;
                return  id->toString().c_str();
            }
            else if (is("rgba8"))
            {
                /// Rgba8: 4 字节 RGBA → "r g b a" 文本
                auto*   p   =   (const uint8*)data;
                snprintf(buf,sizeof(buf),"%u %u %u %u",p[0],p[1],p[2],p[3]);
                return  buf;
            }
            /// 定长元素数组: 空格分隔的可读文本, 元素个数由 len 决定
            else if (is("reals"))   return  joinFloats<double>(data,len,"%.17g");
            else if (is("floats"))  return  joinFloats<float> (data,len,"%.9g");
            else if (is("uint8s"))  return  joinInts<uint8>  (data,len);
            else if (is("uint16s")) return  joinInts<uint16> (data,len);
            else if (is("uint32s")) return  joinInts<uint32> (data,len);
            else if (is("int32s"))  return  joinInts<int32>  (data,len);
            else if (is("base64"))
                return  FEBuffer::toBase64((const uint8*)data, size_t(len));
            else if (is("hex"))
                return  FEBuffer::toHexString((const uint8*)data, size_t(len));
            else if (is("buffer"))
                return  FEBuffer::toString((const uint8*)data, size_t(len));
            else
                return  FEBuffer::toBase64((const uint8*)data, size_t(len));
        }

    private:
        /// <summary>
        /// 把整数数组拼成空格分隔文本
        /// </summary>
        /// <typeparam name="T">整数元素类型</typeparam>
        /// <param name="data">元素起始地址</param>
        /// <param name="len">字节长度</param>
        /// <returns>可读文本</returns>
        template<class T>
        static  std::string     joinInts(const void* data,uint64 len)
        {
            const   T*      p   =   (const T*)data;
            const   size_t  n   =   size_t(len / sizeof(T));
            std::string     out;
            out.reserve(n * 6);
            for (size_t i = 0; i < n; ++i)
            {
                if (i > 0)
                    out +=  ' ';
                out +=  std::to_string(p[i]);
            }
            return  out;
        }
        /// <summary>
        /// 把浮点数组拼成空格分隔文本(格式串保证可精确回读)
        /// </summary>
        /// <typeparam name="T">浮点元素类型</typeparam>
        /// <param name="data">元素起始地址</param>
        /// <param name="len">字节长度</param>
        /// <param name="fmt">单个元素的格式串</param>
        /// <returns>可读文本</returns>
        template<class T>
        static  std::string     joinFloats(const void* data,uint64 len,const char* fmt)
        {
            const   T*      p   =   (const T*)data;
            const   size_t  n   =   size_t(len / sizeof(T));
            std::string     out;
            out.reserve(n * 12);
            char    buf[64];
            for (size_t i = 0; i < n; ++i)
            {
                if (i > 0)
                    out +=  ' ';
                snprintf(buf,sizeof(buf),fmt,(double)p[i]);
                out +=  buf;
            }
            return  out;
        }
    protected:
        XMLDoc                  _ownedDoc;              ///< 自持文档(标准接口用法), 必须声明在 _doc 之前
        XMLDoc&                 _doc;                   ///< 实际写入的文档
        uint64                  _pos;                   ///< 模拟写入位置
        std::vector<XMLNode*>   _stack;                 ///< XML 元素栈,处理 serializeTraits 里的嵌套字段
        XMLNode*                _current    =   nullptr; ///< 当前元素句柄, 由 beginTag / endTag 管理
        std::string             _encoding   =   "UTF-8";///< XML 声明编码名
    };

    using   FEXMLWriterPtr  =   SharedPtr<FEXMLWriter>;
}
