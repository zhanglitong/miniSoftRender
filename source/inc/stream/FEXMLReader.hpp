#pragma     once
#include    "../FEChunkInf.hpp"
#include    "../FEObject.h"
#include    "../FEXML.hpp"
#include    "FEReader.hpp"
#include    "FEWriter.hpp"

namespace   FE
{
    /// <summary>
    /// XML 读取器: 继承 FEReader, 把 DOM 子节点文本按 Tag.type 解析回原始字节。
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
        /// 无 Tag 的原始读取: XML Reader 里不应被调用(所有字段都走带 Tag 的重载)
        /// </summary>
        virtual uint64  readBuffer(void* data,uint64 len) override
        {
            UNUSED(data,len);
            return  len;    ///< 假装读了, 让游标语义成立
        }

        /// <summary>
        /// 带 Tag 的读取: XML Reader 的核心实现。
        /// - Tag.tag 为空 → 返回 len 但不写 dst(跳过长度前缀等二进制专有数据)
        /// - Tag.tag 非空 → 在 _parent 子节点中按 tag.tag 名查找元素, 取文本内容,
        ///   按 Tag.type 解析成原始字节写入 dst
        /// </summary>
        virtual uint64  readBuffer(void* data,uint64 len,const FEWriter::Tag& tag) override
        {
            _pos += len;
            if (tag.tag.empty())
                return  len;    ///< 二进制专有数据: 跳过

            /// 在 _parent 子元素中按名字查找(与 FEXMLWriter.writeBuffer 一一对应)
            if (_parent == nullptr)
                return  len;    ///< 无父节点: 给 dst 不写任何东西, 让调用方拿到零值

            XMLNode*    elem    =   findChild(_parent,tag.tag);
            if (elem == nullptr)
                return  len;    ///< 字段缺失: 不写 dst, 调用方拿到零值

            std::string text    =   childText(elem);
            if (text.empty())
            {
                /// ref 类型可能写成 <tag ref="{UUID}"/> 属性形式
                for (auto* a = elem->first_attribute(); a != nullptr; a = a->next_attribute())
                {
                    if (a->name_size() == 3 && strncmp(a->name(),"ref",3) == 0)
                    {
                        text.assign(a->value(),a->value_size());
                        break;
                    }
                }
            }
            if (text.empty())
                return  len;

            /// 按 Tag.type 解析文本 → 原始字节
            return  parseValue(text,tag.type,data,len) ? len : 0;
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
        /// 设置新的父节点(用于处理嵌套对象节点)
        /// </summary>
        void    setParent(XMLNode* parent) { _parent = parent; }

    private:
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
        /// 取元素的第一个数据节点(文本内容)
        /// </summary>
        static  std::string childText(XMLNode* elem)
        {
            for (auto* c = elem->first_node(); c != nullptr; c = c->next_sibling())
            {
                if (c->type() == rapidxml::node_data)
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
            const   char*   t   =   type.data();
            const   char*   s   =   text.c_str();
            char*           d   =   (char*)dst;

            if      (strcmp(t,"bool")    == 0)   (*(bool*)d)   = (strcmp(s,"true")==0 || strcmp(s,"1")==0);
            else if (strcmp(t,"int8")    == 0)   (*(int8*)d)   = (int8)atol(s);
            else if (strcmp(t,"int16")   == 0)   (*(int16*)d)  = (int16)atol(s);
            else if (strcmp(t,"int32")   == 0)   (*(int32*)d)  = (int32)atol(s);
            else if (strcmp(t,"uint8")   == 0)   (*(uint8*)d)  = (uint8)atol(s);
            else if (strcmp(t,"uint16")  == 0)   (*(uint16*)d) = (uint16)atol(s);
            else if (strcmp(t,"uint32")  == 0)   (*(uint32*)d) = (uint32)atol(s);
            else if (strcmp(t,"uint64")  == 0)   (*(uint64*)d) = (uint64)atol(s);
            else if (strcmp(t,"float")   == 0)   (*(float*)d)  = (float)atof(s);
            else if (strcmp(t,"real")    == 0)
            {
                if (len == 8)   (*(double*)d)  = atof(s);
                else            (*(float*)d)   = (float)atof(s);
            }
            else if (strcmp(t,"double")  == 0)  (*(double*)d) = atof(s);
            else if (strcmp(t,"real3")   == 0 || strcmp(t,"float3") == 0)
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
            else if (strcmp(t,"real4")   == 0)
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
            else if (strcmp(t,"quatf")   == 0)
            {
                float*  v   =   (float*)d;
                int     n   =   sscanf(s,"%f %f %f %f",&v[0],&v[1],&v[2],&v[3]);
                for (int i = n; i < 4; i++) v[i] = 0.0f;
            }
            else if (strcmp(t,"string")  == 0)
            {
                /// 调用方负责正确的长度前缀(Reader 端 readTemplate 先读 len 再读内容)
                memcpy(d,s,std::min<size_t>(len,text.size()));
            }
            else if (strcmp(t,"ref")     == 0)
            {
                /// 对象引用: UUID 字符串 → FEUuid 16 字节
                FEUuid  id  = FEUuid::from(s);
                memcpy(d,&id,sizeof(FEUuid));
            }
            else if (strcmp(t,"uuid")    == 0)
            {
                /// FEUuid: UUID 字符串 → 16 字节(对象头 clsid / id)
                FEUuid  id  = FEUuid::from(s);
                memcpy(d,&id,sizeof(FEUuid));
            }
            else if (strcmp(t,"rgba8")   == 0)
            {
                unsigned    v[4] = {0,0,0,0};
                sscanf(s,"%u %u %u %u",&v[0],&v[1],&v[2],&v[3]);
                uint8*      u8   =   (uint8*)d;
                u8[0] = (uint8)v[0]; u8[1] = (uint8)v[1]; u8[2] = (uint8)v[2]; u8[3] = (uint8)v[3];
            }
            else    return  false;   ///< 未知类型

            return  true;
        }

    protected:
        XMLNode*    _parent;    ///< 当前处理的父 DOM 节点
        uint64      _pos;       ///< 模拟游标位置
    };

    using   FEXMLReaderPtr  =   SharedPtr<FEXMLReader>;
}
