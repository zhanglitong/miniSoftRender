#pragma     once
#include    <map>
#include    <vector>
#include    "../FEChunkInf.hpp"
#include    "../FEObject.h"
#include    "../FEXML.hpp"
#include    "../FEBuffer.hpp"
#include    "FEReader.hpp"
#include    "FEWriter.hpp"

namespace   FE
{
    /// <summary>
    /// XML 读取器: 继承 FEReader, 是 FEXMLWriter 的逆操作。
    /// - beginTag / endTag 在同一父节点下按顺序进入/退出 &lt;object&gt; 子元素,
    ///   与 Writer 的节点嵌套一一对应; 当前对象节点也可由构造函数或 setParent 直接绑定;
    /// - 按 Tag.attr 分派: DD_ATTR 查属性, DD_ELEMENT 查子元素文本, DD_CDATA 查子元素 CDATA;
    /// - 文本按 Tag.type 还原成原始字节: 标量、real3/real4/quatf、rgba8、ref/uuid,
    ///   定长元素数组的 reals/floats/uint8s/uint16s/uint32s/int32s 明文编码,
    ///   以及字节序列的 buffer/hex/base64 三种编码(未知类型按 Writer 默认走 Base64)。
    /// 与 FEReaderFile / FEReaderMemory 并列作为 FEReader 的第三种数据来源。
    /// deserializeTraits 中无 Tag 的 read 调用(长度前缀等二进制专有)会被自动跳过。
    /// </summary>
    class   FEXMLReader : public FEReader
    {
    public:
        /// <summary>
        /// 构造 XML 读取器, 绑定引擎上下文与父 DOM 节点
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="parent">当前处理的父 DOM 节点, 字段作为其子元素按 Tag.tag 名查找</param>
        FEXMLReader(FEContext& ctx,XMLNode* parent)
            :FEReader(ctx)
            ,_parent(parent)
            ,_pos(0)
        {}

        /// <summary>
        /// 无 Tag 的原始读取: XML 里没有对应字段, 只推进游标, 不写 dst
        /// </summary>
        virtual uint64  readBuffer(void* data,uint64 len) override
        {
            UNUSED(data);
            _pos += len;
            return  len;    ///< 假装读了, 让游标语义成立
        }

        /// <summary>
        /// 带 Tag 的读取: XML Reader 的核心实现, 按 Tag.attr 决定数据所在位置,
        /// 与 FEXMLWriter 的 DataDomain 分派一一对应。
        /// - Tag.tag 为空 → 返回 len 但不写 dst(跳过长度前缀等二进制专有数据)
        /// - Tag.handle 非空 → 从该句柄指定的对象节点读取, 为空时使用当前绑定的节点
        /// - DD_ATTR    → 在目标节点的属性中查找
        /// - DD_ELEMENT → 在目标节点的子元素中查找并取文本
        /// - DD_CDATA   → 在目标节点的子元素中查找并取 CDATA 文本
        /// 取到文本后按 Tag.type 解析成原始字节写入 dst
        /// </summary>
        virtual uint64  readBuffer(void* data,uint64 len,const FEWriter::Tag& tag) override
        {
            _pos += len;
            if (tag.tag.empty())
                return  len;    ///< 二进制专有数据: 跳过

            std::string     text;
            if (!fetchField(tag,text))
                return  len;    ///< 字段缺失: 不写 dst, 调用方拿到零值
            if (text.empty())
                return  len;

            /// 按 Tag.type 解析文本 → 原始字节
            return  parseValue(text,tag.type,data,len) ? len : 0;
        }

        /// <summary>
        /// 文本格式读取字符串字段: 字段文本就是内容, 没有长度前缀,
        /// 因此直接赋值而不是走"长度前缀 + 内容"的二进制路径
        /// </summary>
        /// <param name="val">输出字符串</param>
        /// <param name="tag">字段标签</param>
        /// <returns>写入内容的字节数</returns>
        virtual uint64  readText(String& val,const FEWriter::Tag& tag) override
        {
            std::string     text;
            if (!fetchField(tag,text))
            {
                val.clear();
                return  0;
            }
            val =   std::move(text);
            return  uint64(val.size());
        }
        /// <summary>
        /// 文本格式读取 FEString 字段(无长度前缀, 字段文本即内容)
        /// </summary>
        /// <param name="val">输出字符串</param>
        /// <param name="tag">字段标签</param>
        /// <returns>写入内容的字节数</returns>
        virtual uint64  readText(FEString& val,const FEWriter::Tag& tag) override
        {
            std::string     text;
            if (!fetchField(tag,text))
            {
                val =   "";
                return  0;
            }
            val =   text;
            return  uint64(val.size());
        }

