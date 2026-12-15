#pragma     once

#include    <cstdio>
#include    <fstream>
#include    <functional>
#include    <unordered_set>
#include    <vector>

#include    "../../../FEStreamWriter.hpp"
#include    "../../../node/FENode.hpp"
#include    "../../../FEProperty.hpp"
#include    "../../model/xml/FESceneXml.hpp"
#include    "FEFormatAXML.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatAXMLWriter,"{5B0C2E1A-9F4D-4A6B-8C71-2D5E9F3A7B10}");

    /// <summary>
    /// 节点属性 XML(.axml)写出器:接收节点列表,递归收集全部子孙节点,
    /// 以平铺方式输出每个节点的 UUID、名称、父节点 UUID 与属性组件,
    /// 层级关系由 parent 属性在导入时还原
    /// </summary>
    class   FEFormatAXMLWriter :public FEStreamWriter
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatAXMLWriter)
    public:
        /// <summary>
        /// 构造写出器并绑定引擎上下文
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatAXMLWriter(FEContext& ctx)
            :FEStreamWriter(ctx)
        {}
        /// <summary>
        /// 拷贝构造,仅复制基类写出器状态
        /// </summary>
        /// <param name="other">源写出器</param>
        FEFormatAXMLWriter(const FEFormatAXMLWriter& other)
            :FEStreamWriter(other)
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
        /// 写出到一个或多个目标文件(内容相同)
        /// </summary>
        /// <param name="ojects">根节点列表</param>
        /// <param name="filePathName">目标文件路径</param>
        /// <returns>true 表示写入成功</returns>
        virtual bool    writeFile(const Objects&ojects,const String& filePathName) override
        {
            const   String  text    =   build(_ctx,ojects);
            std::ofstream   stream(filePathName.c_str(),std::ios::binary | std::ios::trunc);
            if (!stream.is_open())
            {
                LOG_ERR("axml: cannot open %s for write",filePathName.c_str());
                return  false;
            }
            stream.write(text.data(),std::streamsize(text.size()));
            stream.flush();
            const   bool    ok  =   stream.good();
            stream.close();
            setProgress(1.0);
            return  ok;
        }
        /// <summary>
        /// 写出到内存/虚拟写入器
        /// </summary>
        /// <param name="ojects">根节点列表</param>
        /// <param name="writer">目标写入器</param>
        /// <returns>true 表示全部字节写入成功</returns>
        virtual bool    writeBuffer(const Objects&ojects,FEWriter& writer) override
        {
            const   String  text    =   build(_ctx,ojects);
            const   uint64  nWrite  =   writer.writeBuffer(text.data(),uint64(text.size()));
            setProgress(1.0);
            return  nWrite == uint64(text.size());
        }
        /// <summary>
        /// 进度回调
        /// </summary>
        /// <param name="val">当前进度(0~1)</param>
        virtual void    onProgress(real val)
        {
            printf("progress:%lf\n", val * 100.0);
        }
    public:
        /// <summary>
        /// 静态注册入口
        /// </summary>
        /// <returns>本写出器支持的格式表</returns>
        static  Formats formatList()
        {
            return  FEFormatAXML::formats(UUIDOF(FEFormatAXMLWriter));
        }
        /// <summary>
        /// 递归收集节点并生成平铺的 AXML 文本
        /// </summary>
        /// <param name="ctx">引擎上下文(当前未使用,保留日志扩展点)</param>
        /// <param name="objects">根节点列表</param>
        /// <returns>完整 XML 文本</returns>
        static  String  build(FEContext& ctx,const Objects& objects)
        {
            struct  FlatNode
            {
                Node        _node;
                FEUuid      _parent;
            };
            std::vector<FlatNode>   flat;
            std::unordered_set<FEUuid>  visited;

            /// 递归收集:同一节点在多个根下出现时只保留首次
            std::function<void(const Node&,int)>    walk;
            walk    =   [&](const Node& node,int depth)
            {
                if (node == nullptr)
                    return;
                if (depth > 4096)
                {
                    ctx.log().error("axml: node tree too deep, export truncated");
                    return;
                }
                if (!visited.insert(node->objectId()).second)
                    return;
                flat.push_back({node,FEUuid::zero()});
                for (auto& child : node->children())
                    walk(child,depth + 1);
            };
            for (auto& object : objects)
            {
                /// Objects 以 const 暴露,导出只读访问,内部递归需要节点指针
                FENode* node = const_cast<FENode*>(dynamic_cast<const FENode*>(object.get()));
                if (node == nullptr)
                {
                    ctx.log().warning("axml: non-node object skipped during export");
                    continue;
                }
                walk(node,0);
            }

            /// 父节点不在本次导出集合内时按根节点处理,避免悬空引用
            std::unordered_set<FEUuid>  exported;
            for (auto& var : flat)
                exported.insert(var._node->objectId());
            for (auto& var : flat)
            {
                auto    parent  =   var._node->parent();
                if (parent == nullptr)
                    continue;
                const   FEUuid  pid =   parent->objectId();
                if (exported.count(pid))
                    var._parent    =   pid;
            }

            std::string out;
            out += "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n";
            out += "<!-- FE node attribute document: flat node list, hierarchy restored by parent UUID -->\n";
            out += "<axml version=\"1\">\n";
            out += "  <nodes>\n";
            for (auto& var : flat)
            {
                out += "    <node id=\"";
                out += var._node->objectId().toString();
                out += "\" name=\"";
                FESceneXml::escape(out,var._node->name());
                out += "\" parent=\"";
                if (!isZero(var._parent))
                    out += var._parent.toString();
                out += "\">\n";
                for (auto& com : var._node->components())
                {
                    FEProperty* prop = const_cast<FEProperty*>(dynamic_cast<const FEProperty*>(com.get()));
                    if (prop == nullptr)
                        continue;
                    out += "      <property code=\"";
                    FESceneXml::escape(out,prop->code().c_str());
                    out += "\">\n";
                    for (auto& kv : prop->values().data())
                    {
                        if (!kv.second.isValid())
                            continue;
                        writeValue(out,kv.first,kv.second.value());
                    }
                    out += "      </property>\n";
                }
                out += "    </node>\n";
            }
            out += "  </nodes>\n";
            out += "</axml>\n";
            return  out;
        }
    protected:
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
        /// 按属性值类型写出一个 value 元素
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="name">属性名</param>
        /// <param name="value">属性值</param>
        static  void    writeValue(std::string& out,const String& name,const FEProperty::Value& value)
        {
            std::string     head    =   "        <value name=\"";
            FESceneXml::escape(head,name.c_str());
            switch (value.index())
            {
            case 1:
                head += "\" type=\"int\">";
                FESceneXml::value(head,std::get<int64>(value));
                head += "</value>\n";
                out += head;
                break;
            case 2:
                head += "\" type=\"real\">";
                FESceneXml::value(head,std::get<double>(value));
                head += "</value>\n";
                out += head;
                break;
            case 3:
                head += "\" type=\"string\">";
                FESceneXml::escape(head,std::get<String>(value).c_str());
                head += "</value>\n";
                out += head;
                break;
            case 4:
                head += "\" type=\"strings\">\n";
                out += head;
                for (auto& item : std::get<Strings>(value))
                {
                    out += "          <item>";
                    FESceneXml::escape(out,item.c_str());
                    out += "</item>\n";
                }
                out += "        </value>\n";
                break;
            case 5:
                head += "\" type=\"uint8s\">";
                for (size_t i = 0; i < std::get<uint8s>(value).size(); ++i)
                {
                    if (i != 0)
                        head += ' ';
                    FESceneXml::value(head,uint32(std::get<uint8s>(value)[i]));
                }
                head += "</value>\n";
                out += head;
                break;
            case 6:
                head += "\" type=\"reals\">";
                for (size_t i = 0; i < std::get<reals>(value).size(); ++i)
                {
                    if (i != 0)
                        head += ' ';
                    FESceneXml::value(head,std::get<reals>(value)[i]);
                }
                head += "</value>\n";
                out += head;
                break;
            case 7:
                head += "\" type=\"rgba8\">";
                FESceneXml::value(head,std::get<Rgba8>(value));
                head += "</value>\n";
                out += head;
                break;
            case 8:
                head += "\" type=\"uuid\">";
                head += std::get<FEUuid>(value).toString();
                head += "</value>\n";
                out += head;
                break;
            default:
                break;
            }
        }
    };
}
