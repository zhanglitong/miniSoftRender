#pragma     once
#include    <sstream>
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
    ///   1. 标准 XML 输出接口: 建元素/设属性/加文本(+CDATA/注释)/闭合/缩进格式化/编码声明/特殊字符转义;
    ///   2. 继承 FEWriter, 把 serializeTraits 里带 Tag 的字段输出成 rapidxml DOM 节点。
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
        /// <param name="doc">XML 文档对象(rapidxml::xml_document)</param>
        /// <param name="asAttr">true:把 Tag 字段写成 attribute(扁平格式,匹配手写 Reader);false:写成 child element + type(Tag 独立 Reader 用)</param>
        FEXMLWriter(FEContext& ctx,XMLDoc& doc,bool asAttr = false)
            :FEWriter(ctx),_doc(doc),_pos(0),_asAttr(asAttr)
        {}

        /// <summary>
        /// 构造 XML 写入器(自持文档): 标准接口用法, 不需要调用方准备 rapidxml 文档
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="encoding">XML 声明里的编码名, 默认 UTF-8</param>
        explicit FEXMLWriter(FEContext& ctx,const char* encoding = "UTF-8")
            :FEWriter(ctx),_doc(_ownedDoc),_pos(0),_asAttr(false)
        {
            if (encoding != nullptr)
                _encoding   =   encoding;
        }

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
        /// 开始一份新文档: 清空 DOM 与元素栈, 标记需要输出 XML 声明
        /// </summary>
        void    beginDocument()
        {
            _doc.clear();
            _stack.clear();
            _pos        =   0;
            _declWanted =   true;
        }

        /// <summary>
        /// 结束文档: 栈必须已闭合
        /// </summary>
        /// <returns>true:所有元素都已闭合</returns>
        bool    endDocument() const
        {
            return  _stack.empty();
        }

        /// <summary>
        /// 开始一个元素: 栈空时挂到文档根, 否则挂到当前父元素, 随后压栈
        /// </summary>
        /// <param name="name">元素名, 非法字符按 XML Name 规则替换为 '_'</param>
        void    beginElement(const char* name)
        {
            if (name == nullptr || *name == 0)
                return;
            const   std::string safe    =   sanitizeName(name);
            auto*   node    =   _doc.allocate_node(rapidxml::node_element,
                                                   _doc.allocate_string(safe.c_str()));
            if (_stack.empty())
                _doc.append_node(node);
            else
                _stack.back()->append_node(node);
            _stack.push_back(node);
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
        /// 给当前元素追加文本内容(渲染时统一转义, 非法控制字符会被丢弃)
        /// </summary>
        /// <param name="text">文本内容</param>
        void    addText(const std::string& text)
        {
            if (_stack.empty() || text.empty())
                return;
            appendValueNode(rapidxml::node_data,text);
        }

        /// <summary>
        /// 给当前元素追加 CDATA 段(内容原样输出, 渲染时拆分其中的 ]]&gt; 以保证合法)
        /// </summary>
        /// <param name="text">CDATA 内容</param>
        void    addCData(const std::string& text)
        {
            if (_stack.empty() || text.empty())
                return;
            appendValueNode(rapidxml::node_cdata,text);
        }

        /// <summary>
        /// 给当前元素追加注释(渲染时修掉非法的 "--" 与结尾 "-")
        /// </summary>
        /// <param name="text">注释内容(不含 &lt;!-- --&gt;)</param>
        void    addComment(const char* text)
        {
            if (_stack.empty() || text == nullptr)
                return;
            auto*   node    =   _doc.allocate_node(rapidxml::node_comment,
                                                   nullptr,
                                                   _doc.allocate_string(text));
            _stack.back()->append_node(node);
        }

        /// <summary>
        /// 闭合当前元素(弹栈)
        /// </summary>
        void    endElement()
        {
            if (!_stack.empty())
                _stack.pop_back();
        }

        /// <summary>
        /// 当前元素栈深度
        /// </summary>
        size_t  depth() const
        {
            return  _stack.size();
        }

        /// <summary>
        /// 覆写 FEWriter 基类的纯虚函数: 按 Tag 语义把原始字节转成 XML 元素。
        /// Tag 为空时(长度前缀等内部数据)直接跳过, 保持与二进制 writer 完全兼容。
        /// </summary>
        /// <param name="data">原始数据地址</param>
        /// <param name="len">数据字节长度</param>
        /// <param name="tag">字段标签: tag=字段名, type=值类型描述</param>
        /// <returns>实际跳过的字节数(供 tell/seek 使用)</returns>
        virtual uint64  writeBuffer(const void* data,uint64 len,const Tag& tag = {}) override
        {
            /// 无 Tag 的内部数据(长度前缀/数组计数值等)不参与 XML 输出
            if (tag.tag.empty())
            {
                _pos += len;
                return  len;
            }
            if (_stack.empty())
            {
                _pos += len;
                return  len;
            }

            const   std::string valStr  =   interpretValue(data,len,tag.type);
            auto*   parent  =   _stack.back();

            const   bool    isRef   =   tag.type == "ref";

            if (_asAttr && !isRef)
            {
                /// attribute 模式:标量类型写 attribute,ref 类型走子元素(天然适合循环/嵌套)
                appendAttribute(parent,tag.tag,valStr);
            }
            else
            {
                /// child element 模式:ref 类型 + 独立 Reader 用
                const   std::string elemName    =   sanitizeName(tag.tag);
                auto*   elem   =   _doc.allocate_node(rapidxml::node_element,   _doc.allocate_string(elemName.c_str()));
                if (isRef)
                {
                    /// ref 类型:写成 <tag ref="{UUID}"/> 子元素
                    elem->append_attribute(_doc.allocate_attribute("ref",       _doc.allocate_string(valStr.c_str())));
                }
                else
                {
                    /// 非 ref:保留 type 标注, 值按 Tag.type 解释后作为文本内容
                    const   std::string typeName(tag.type);
                    elem->append_attribute(_doc.allocate_attribute("type",      _doc.allocate_string(typeName.c_str())));
                    elem->append_node(makeValueNode(rapidxml::node_data,valStr));
                }
                parent->append_node(elem);
            }
            _pos += len;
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

        /// <summary>
        /// 生成一个对象的 XML 片段: 创建元素 → 推入栈 → 调 serializeTraits → 弹栈 → 返回元素。
        /// 字段清单完全由 serializeTraits 决定, 与 .fepj 二进制路径同一份。
        /// </summary>
        /// <param name="obj">待序列化对象</param>
        /// <param name="version">序列化版本号, 传递给 serializeTraits</param>
        /// <param name="ctx">序列化上下文</param>
        /// <param name="elementName">XML 元素名(默认用类名, 手写 Writer 用小写别名如 "track"/"animClip")</param>
        /// <param name="includeClass">是否加 class attribute(手写 Writer 有,Tag 独立 Reader 可省略)</param>
        /// <param name="includeName">是否加 name attribute(对象 name(),手写 Writer 有)</param>
        /// <returns>新创建的 XML 元素, 调用方负责挂到父节点上</returns>
        XMLNode*    serializeObject(FEObject* obj,uint version = 0,FESerializeCtx ctx = {},
                                     const char* elementName = nullptr,
                                     bool includeClass = false,
                                     bool includeName = false)
        {
            if (obj == nullptr)
                return  nullptr;
            const   std::string nodeName    =   sanitizeName(elementName ? elementName : obj->className());
            auto*   clsElem =   _doc.allocate_node(rapidxml::node_element,
                                                   _doc.allocate_string(nodeName.c_str()));
            if (includeClass)
                clsElem->append_attribute(_doc.allocate_attribute("class",  _doc.allocate_string(obj->className())));
            if (includeName)
                clsElem->append_attribute(_doc.allocate_attribute("name",   _doc.allocate_string(obj->className())));
            _stack.push_back(clsElem);

            /// 对象头(clsid/id/flags/version)由 FEObject::serialize 按 Tag 统一输出
            uint    ver =   version;
            obj->serialize(*this,ver,ctx);

            _stack.pop_back();

            /// 追加 FEComponent 基类字段 (serializeTraits 里没有)
            if (auto* com = dynamic_cast<FEComponent*>(obj))
            {
                clsElem->append_attribute(_doc.allocate_attribute("enabled",
                    _doc.allocate_string(std::to_string(int(com->isEnable())).c_str())));
                auto p = com->priority();
                clsElem->append_attribute(_doc.allocate_attribute("priority",
                    _doc.allocate_string(std::to_string(int(p.priority())).c_str())));
                clsElem->append_attribute(_doc.allocate_attribute("order",
                    _doc.allocate_string(std::to_string(int(p.order())).c_str())));
            }

            return  clsElem;
        }

    private:
        /// <summary>
        /// XML 1.0 允许出现的字符:制表/换行/回车, 以及 0x20 以上的字符(含多字节编码)
        /// </summary>
        /// <param name="ch">待检测字节</param>
        /// <returns>true 表示可以原样输出</returns>
        static  bool    isLegalChar(unsigned char ch)
        {
            if (ch == '\t' || ch == '\n' || ch == '\r')
                return  true;
            return  ch >= 0x20;
        }
        /// <summary>
        /// 按 XML Name 规则校正名称:首字符只能是字母/'_'/':'(命名空间前缀),
        /// 后续字符允许字母/数字/'-'/'.'/'_'/':' , 其它一律替换为 '_'
        /// </summary>
        /// <param name="name">原始名称</param>
        /// <returns>合法的元素名/属性名</returns>
        static  std::string     sanitizeName(const std::string_view& name)
        {
            std::string out;
            out.reserve(name.size() + 1);
            for (size_t i = 0; i < name.size(); ++i)
            {
                const   char    ch      =   name[i];
                const   bool    head    =   (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')
                                        ||  ch == '_' || ch == ':';
                const   bool    body    =   head || (ch >= '0' && ch <= '9') || ch == '-' || ch == '.';
                if (i == 0 && !head)
                    out +=  '_';        ///< 首字符非法时先补一个合法首字符
                out +=  body ? ch : '_';
            }
            if (out.empty())
                out =   "_";
            return  out;
        }
        /// <summary>
        /// 生成一个数据/CDATA 节点(值由文档池托管, 保证以 '\0' 结尾供渲染读取)
        /// </summary>
        /// <param name="type">节点类型(node_data / node_cdata)</param>
        /// <param name="text">内容</param>
        /// <returns>新建节点</returns>
        XMLNode*    makeValueNode(rapidxml::node_type type,const std::string& text)
        {
            auto*   node    =   _doc.allocate_node(type);
            node->value(_doc.allocate_string(text.c_str()));
            return  node;
        }
        /// <summary>
        /// 给当前元素追加一个数据/CDATA 子节点
        /// </summary>
        /// <param name="type">节点类型(node_data / node_cdata)</param>
        /// <param name="text">内容</param>
        void    appendValueNode(rapidxml::node_type type,const std::string& text)
        {
            if (_stack.empty())
                return;
            _stack.back()->append_node(makeValueNode(type,text));
        }
        /// <summary>
        /// 在指定元素上写属性:同名属性原地改值,不重复追加(重复同名属性不是合法 XML)
        /// </summary>
        /// <param name="node">目标元素</param>
        /// <param name="name">属性名</param>
        /// <param name="value">属性值(渲染时统一转义)</param>
        void    appendAttribute(XMLNode* node,const std::string_view& name,const std::string& value)
        {
            if (node == nullptr || name.empty())
                return;
            const   std::string     safe    =   sanitizeName(name);
            for (auto* a = node->first_attribute(); a != nullptr; a = a->next_attribute())
            {
                if (a->name_size() == safe.size() && memcmp(a->name(),safe.c_str(),safe.size()) == 0)
                {
                    a->value(_doc.allocate_string(value.c_str()));
                    return;
                }
            }
            node->append_attribute(_doc.allocate_attribute(_doc.allocate_string(safe.c_str()),
                                                           _doc.allocate_string(value.c_str())));
        }
        /// <summary>
        /// 按 Tag.type 把原始字节解释成可读字符串
        /// </summary>
        static  std::string     interpretValue(const void* data,uint64 len,const std::string_view& type)
        {
            const   std::string     typeName(type);   ///< string_view 不保证 '\0' 结尾, 先落成串再比较
            const   char*   t   =   typeName.c_str();
            char    buf[256];
            if      (strcmp(t,"bool")    == 0)   return  (*(const bool*)data)   ? "true":"false";
            else if (strcmp(t,"int8")    == 0)   return  std::to_string(*(const int8*)data);
            else if (strcmp(t,"int16")   == 0)   return  std::to_string(*(const int16*)data);
            else if (strcmp(t,"int32")   == 0)   return  std::to_string(*(const int32*)data);
            else if (strcmp(t,"uint8")   == 0)   return  std::to_string(*(const uint8*)data);
            else if (strcmp(t,"uint16")  == 0)   return  std::to_string(*(const uint16*)data);
            else if (strcmp(t,"uint32")  == 0)   return  std::to_string(*(const uint32*)data);
            else if (strcmp(t,"uint64")  == 0)   return  std::to_string(*(const uint64*)data);
            else if (strcmp(t,"float")   == 0 || strcmp(t,"real") == 0)
            {
                double  v = (len == 8) ? (double)*(const double*)data : (double)*(const float*)data;
                snprintf(buf,sizeof(buf),"%.8g",v);
                return  buf;
            }
            else if (strcmp(t,"double")  == 0)
            {
                snprintf(buf,sizeof(buf),"%.16g",*(const double*)data);
                return  buf;
            }
            else if (strcmp(t,"real3")   == 0)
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
            else if (strcmp(t,"real4")   == 0)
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
            else if (strcmp(t,"quatf")   == 0)
            {
                auto*   p   =   (const float*)data;
                snprintf(buf,sizeof(buf),"%.6g %.6g %.6g %.6g",p[0],p[1],p[2],p[3]);
                return  buf;
            }
            else if (strcmp(t,"string")  == 0)
            {
                /// 字符串在 serializeTraits 里被 FEString::write(len+c_str) 两次 writeBuffer,
                /// 这里拿到的是整个字符串的内容(已经把长度前缀消耗在 Tag 为空的 writeBuffer 里)
                return  std::string((const char*)data,size_t(len));
            }
            else if (strcmp(t,"ref")     == 0)
            {
                /// 对象引用: 16 字节 FEUuid → UUID 字符串(Writer/Reader 对称)
                const FEUuid*   id  =   (const FEUuid*)data;
                return  id->toString().c_str();
            }
            else if (strcmp(t,"uuid")    == 0)
            {
                /// FEUuid: 16 字节 → UUID 字符串; 与 ref 的区别是始终按字段(属性)输出
                const FEUuid*   id  =   (const FEUuid*)data;
                return  id->toString().c_str();
            }
            else if (strcmp(t,"rgba8")   == 0)
            {
                /// Rgba8: 4 字节 RGBA → "r g b a" 文本
                auto*   p   =   (const uint8*)data;
                snprintf(buf,sizeof(buf),"%u %u %u %u",p[0],p[1],p[2],p[3]);
                return  buf;
            }
            else if (strcmp(t,"bytes")   == 0)
                return  "<bytes " + std::to_string(len) + ">";
            return  "<bytes " + std::to_string(len) + ">";   ///< fallback
        }

    protected:
        XMLDoc                  _ownedDoc;              ///< 自持文档(标准接口用法), 必须声明在 _doc 之前
        XMLDoc&                 _doc;                   ///< 实际写入的文档
        uint64                  _pos;                   ///< 模拟写入位置
        std::vector<XMLNode*>   _stack;                 ///< XML 元素栈,处理 serializeTraits 里的嵌套字段
        bool                    _asAttr;                ///< true:字段写成 attribute;false:child element + type
        std::string             _encoding   =   "UTF-8";///< XML 声明编码名
        bool                    _declWanted =   false;  ///< beginDocument 后为 true, str() 输出 XML 声明

    public:
        /// <summary>
        /// 把整份文档渲染成字符串: 可选 XML 声明 + 逐元素缩进。
        /// 文本与属性值统一做 XML 特殊字符转义, CDATA/注释原样输出。
        /// </summary>
        /// <param name="indentStep">每级缩进空格数, 0 表示不缩进</param>
        /// <returns>XML 文本</returns>
        std::string     str(int indentStep = 2) const
        {
            std::ostringstream  oss;
            if (_declWanted)
            {
                /// 声明头:版本固定 1.0, 编码名转义后写入(空值回落 UTF-8)
                const   std::string encoding    =   _encoding.empty() ? std::string("UTF-8") : _encoding;
                oss << "<?xml version=\"1.0\" encoding=\"" << escapeAttribute(encoding) << "\"?>";
            }
            if (indentStep > 0 || _declWanted)
                oss << '\n';
            for (auto* c = _doc.first_node(); c != nullptr; c = c->next_sibling())
            {
                /// 跳过解析残留的声明节点, 声明由 _encoding 统一生成
                if (c->type() == rapidxml::node_declaration)
                    continue;
                renderElemRecur(oss,c,0,indentStep);
            }
            return  oss.str();
        }

        /// <summary>
        /// 文本内容转义:&amp; &lt; &gt; 与回车(用字符引用保留原值),非法控制字符丢弃
        /// </summary>
        /// <param name="text">原始文本</param>
        /// <returns>可直接写入 XML 的文本</returns>
        static  std::string     escapeText(const std::string& text)
        {
            std::string     out;
            out.reserve(text.size());
            for (char ch : text)
            {
                switch (ch)
                {
                case '&':   out +=   "&amp;";   break;
                case '<':   out +=   "&lt;";    break;
                case '>':   out +=   "&gt;";    break;
                case '\r':  out +=   "&#13;";   break;
                default:
                    if (isLegalChar((unsigned char)ch))
                        out +=  ch;             ///< XML 不允许的控制字符直接丢弃
                    break;
                }
            }
            return  out;
        }

        /// <summary>
        /// 属性值转义:&amp; &lt; &gt; &quot; ' 以及换行/制表符(用字符引用),非法控制字符丢弃
        /// </summary>
        /// <param name="text">原始属性值</param>
        /// <returns>可直接写入 XML 属性引号内的文本</returns>
        static  std::string     escapeAttribute(const std::string& text)
        {
            std::string     out;
            out.reserve(text.size());
            for (char ch : text)
            {
                switch (ch)
                {
                case '&':   out +=   "&amp;";   break;
                case '<':   out +=   "&lt;";    break;
                case '>':   out +=   "&gt;";    break;
                case '\"':  out +=   "&quot;";  break;
                case '\'':  out +=   "&apos;";  break;
                case '\n':  out +=   "&#10;";   break;
                case '\r':  out +=   "&#13;";   break;
                case '\t':  out +=   "&#9;";    break;
                default:
                    if (isLegalChar((unsigned char)ch))
                        out +=  ch;
                    break;
                }
            }
            return  out;
        }

        /// <summary>
        /// 把文本包装成 CDATA 段:丢弃非法控制字符, 并把内容里的 "]]&gt;" 拆开,
        /// 保证 CDATA 段内不出现提前结束的终止符
        /// </summary>
        /// <param name="text">CDATA 原文</param>
        /// <returns>完整的 &lt;![CDATA[...]]&gt; 文本</returns>
        static  std::string     escapeCData(const std::string& text)
        {
            std::string     clean;
            clean.reserve(text.size());
            for (char ch : text)
            {
                if (isLegalChar((unsigned char)ch))
                    clean +=    ch;
            }

            const   std::string     kEnd    =   "]]>";
            std::string             body;
            body.reserve(clean.size() + 16);
            size_t  start   =   0;
            for (;;)
            {
                const   size_t  pos =   clean.find(kEnd,start);
                if (pos == std::string::npos)
                {
                    body.append(clean,start,std::string::npos);
                    break;
                }
                body.append(clean,start,pos - start);
                body +=     "]]]]><![CDATA[>";      ///< 终止符拆成两段 CDATA
                start   =   pos + kEnd.size();
            }
            return  "<![CDATA[" + body + "]]>";
        }

        /// <summary>
        /// 修正注释内容:XML 注释里不能出现 "--", 也不能以 '-' 结尾
        /// </summary>
        /// <param name="text">原始注释内容</param>
        /// <returns>合法的注释内容</returns>
        static  std::string     sanitizeComment(const std::string& text)
        {
            std::string     out;
            out.reserve(text.size() + 2);
            for (char ch : text)
            {
                if (!isLegalChar((unsigned char)ch) || ch == '\r')
                    continue;
                if (ch == '-' && !out.empty() && out.back() == '-')
                    out +=  ' ';    ///< 打断连续的 "--"
                out +=  ch;
            }
            while (!out.empty() && out.back() == '-')
                out +=  ' ';        ///< 注释不能以 '-' 结尾
            return  out;
        }

        /// <summary>
        /// 把一个 XML 元素及其子树渲染成带缩进的字符串。
        /// 用于 serializeObject 生成 DOM 后直接输出文本。
        /// </summary>
        /// <param name="elem">DOM 元素根节点</param>
        /// <param name="indent">起始缩进(空格数)</param>
        /// <returns>XML 文本片段(不含 XML 声明)</returns>
        static  std::string     renderElement(XMLNode* elem,int indent = 0)
        {
            if (elem == nullptr)
                return  {};
            std::ostringstream  oss;
            const   int         step    =   2;
            renderElemRecur(oss,elem,indent,step);
            return  oss.str();
        }

    private:
        static  void    renderElemRecur(std::ostream& os,XMLNode* node,int indent,int step)
        {
            if (node == nullptr)
                return;

            /// 非元素节点: 注释 / CDATA / 裸文本
            if (node->type() == rapidxml::node_comment)
            {
                for (int i = 0; i < indent; ++i) os << ' ';
                os << "<!--" << sanitizeComment(valueOf(node)) << "-->\n";
                return;
            }
            if (node->type() == rapidxml::node_cdata)
            {
                for (int i = 0; i < indent; ++i) os << ' ';
                os << escapeCData(valueOf(node)) << '\n';
                return;
            }
            if (node->type() == rapidxml::node_data)
            {
                for (int i = 0; i < indent; ++i) os << ' ';
                os << escapeText(valueOf(node)) << '\n';
                return;
            }

            for (int i = 0; i < indent; ++i) os << ' ';
            os << '<' << sanitizeName(node->name());
            for (auto* a = node->first_attribute(); a != nullptr; a = a->next_attribute())
            {
                /// 属性名同样按 Name 规则校正, 值统一转义
                os << ' ' << sanitizeName(a->name())
                   << "=\"" << escapeAttribute(valueOf(a)) << '\"';
            }

            /// 收集子节点
            std::vector<XMLNode*>   children;
            for (auto* c = node->first_node(); c != nullptr; c = c->next_sibling())
                children.push_back(c);

            if (children.empty())
            {
                /// 无子节点:自闭合
                os << "/>\n";
                return;
            }
            /// 检查是否只有文本/CDATA 内容(纯文本元素)
            bool    hasOnlyText =   true;
            bool    hasComment  =   false;
            std::string     textBuf;
            for (auto* c : children)
            {
                if (c->type() == rapidxml::node_data)
                    textBuf +=  escapeText(valueOf(c));
                else if (c->type() == rapidxml::node_cdata)
                    textBuf +=  escapeCData(valueOf(c));
                else if (c->type() == rapidxml::node_comment)
                    hasComment  =   true;
                else
                {
                    hasOnlyText =   false;
                    break;
                }
            }
            if (hasOnlyText && !hasComment)
            {
                os << '>' << textBuf << "</" << sanitizeName(node->name()) << ">\n";
                return;
            }
            /// 有子元素(或注释):逐行展开
            os << ">\n";
            for (auto* c : children)
            {
                if (c->type() == rapidxml::node_element
                 || c->type() == rapidxml::node_comment
                 || c->type() == rapidxml::node_cdata)
                    renderElemRecur(os,c,indent + step,step);
                else if (c->type() == rapidxml::node_data)
                {
                    for (int i = 0; i < indent + step; ++i) os << ' ';
                    os << escapeText(valueOf(c)) << '\n';
                }
            }
            for (int i = 0; i < indent; ++i) os << ' ';
            os << "</" << sanitizeName(node->name()) << ">\n";
        }
        /// <summary>
        /// 取节点/属性的值文本, 空值返回空串(避免对 nullptr 构造 std::string)
        /// </summary>
        /// <param name="node">节点</param>
        /// <returns>值文本</returns>
        static  std::string     valueOf(XMLNode* node)
        {
            return  node->value() != nullptr ? std::string(node->value()) : std::string();
        }
        /// <summary>
        /// 取属性的值文本, 空值返回空串
        /// </summary>
        /// <param name="attr">属性</param>
        /// <returns>值文本</returns>
        static  std::string     valueOf(XMLAttr* attr)
        {
            return  attr->value() != nullptr ? std::string(attr->value()) : std::string();
        }
    };

    using   FEXMLWriterPtr  =   SharedPtr<FEXMLWriter>;
}