        virtual uint64  tell()  const override { return  _pos; }
        virtual uint64  seek(uint64 p) override
        {
            uint64  old =   _pos;
            _pos =   p;
            return  old;
        }
        virtual uint64  skip(int64 pos) override
        {
            uint64  old =   _pos;
            if (pos >= 0)
                _pos += (uint64)pos;
            else
                _pos -= (uint64)(-pos);
            return  old;
        }
        virtual uint64  length() const override { return  _pos; }
        virtual void    close() override {}
        virtual bool    isValid() const override { return  _parent != nullptr; }
        /// <summary>
        /// XML 读取器不是二进制协议层, FEObjectHelper::readObject 等二进制块格式函数应跳过
        /// </summary>
        virtual bool    isBinary() const override { return  false; }

        /// <summary>
        /// 进入一个对象节点(与 FEXMLWriter::beginTag 对称): 在 Tag.handle 指定的父节点
        /// (为空时使用当前绑定节点)下按出现顺序取下一个标签名为 Tag.tag 的元素,
        /// 绑定为当前节点并把外层节点压栈
        /// </summary>
        /// <param name="tag">对象节点标签: tag 为元素名(为空时取 "object"),
        /// handle 为父对象节点句柄, 来源为外层 beginTag 的返回值</param>
        /// <returns>进入的节点句柄; 没有匹配子元素时返回空, 当前节点保持不变</returns>
        virtual HTag    beginTag(const FEWriter::Tag& tag = {}) override
        {
            XMLNode*    parent  =   tag.handle != nullptr ? (XMLNode*)tag.handle : _parent;
            if (parent == nullptr)
                return  nullptr;
            const   std::string_view    name    =   tag.tag.empty() ? std::string_view("object") : tag.tag;

            /// 同一父节点下多次进入时从上一个已进入的兄弟之后继续找, 保证按写入顺序读取
            XMLNode*    start   =   parent->first_node();
            auto        it      =   _lastChild.find(parent);
            if (it != _lastChild.end() && it->second != nullptr)
                start   =   it->second->next_sibling();

            for (XMLNode* c = start; c != nullptr; c = c->next_sibling())
            {
                if (c->type() != rapidxml::node_element)
                    continue;
                if (c->name_size() != name.size() ||
                    strncmp(c->name(),name.data(),name.size()) != 0)
                    continue;
                _lastChild[parent]  =   c;
                _parents.push_back(_parent);
                _parent             =   c;
                return  c;
            }
            return  nullptr;
        }
        /// <summary>
        /// 退出当前对象节点(与 FEXMLWriter::endTag 对称): 弹栈并回到进入前的外层节点
        /// </summary>
        /// <param name="handle">beginTag 返回的节点句柄</param>
        virtual void    endTag(HTag handle = nullptr) override
        {
            UNUSED(handle);
            if (_parents.empty())
                return;
            _parent =   _parents.back();
            _parents.pop_back();
        }

        /// <summary>
        /// 当前绑定节点句柄(语义等价于最近一次 beginTag 的返回值)
        /// </summary>
        /// <returns>当前处理的 DOM 节点</returns>
        virtual HTag    handle() const override { return  _parent; }

        /// <summary>
        /// 设置新的父节点(用于处理嵌套对象节点): 切换树时清空进入历史, 避免游标错位
        /// </summary>
        void    setParent(XMLNode* parent)
        {
            if (_parent != parent)
            {
                _parents.clear();
                _lastChild.clear();
            }
            _parent =   parent;
        }

        /// <summary>
        /// 当前绑定的父 DOM 节点(供实现层在 traits 文本分支中直接读取子树)
        /// </summary>
        XMLNode*    node() const { return _parent; }

