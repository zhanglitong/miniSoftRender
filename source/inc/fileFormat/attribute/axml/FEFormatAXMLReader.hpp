#pragma     once

#include    <cctype>
#include    <cstdlib>
#include    <cstring>
#include    <fstream>
#include    <functional>
#include    <sstream>
#include    <string>
#include    <unordered_map>
#include    <vector>

#include    "../../../FEStreamReader.hpp"
#include    "../../../FEXML.hpp"
#include    "../../../node/FENode.hpp"
#include    "../../../FEProperty.hpp"
#include    "../../model/xml/FESceneXml.hpp"
#include    "FEFormatAXML.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatAXMLReader,"{9D3E6B42-71C8-4F0A-A5D2-8B4C1E7F6A35}");

    /// <summary>
    /// 节点属性 XML(.axml)读取器:解析平铺节点表,按 parent UUID 重建层级,
    /// 并按节点 UUID 还原属性组件(FEProperty)及其键值。
    /// 对象登记表在多次 readFiles/readBuffers 之间复用,支持跨文件父节点引用。
    /// </summary>
    class   FEFormatAXMLReader :public FEStreamReader
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatAXMLReader)
    public:
        /// <summary>
        /// 构造读取器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatAXMLReader(FEContext& ctx)
            :FEStreamReader(ctx)
        {}
        /// <summary>
        /// 拷贝构造:对象登记表一并复制
        /// </summary>
        /// <param name="other">源读取器</param>
        FEFormatAXMLReader(const FEFormatAXMLReader& other)
            :FEStreamReader(other)
            ,_nodes(other._nodes)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>仅包含 .axml 的格式数组</returns>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 读取一个或多个 .axml 文件
        /// </summary>
        /// <param name="files">文件路径列表</param>
        /// <returns>本批文件解析出的根节点列表</returns>
        virtual Objects readFiles(const Strings& files) override
        {
            Objects result;
            for (auto& file : files)
            {
                std::ifstream   stream(file.c_str(),std::ios::binary);
                if (!stream.is_open())
                {
                    LOG_ERR("axml: cannot open %s",file.c_str());
                    continue;
                }
                std::ostringstream  buffer;
                buffer << stream.rdbuf();
                stream.close();

                auto    nodes   =   parse(_ctx,buffer.str(),_nodes);
                result.insert(result.end(),nodes.begin(),nodes.end());
            }
            setProgress(1.0);
            return  result;
        }
        /// <summary>
        /// 从内存缓冲区读取
        /// </summary>
        /// <param name="buffers">缓冲区列表</param>
        /// <returns>本批缓冲区解析出的根节点列表</returns>
        virtual Objects readBuffers(const Buffers& buffers) override
        {
            Objects result;
            for (auto var : buffers)
            {
                if (var == nullptr || var->length() == 0)
                    continue;
                const   uint8*  data    =   var->data();
                if (data == nullptr)
                    continue;
                std::string     text(reinterpret_cast<const char*>(data),size_t(var->length()));
                auto    nodes   =   parse(_ctx,text,_nodes);
                result.insert(result.end(),nodes.begin(),nodes.end());
            }
            setProgress(1.0);
            return  result;
        }
    public:
        /// <summary>
        /// 静态注册入口
        /// </summary>
        /// <returns>本读取器支持的格式表</returns>
        static  Formats formatList()
        {
            return  FEFormatAXML::formats(UUIDOF(FEFormatAXMLReader));
        }
        /// <summary>
        /// 解析一份 AXML 文本
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="text">XML 文本</param>
        /// <param name="nodes">跨文件复用的节点登记表(UUID -> 节点)</param>
        /// <returns>本次文档中的根节点列表</returns>
        static  Objects     parse(FEContext& ctx,const std::string& text,std::unordered_map<FEUuid,Node>& nodes)
        {
            Objects     result;
            if (text.empty())
                return  result;

            /// rapidxml 需要可写的以 '\0' 结尾的缓冲区
            std::string     buffer  =   text;
            buffer.push_back('\0');

            XMLDoc  doc;
            XMLNode*    root    =   nullptr;
            try
            {
                doc.parse<0>(&buffer[0]);
                root    =   doc.first_node("axml");
            }
            catch(...)
            {
                ctx.log().error("axml: parse failed, file is not a valid axml document");
                return  result;
            }
            if (root == nullptr)
            {
                ctx.log().error("axml: <axml> root element not found");
                return  result;
            }
            const   char*   version =   FESceneXml::attrOf(root,"version","");
            if (std::strcmp(version,"1") != 0)
            {
                ctx.log().error("axml: unsupported version '%s', expect '1'",version);
                return  result;
            }
            XMLNode*    nodesEle    =   root->first_node("nodes");
            if (nodesEle == nullptr)
            {
                ctx.log().error("axml: <nodes> element not found");
                return  result;
            }

            struct  Rec
            {
                FEUuid  _id;
                FEUuid  _parent;
                Node    _node;
            };
            std::vector<Rec>    recs;
            std::unordered_map<FEUuid,size_t>   local;

            /// 阶段 1:创建节点并挂接属性组件
            for (XMLNode* ele = nodesEle->first_node("node"); ele != nullptr; ele = ele->next_sibling("node"))
            {
                FEUuid  id  =   readUuid(FESceneXml::attrOf(ele,"id",""));
                if (isZero(id))
                {
                    ctx.log().warning("axml: <node> without a valid id skipped");
                    continue;
                }
                if (local.count(id) != 0 || nodes.count(id) != 0)
                {
                    ctx.log().error("axml: duplicate node id %s skipped",id.toString().c_str());
                    continue;
                }

                Node    node    =   new FENode(ctx);
                node->setObjectId(id);
                node->setName(FESceneXml::attrOf(ele,"name",""));

                for (XMLNode* pe = ele->first_node("property"); pe != nullptr; pe = pe->next_sibling("property"))
                    attachProperty(ctx,node.get(),pe);

                local[id]   =   recs.size();
                nodes[id]   =   node;
                recs.push_back({id,readUuid(FESceneXml::attrOf(ele,"parent","")),node});
            }

            /// 阶段 2:按 parent 引用重建层级,state 防止父子成环
            std::unordered_map<FEUuid,uint8>    state;
            std::function<Node(const FEUuid&)>  resolve;
            resolve =   [&](const FEUuid& id) -> Node
            {
                auto    itr =   local.find(id);
                if (itr == local.end())
                    return  nullptr;
                uint8&  flag    =   state[id];
                if (flag == 2)
                    return  recs[itr->second]._node;
                if (flag == 1)
                {
                    ctx.log().error("axml: parent cycle detected at node %s",id.toString().c_str());
                    return  nullptr;
                }
                flag    =   1;
                Rec&    rec =   recs[itr->second];
                if (!isZero(rec._parent) && rec._parent != rec._id)
                {
                    Node    parent  =   nullptr;
                    if (local.count(rec._parent) != 0)
                    {
                        parent  =   resolve(rec._parent);
                    }
                    else
                    {
                        auto    git =   nodes.find(rec._parent);
                        if (git != nodes.end())
                            parent  =   git->second;
                        else
                            ctx.log().warning("axml: parent %s of node %s not found, treated as root"
                                             ,rec._parent.toString().c_str()
                                             ,rec._id.toString().c_str());
                    }
                    if (parent != nullptr && parent != rec._node && !isAncestor(rec._node.get(),parent.get()))
                        parent->addChild(rec._node);
                }
                flag    =   2;
                return  rec._node;
            };
            for (auto& rec : recs)
                resolve(rec._id);

            for (auto& rec : recs)
            {
                if (rec._node->parent() == nullptr)
                    result.emplace_back(rec._node.get());
            }
            return  result;
        }
    protected:
        /// <summary>
        /// 校验 UUID 文本是否符合 {XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX} 格式
        /// (先做格式校验,避免非法文本进入底层解析触发断言)
        /// </summary>
        /// <param name="text">UUID 文本</param>
        /// <returns>true 表示格式合法</returns>
        static  bool    validUuidText(const char* text)
        {
            if (text == nullptr || std::strlen(text) != 38)
                return  false;
            if (text[0] != '{' || text[37] != '}')
                return  false;
            for (int i = 1; i < 37; ++i)
            {
                if (i == 9 || i == 14 || i == 19 || i == 24)
                {
                    if (text[i] != '-')
                        return  false;
                    continue;
                }
                if (!std::isxdigit((unsigned char)text[i]))
                    return  false;
            }
            return  true;
        }
        /// <summary>
        /// 解析 UUID 文本,失败返回零 UUID
        /// </summary>
        /// <param name="text">UUID 文本</param>
        /// <returns>解析结果,失败为零 UUID</returns>
        static  FEUuid  readUuid(const char* text)
        {
            if (!validUuidText(text))
                return  FEUuid::zero();
            bool    ok  =   false;
            FEUuid  id  =   FEUuid::from(text,&ok);
            return  ok ? id : FEUuid::zero();
        }
        /// <summary>
        /// 是否为零 UUID
        /// </summary>
        /// <param name="id">待判断的 UUID</param>
        /// <returns>true 表示全零</returns>
        static  bool    isZero(const FEUuid& id)
        {
            return  id == FEUuid::zero();
        }
        /// <summary>
        /// 判断 candidate 是否位于 node 的祖先链上(用于阻断跨文件成环)
        /// </summary>
        /// <param name="node">待挂接的子节点</param>
        /// <param name="candidate">候选父节点</param>
        /// <returns>true 表示挂接后不会成环</returns>
        static  bool    isAncestor(FENode* node,FENode* candidate)
        {
            for (FENode* cur = candidate; cur != nullptr; )
            {
                if (cur == node)
                    return  true;
                auto    parent  =   cur->parent();
                cur =   parent == nullptr ? nullptr : parent.get();
            }
            return  false;
        }
        /// <summary>
        /// 挂接一个属性组件
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="node">目标节点</param>
        /// <param name="ele">property 元素</param>
        static  void    attachProperty(FEContext& ctx,FENode* node,XMLNode* ele)
        {
            FEProperty* prop    =   new FEProperty(ctx);
            prop->setCode(FESceneXml::attrOf(ele,"code",""));

            for (XMLNode* ve = ele->first_node("value"); ve != nullptr; ve = ve->next_sibling("value"))
            {
                const   char*   name    =   FESceneXml::attrOf(ve,"name","");
                if (*name == '\0')
                {
                    ctx.log().warning("axml: value without name skipped");
                    continue;
                }
                const   char*   type    =   FESceneXml::attrOf(ve,"type","");
                if (!parseValue(ctx,prop,name,type,ve))
                    continue;
            }

            Component   com =   prop;
            node->addComponent(com);
        }
        /// <summary>
        /// 按类型解析一个 value 元素并写入属性表
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="prop">目标属性组件</param>
        /// <param name="name">属性名</param>
        /// <param name="type">类型标记</param>
        /// <param name="ele">value 元素</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    parseValue(FEContext& ctx,FEProperty* prop,const char* name,const char* type,XMLNode* ele)
        {
            const   String  key(name);
            const   std::string text    =   FESceneXml::nodeText(ele);

            if (std::strcmp(type,"int") == 0 || std::strcmp(type,"int64") == 0)
            {
                int64   val =   0;
                if (!FESceneXml::value(text.c_str(),val))
                {
                    ctx.log().warning("axml: invalid int value for '%s' skipped",name);
                    return  false;
                }
                prop->setValue(key,val);
                return  true;
            }
            if (std::strcmp(type,"real") == 0 || std::strcmp(type,"double") == 0)
            {
                real    val =   0.0;
                if (!FESceneXml::value(text.c_str(),val))
                {
                    ctx.log().warning("axml: invalid real value for '%s' skipped",name);
                    return  false;
                }
                prop->setValue(key,val);
                return  true;
            }
            if (std::strcmp(type,"string") == 0)
            {
                prop->setValue(key,text);
                return  true;
            }
            if (std::strcmp(type,"strings") == 0)
            {
                Strings     arr;
                for (XMLNode* it = ele->first_node("item"); it != nullptr; it = it->next_sibling("item"))
                    arr.push_back(FESceneXml::nodeText(it));
                prop->setValue(key,arr);
                return  true;
            }
            if (std::strcmp(type,"uint8s") == 0)
            {
                uint8s  arr;
                const   char*   cur =   text.c_str();
                while (*cur != '\0')
                {
                    while (*cur == ' ' || *cur == '\t' || *cur == '\r' || *cur == '\n')
                        ++  cur;
                    if (*cur == '\0')
                        break;
                    char*   end =   nullptr;
                    unsigned long   v   =   std::strtoul(cur,&end,10);
                    if (end == cur || v > 255)
                    {
                        ctx.log().warning("axml: invalid uint8s value for '%s' skipped",name);
                        return  false;
                    }
                    arr.push_back(uint8(v));
                    cur =   end;
                }
                prop->setValue(key,arr);
                return  true;
            }
            if (std::strcmp(type,"reals") == 0)
            {
                reals   arr;
                const   char*   cur =   text.c_str();
                while (*cur != '\0')
                {
                    while (*cur == ' ' || *cur == '\t' || *cur == '\r' || *cur == '\n')
                        ++  cur;
                    if (*cur == '\0')
                        break;
                    char*   end =   nullptr;
                    double  v   =   std::strtod(cur,&end);
                    if (end == cur)
                    {
                        ctx.log().warning("axml: invalid reals value for '%s' skipped",name);
                        return  false;
                    }
                    arr.push_back(v);
                    cur =   end;
                }
                prop->setValue(key,arr);
                return  true;
            }
            if (std::strcmp(type,"rgba8") == 0)
            {
                Rgba8   val;
                if (!FESceneXml::value(text.c_str(),val))
                {
                    ctx.log().warning("axml: invalid rgba8 value for '%s' skipped",name);
                    return  false;
                }
                prop->setValue(key,val);
                return  true;
            }
            if (std::strcmp(type,"uuid") == 0)
            {
                FEUuid  val =   readUuid(text.c_str());
                if (isZero(val))
                {
                    ctx.log().warning("axml: invalid uuid value for '%s' skipped",name);
                    return  false;
                }
                prop->setValue(key,val);
                return  true;
            }

            ctx.log().warning("axml: unknown value type '%s' for '%s' skipped",type,name);
            return  false;
        }
    protected:
        /// <summary>
        /// 节点登记表:UUID -> 已创建节点,支持跨文件父引用
        /// </summary>
        std::unordered_map<FEUuid,Node>     _nodes;
    };
}
