#pragma     once

#include    <cstdio>
#include    <fstream>
#include    <iterator>
#include    <sstream>
#include    <string>

#include    "../../../FEEntryList.hpp"
#include    "../../../FEObjectHelper.hpp"
#include    "../../../FEStreamReader.hpp"
#include    "../../../stream/FEXMLReader.hpp"
#include    "FEFormatXML.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatXMLReader,"{B7A88898-CC51-4280-B109-8B41E831AFA4}");

    /// <summary>
    /// XML 格式读取器:从明文 .mxml 场景文件或内存缓冲区还原对象。
    /// 解析流程与 fepj 对称: 顺序读取 &lt;objects&gt; 下的每个对象节点,
    /// 依赖对象先于入口对象出现, 因此引用总能命中已创建对象;
    /// 最后按 FEEntryList 决定返回哪些入口对象。
    /// 对象登记表在多次 readFiles/readBuffers 调用之间复用, 跨文件引用也能解析。
    /// </summary>
    class   FEFormatXMLReader :public FEStreamReader
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatXMLReader)
    public:
        /// <summary>
        /// 构造读取器并绑定所属上下文
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatXMLReader(FEContext& ctx)
            :FEStreamReader(ctx)
        {}
        /// <summary>
        /// 拷贝构造:对象登记表一并复制,保证拷贝后仍可解析已有引用
        /// </summary>
        /// <param name="other">源读取器</param>
        FEFormatXMLReader(const FEFormatXMLReader& other)
            :FEStreamReader(other)
            ,_objects(other._objects)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>组件支持的格式数组</returns>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 加载一个或多个明文场景文件
        /// </summary>
        /// <param name="files">待加载的文件路径列表</param>
        /// <returns>入口对象列表</returns>
        virtual Objects readFiles(const Strings& files) override
        {
            Objects         result;
            FESerializeCtx  xsCtx;
            prepare(xsCtx);
            for (auto& file : files)
            {
                if (isCanceled())
                {
                    LOG_INF("xml: task canceled, stop before %s",file.c_str());
                    break;
                }
                std::ifstream   stream(file.c_str(),std::ios::binary);
                if (!stream.is_open())
                {
                    LOG_ERR("xml: cannot open %s",file.c_str());
                    continue;
                }
                /// rapidxml 原地解析, 文本缓冲必须比 DOM 活得久
                String  text;
                text.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
                stream.close();
                auto    temp    =   readText(text,xsCtx);
                result.insert(result.end(),temp.begin(),temp.end());
            }
            finish(xsCtx);
            return  result;
        }
        /// <summary>
        /// 从内存缓冲区读取对象
        /// </summary>
        /// <param name="buffers">待解析的内存缓冲区列表</param>
        /// <returns>各缓冲区入口对象的汇总列表</returns>
        virtual Objects readBuffers(const Buffers& buffers) override
        {
            Objects         result;
            FESerializeCtx  xsCtx;
            prepare(xsCtx);
            for (auto var : buffers)
            {
                if (var == nullptr || isCanceled())
                    continue;
                String  text(reinterpret_cast<const char*>(var->data()),size_t(var->length()));
                auto    temp    =   readText(text,xsCtx);
                result.insert(result.end(),temp.begin(),temp.end());
            }
            finish(xsCtx);
            return  result;
        }
    public:
        /// <summary>
        /// 静态注册入口:返回本读取器支持的格式表
        /// </summary>
        /// <returns>仅包含 XML 格式项的格式数组</returns>
        static  Formats formatList()
        {
            return  FEFormatXML::formats(UUIDOF(FEFormatXMLReader));
        }
    protected:
        /// <summary>
        /// 注册反序列化上下文的查询回调: 按 id 在登记表中查对象, 读到对象时登记
        /// </summary>
        /// <param name="xsCtx">反序列化上下文</param>
        void    prepare(FESerializeCtx& xsCtx)
        {
            xsCtx.query =   [this](const OBJId& id,FEObject* object,FESerializeCtx::Option option)->FESerializeCtx::QResult
            {
                switch(option)
                {
                case    FESerializeCtx::O_Query:
                    {
                        auto    itr =   _objects.find(id);
                        return  itr != _objects.end() ? FESerializeCtx::QResult{itr->second.get(),0}
                                                      : FESerializeCtx::QResult{nullptr,0};
                    }
                case    FESerializeCtx::O_Cache:
                    _objects[id]    =   object;
                    return  {object,0};
                case    FESerializeCtx::O_Progress:
                    return  {(FEProgress*)this,0};
                default:
                    return  {};
                }
            };
            xsCtx.reserve   =   [this](size_t count)
            {
                _objects.reserve(_objects.size() + count);
            };
        }
        /// <summary>
        /// 收口一次读取: 回填延迟引用并释放只服务本次读取的缓存
        /// </summary>
        /// <param name="xsCtx">反序列化上下文</param>
        void    finish(FESerializeCtx& xsCtx)
        {
            const   size_t  unresolved  =   xsCtx.resolvePending();
            if (unresolved > 0)
                LOG_WAR("xml: %zu pending reference(s) unresolved",unresolved);
            xsCtx.clearTextureCache();
            xsCtx.clearMeshCache();
            setProgress(real(1));
        }
        /// <summary>
        /// 解析一段明文 XML 文本, 顺序还原其中的对象并返回入口对象
        /// </summary>
        /// <param name="text">XML 文本, 会被解析器原地修改, 必须可写且以 '\0' 结尾</param>
        /// <param name="xsCtx">反序列化上下文</param>
        /// <returns>该文本声明的入口对象列表</returns>
        Objects readText(String& text,FESerializeCtx& xsCtx)
        {
            Objects     result;
            if (text.empty())
                return  result;
            text.push_back('\0');

            XMLDoc      doc;
            try
            {
                doc.parse<0>(&text[0]);
            }
            catch (...)
            {
                LOG_ERR("xml: text is not valid XML");
                return  result;
            }
            XMLNode*    root    =   doc.first_node("feScene");
            if (root == nullptr)
                root    =   doc.first_node();
            if (root == nullptr)
            {
                LOG_ERR("xml: no root element");
                return  result;
            }
            XMLNode*    objectsNode =   root->first_node("objects");
            if (objectsNode == nullptr)
                objectsNode =   root;

            FEXMLReader     reader(_ctx,objectsNode);
            Objects         entryLists;
            /// 先按对象元素个数确定循环次数: 单个对象读取失败时游标已经跨过该节点,
            /// 不会原地死循环
            size_t          nObject =   0;
            for (XMLNode* c = objectsNode->first_node("object"); c != nullptr; c = c->next_sibling("object"))
                ++ nObject;
            for (size_t i = 0; i < nObject; ++i)
            {
                uint    version =   0;
                Object  object  =   FEObjectHelper::readObject(_ctx,reader,version,xsCtx);
                if (object == nullptr)
                {
                    LOG_ERR("xml: object %zu read failed",i);
                    continue;
                }
                if (object->cast<FEEntryList>() != nullptr)
                    entryLists.push_back(object);
            }
            for (auto& var : entryLists)
            {
                FEEntryList*    pList   =   const_cast<FEEntryList*>(var->cast<FEEntryList>());
                if (pList == nullptr)
                    continue;
                Objects&        entries =   pList->entryList();
                result.insert(result.end(),entries.begin(),entries.end());
            }
            return  result;
        }
    protected:
        /// <summary>
        /// 对象登记表:每次进入解析的对象都会登记,供后续引用解析
        /// </summary>
        ObjectUMap  _objects;
    };
}