    private:
        /// <summary>
        /// 按 Tag.attr 在目标节点上取字段文本: 属性域查属性, 元素域查子元素文本,
        /// 数据域查子元素 CDATA 文本。Tag.handle 为空时使用当前绑定节点
        /// </summary>
        /// <param name="tag">字段标签</param>
        /// <param name="text">输出字段文本</param>
        /// <returns>true 表示字段存在</returns>
        bool    fetchField(const FEWriter::Tag& tag,std::string& text) const
        {
            if (tag.tag.empty())
                return  false;
            XMLNode*    node    =   tag.handle != nullptr ? (XMLNode*)tag.handle : _parent;
            if (node == nullptr)
                return  false;
            switch (tag.attr)
            {
            case    FEWriter::Tag::DD_ATTR:     return  findAttribute(node,tag.tag,text);
            case    FEWriter::Tag::DD_ELEMENT:  return  findElement(node,tag.tag,text);
            case    FEWriter::Tag::DD_CDATA:    return  findCData(node,tag.tag,text);
            }
            return  false;
        }
        /// <summary>
        /// 在目标节点的属性中按名取值(对应 Writer 的 DD_ATTR 输出)
        /// </summary>
        /// <param name="parent">目标节点</param>
        /// <param name="name">属性名</param>
        /// <param name="text">输出值文本</param>
        /// <returns>true 表示找到属性</returns>
        bool    findAttribute(XMLNode* parent,const std::string_view& name,std::string& text) const
        {
            XMLAttr* pAttr  =   parent->first_attribute(name.data(), name.size());
            if(pAttr == nullptr)
                return false;
            text    =   pAttr->value();
            return  true;
        }
        /// <summary>
        /// 在子元素中按名取值(对应 Writer 的 DD_ELEMENT 输出);
        /// 元素文本为空时兼容 ref 类型写成 &lt;tag ref="{UUID}"/&gt; 的属性形式
        /// </summary>
        /// <param name="parent">目标节点</param>
        /// <param name="name">元素名</param>
        /// <param name="text">输出值文本</param>
        /// <returns>true 表示找到元素</returns>
        bool    findElement(XMLNode* parent,const std::string_view& name,std::string& text) const
        {
            XMLNode*    elem    =   findChild(parent,name);
            if (elem == nullptr)
                return  false;
            text    =   childText(elem,rapidxml::node_data);
            if (!text.empty())
                return  true;
            for (auto* a = elem->first_attribute(); a != nullptr; a = a->next_attribute())
            {
                if (a->name_size() == 3 && strncmp(a->name(),"ref",3) == 0)
                {
                    text.assign(a->value() != nullptr ? a->value() : "",a->value_size());
                    break;
                }
            }
            return  true;
        }
        /// <summary>
        /// 在子元素中按名取 CDATA 文本(对应 Writer 的 DD_CDATA 输出):
        /// 优先取 CDATA 节点, 没有 CDATA 时退回普通文本节点
        /// </summary>
        /// <param name="parent">目标节点</param>
        /// <param name="name">元素名</param>
        /// <param name="text">输出值文本</param>
        /// <returns>true 表示找到元素</returns>
        bool    findCData(XMLNode* parent,const std::string_view& name,std::string& text) const
        {
            XMLNode*    elem    =   findChild(parent,name);
            if (elem == nullptr)
                return  false;
            text    =   childText(elem,rapidxml::node_cdata);
            if (text.empty())
                text    =   childText(elem,rapidxml::node_data);
            return  true;
        }
        /// <summary>
        /// 在父节点的子元素中按 tag 名查找
        /// </summary>
        static  XMLNode*    findChild(XMLNode* parent,const std::string_view& name)
        {
            for (auto* c = parent->first_node(); c != nullptr; c = c->next_sibling())
            {
                if (c->type() != rapidxml::node_element)
                    continue;
                if (c->name_size() == name.size() &&
                    strncmp(c->name(),name.data(),name.size()) == 0)
                    return  c;
            }
            return  nullptr;
        }
        /// <summary>
        /// 取元素指定类型的第一个子节点文本(node_data / node_cdata)
        /// </summary>
        /// <param name="elem">元素节点</param>
        /// <param name="type">要读取的子节点类型</param>
        /// <returns>子节点文本;不存在时返回空串</returns>
        static  std::string childText(XMLNode* elem,rapidxml::node_type type)
        {
            for (auto* c = elem->first_node(); c != nullptr; c = c->next_sibling())
            {
                if (c->type() == type)
                    return  std::string(c->value(),c->value_size());
            }
            return  {};
        }
        /// <summary>
        /// 按 Tag.type 把文本解析成原始字节, 写入 dst
        /// </summary>
        static  bool    parseValue(const std::string& text,const std::string_view& type,void* dst,uint64 len)
        {
            if (dst == nullptr || len == 0)
                return  true;
            /// 直接用 string_view 比较, 避免每次调用都构造一个 std::string
            auto    is  =   [&type](const char* name) { return  type.compare(name) == 0; };
            const   char*   s   =   text.c_str();
            char*           d   =   (char*)dst;

            if      (is("bool"))                (*(bool*)d)   = (strcmp(s,"true")==0 || strcmp(s,"1")==0);
            else if (is("int8"))                (*(int8*)d)   = (int8)atol(s);
            else if (is("int16"))               (*(int16*)d)  = (int16)atol(s);
            else if (is("int32"))               (*(int32*)d)  = (int32)atol(s);
            else if (is("uint8"))               (*(uint8*)d)  = (uint8)atol(s);
            else if (is("uint16"))              (*(uint16*)d) = (uint16)atol(s);
            else if (is("uint32"))              (*(uint32*)d) = (uint32)atol(s);
            else if (is("int64"))               (*(int64*)d)  = (int64)strtoll(s,nullptr,10);
            else if (is("uint64"))              (*(uint64*)d) = (uint64)strtoull(s,nullptr,10);
            else if (is("float") || is("real"))
            {
                if (len == 8)   (*(double*)d)  = atof(s);
                else            (*(float*)d)   = (float)atof(s);
            }
            else if (is("double"))              (*(double*)d) = atof(s);
            else if (is("real3") || is("float3"))
            {
                /// real3 既可能是 double3(24 字节) 也可能是 float3(12 字节), 按 len 区分
                if (len >= 24)
                {
                    double  v[3]    =   {0,0,0};
                    int     n   =   sscanf(s,"%lf %lf %lf",&v[0],&v[1],&v[2]);
                    if (n < 3) { v[1] = v[0]; v[2] = v[0]; }
                    double* d64 =   (double*)d;
                    d64[0] = v[0]; d64[1] = v[1]; d64[2] = v[2];
                }
                else
                {
                    float*  v   =   (float*)d;
                    int     n   =   sscanf(s,"%f %f %f",&v[0],&v[1],&v[2]);
                    if (n < 3) { v[1] = v[0]; v[2] = v[0]; }
                }
            }
            else if (is("real4"))
            {
                if (len >= 32)
                {
                    double  v[4]    =   {0,0,0,0};
                    int     n   =   sscanf(s,"%lf %lf %lf %lf",&v[0],&v[1],&v[2],&v[3]);
                    for (int i = n; i < 4; i++) v[i] = 0.0;
                    double* d64 =   (double*)d;
                    for (int i = 0; i < 4; i++) d64[i] = v[i];
                }
                else
                {
                    float*  v   =   (float*)d;
                    int     n   =   sscanf(s,"%f %f %f %f",&v[0],&v[1],&v[2],&v[3]);
                    for (int i = n; i < 4; i++) v[i] = 0.0f;
                }
            }
            else if (is("quatf"))
            {
                float*  v   =   (float*)d;
                int     n   =   sscanf(s,"%f %f %f %f",&v[0],&v[1],&v[2],&v[3]);
                for (int i = n; i < 4; i++) v[i] = 0.0f;
            }
            else if (is("string"))
            {
                /// 字符串字段走 readText 直接取文本, 这里只做定长截断兜底
                memcpy(d,s,std::min<size_t>(len,text.size()));
            }
            else if (is("ref"))
            {
                /// 对象引用: UUID 字符串 → FEUuid 16 字节
                FEUuid  id  = FEUuid::from(s);
                memcpy(d,&id,sizeof(FEUuid));
            }
            else if (is("uuid"))
            {
                /// FEUuid: UUID 字符串 → 16 字节(对象头 clsid / id)
                FEUuid  id  = FEUuid::from(s);
                memcpy(d,&id,sizeof(FEUuid));
            }
            else if (is("rgba8"))
            {
                unsigned    v[4] = {0,0,0,0};
                sscanf(s,"%u %u %u %u",&v[0],&v[1],&v[2],&v[3]);
                uint8*      u8   =   (uint8*)d;
                u8[0] = (uint8)v[0]; u8[1] = (uint8)v[1]; u8[2] = (uint8)v[2]; u8[3] = (uint8)v[3];
            }
            /// 定长元素数组: 空格分隔的可读文本, 元素个数由 len 决定
            else if (is("reals"))   return  parseFloats<double>(s,d,len);
            else if (is("floats"))  return  parseFloats<float> (s,d,len);
            else if (is("uint8s"))  return  parseInts<uint8>  (s,d,len);
            else if (is("uint16s")) return  parseInts<uint16> (s,d,len);
            else if (is("uint32s")) return  parseInts<uint32> (s,d,len);
            else if (is("int32s"))  return  parseInts<int32>  (s,d,len);
            else if (is("base64"))
            {
                /// Base64 文本 → 原始字节, 与 Writer 的 base64 分支对应
                return  FEBuffer::fromBase64(text,(uint8*)d,size_t(len)) == len;
            }
            else if (is("hex"))
            {
                /// 十六进制文本 → 原始字节, 与 Writer 的 hex 分支对应
                return  FEBuffer::fromHexString(text,(uint8*)d,size_t(len)) == len;
            }
            else if (is("buffer"))
            {
                /// 十进制文本(逗号/空白分隔) → 原始字节, 与 Writer 的 buffer 分支对应
                return  FEBuffer::fromString(text,(uint8*)d,size_t(len)) == len;
            }
            else
            {
                /// 与 Writer 的默认分支对称: 未知类型统一按 Base64 文本还原
                return  FEBuffer::fromBase64(text,(uint8*)d,size_t(len)) == len;
            }

            return  true;
        }

