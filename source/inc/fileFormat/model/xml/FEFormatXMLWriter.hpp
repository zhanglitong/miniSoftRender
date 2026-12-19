#pragma     once

#include    <cstdio>
#include    <filesystem>
#include    <fstream>
#include    <sstream>
#include    <string>

#include    "../../../FEEntryList.hpp"
#include    "../../../FEStreamWriter.hpp"
#include    "../../../stream/FEXMLWriter.hpp"
#include    "FEFormatXML.hpp"
#include    "../fepj/FEFormatFepjWriter.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatXMLWriter,"{0EAF693E-09CA-4591-8DF8-3ADDA1A30097}");

    /// <summary>
    /// XML 格式写出器:把对象集合写成完全明文的 .mxml 场景文件。
    /// 写出流程与 fepj 二进制链路完全一致(依赖对象在前、入口对象在后、最后写 FEEntryList),
    /// 区别只在介质: 由 FEXMLWriter 把每个对象写成 DOM 节点, 再整体渲染成文本。
    /// 字段布局由各类型的 serializeTraits 决定, 本类不感知具体对象结构。
    /// </summary>
    class   FEFormatXMLWriter :public FEStreamWriter
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatXMLWriter)
    public:
        /// <summary>
        /// 构造写出器并绑定所属上下文
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatXMLWriter(FEContext& ctx)
            :FEStreamWriter(ctx)
        {}
        /// <summary>
        /// 拷贝构造,仅复制基类写出器状态
        /// </summary>
        /// <param name="other">源写出器</param>
        FEFormatXMLWriter(const FEFormatXMLWriter& other)
            :FEStreamWriter(other)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>组件支持的格式数组</returns>
        virtual Formats formats() const override
        {
            return  FEFormatXML::formats(classId());
        }
        /// <summary>
        /// 写文件:生成明文文本后写入目标路径。
        /// 先写临时文件再改名, 避免写出中途失败留下半个文件
        /// </summary>
        /// <param name="objects">待写出的根对象列表</param>
        /// <param name="filePathName">目标文件路径</param>
        /// <returns>true 表示写入成功</returns>
        virtual bool    writeFile(const Objects&objects,const String& filePathName) override
        {
            String  text;
            if (!buildText(objects,text))
                return  false;

            String          tmp     =   filePathName;
                            tmp     +=  ".tmp";
            std::ofstream   stream(tmp.c_str(),std::ios::binary | std::ios::trunc);
            if (!stream.is_open())
            {
                LOG_ERR("xml: cannot open %s for write",tmp.c_str());
                return  false;
            }
            stream.write(text.data(),std::streamsize(text.size()));
            stream.flush();
            const   bool    ok  =   stream.good();
            stream.close();
            if (!ok)
            {
                LOG_ERR("xml: write %s failed",tmp.c_str());
                return  false;
            }
            std::error_code ec;
            std::filesystem::remove(filePathName.c_str(),ec);
            std::filesystem::rename(tmp.c_str(),filePathName.c_str(),ec);
            if (ec)
            {
                LOG_ERR("xml: rename %s -> %s failed: %s",tmp.c_str(),filePathName.c_str(),ec.message().c_str());
                return  false;
            }
            setProgress(1.0);
            return  true;
        }
        /// <summary>
        /// 写内存/虚拟写入器:把渲染好的明文文本整体交给目标写入器
        /// </summary>
        /// <param name="objects">待写出的根对象列表</param>
        /// <param name="writer">目标写入器</param>
        /// <returns>true 表示文本已全部写入</returns>
        virtual bool    writeBuffer(const Objects&objects,FEWriter& writer) override
        {
            String  text;
            if (!buildText(objects,text))
                return  false;
            const   uint64  nWrite  =   writer.writeBuffer(text.data(),uint64(text.size()));
            setProgress(1.0);
            return  nWrite == uint64(text.size());
        }
        /// <summary>
        /// 进度通知
        /// </summary>
        /// <param name="val">当前进度(0~1)</param>
        virtual void    onProgress(real val)
        {
            printf("progress:%lf\n", val * 100.0);
        }
    public:
        /// <summary>
        /// 静态注册入口:返回本写出器支持的格式表
        /// </summary>
        /// <returns>仅包含 XML 格式项的格式数组</returns>
        static  Formats formatList()
        {
            return  FEFormatXML::formats(UUIDOF(FEFormatXMLWriter));
        }
    protected:
        /// <summary>
        /// 把对象集合序列化成明文 XML 文本。
        /// 依赖顺序复用 FEFormatFepjWriter::collectDepends(对象图拓扑的唯一真源),
        /// 保证读取端顺序解析时引用总能命中已创建的对象
        /// </summary>
        /// <param name="objects">入口对象列表</param>
        /// <param name="text">输出文本</param>
        /// <returns>true 表示至少写出了一个入口对象</returns>
        bool    buildText(const Objects& objects,String& text)
        {
            FESerializeCtx  xsCtx;
            ObjectUMap      objectMap;
            xsCtx.query =   [&](const OBJId& id,FEObject* object,FESerializeCtx::Option option)->FESerializeCtx::QResult
            {
                switch(option)
                {
                case    FESerializeCtx::O_Query:
                    {
                        auto    itr =   objectMap.find(id);
                        return  itr != objectMap.end() ? FESerializeCtx::QResult{itr->second.get(),0}
                                                       : FESerializeCtx::QResult{nullptr,0};
                    }
                case    FESerializeCtx::O_Cache:
                    objectMap[id]   =   object;
                    return  {object,0};
                default:
                    return  {};
                }
            };

            XMLDoc          doc;
            FEXMLWriter     xml(_ctx,doc);
            XMLNode*        root    =   doc.allocate_node(rapidxml::node_element,"feScene");
            root->append_attribute(doc.allocate_attribute("version","1.0.0.0"));
            doc.append_node(root);

            /// 所有对象挂到 objects 容器下, 读取端按顺序逐个还原
            const   auto    hObjects    =   xml.beginTag(FEWriter::Tag{root,"objects","objects",FEWriter::Tag::DD_ATTR});
            ObjectUSet      objectSet;
            Objects         depends;
            size_t          nEntry  =   0;
            for (auto& var : objects)
            {
                if (var == nullptr || !var->supportSerial())
                    continue;
                ++ nEntry;
                FEFormatFepjWriter::collectDepends(var,objectSet,depends);
            }
            if (nEntry == 0)
            {
                xml.endTag(hObjects);
                return  false;
            }
            uint    version =   0;
            /// 依赖写入: 列表尾部的对象最被依赖, 倒序写出保证被依赖者先落盘
            for (auto itr = depends.rbegin(); itr != depends.rend(); ++itr)
                (*itr)->serialize(xml,version,xsCtx);
            /// 入口对象
            for (auto& var : objects)
            {
                if (var != nullptr && var->supportSerial())
                    var->serialize(xml,version,xsCtx);
            }
            /// 入口列表: 与 fepj 对称, 读取端据此决定返回哪些对象
            FEEntryList     entryList(_ctx);
            for (auto& var : objects)
            {
                if (var != nullptr)
                    entryList.entryList().push_back(var);
            }
            entryList.serialize(xml,version,xsCtx);
            xml.endTag(hObjects);

            std::ostringstream  oss;
            rapidxml::print((std::ostream&)oss,doc,0);
            text    =   oss.str();
            return  !text.empty();
        }
    };
}