    private:
        /// <summary>
        /// 解析空格分隔的整数数组(元素个数由目标字节长度决定)
        /// </summary>
        /// <typeparam name="T">整数元素类型</typeparam>
        /// <param name="s">文本起始地址</param>
        /// <param name="dst">目标缓冲</param>
        /// <param name="len">目标缓冲字节长度</param>
        /// <returns>true 表示全部元素解析成功</returns>
        template<class T>
        static  bool    parseInts(const char* s,void* dst,uint64 len)
        {
            T*              p   =   (T*)dst;
            const   size_t  n   =   size_t(len / sizeof(T));
            for (size_t i = 0; i < n; ++i)
            {
                char*   end =   nullptr;
                const   long long   v   =   strtoll(s,&end,10);
                if (end == s)
                    return  false;
                p[i]    =   T(v);
                s       =   end;
            }
            return  true;
        }
        /// <summary>
        /// 解析空格分隔的浮点数组(元素个数由目标字节长度决定)
        /// </summary>
        /// <typeparam name="T">浮点元素类型</typeparam>
        /// <param name="s">文本起始地址</param>
        /// <param name="dst">目标缓冲</param>
        /// <param name="len">目标缓冲字节长度</param>
        /// <returns>true 表示全部元素解析成功</returns>
        template<class T>
        static  bool    parseFloats(const char* s,void* dst,uint64 len)
        {
            T*              p   =   (T*)dst;
            const   size_t  n   =   size_t(len / sizeof(T));
            for (size_t i = 0; i < n; ++i)
            {
                char*   end =   nullptr;
                const   double  v   =   strtod(s,&end);
                if (end == s)
                    return  false;
                p[i]    =   T(v);
                s       =   end;
            }
            return  true;
        }

    protected:
        XMLNode*                    _parent;    ///< 当前处理的父 DOM 节点
        uint64                      _pos;       ///< 模拟游标位置
        std::vector<XMLNode*>       _parents;   ///< beginTag 进入前的父节点栈, endTag 时逐层恢复
        std::map<XMLNode*,XMLNode*> _lastChild; ///< 每个父节点最近进入的对象子节点, 用于顺序取下一个
    };

    using   FEXMLReaderPtr  =   SharedPtr<FEXMLReader>;
}
