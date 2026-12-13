#pragma     once

#include    <fstream>
#include    <sstream>
#include    <string>

#include    "../../../FEStreamReader.hpp"
#include    "FEFormatXML.hpp"
#include    "FESceneXmlReader.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatXMLReader,"{B7A88898-CC51-4280-B109-8B41E831AFA4}");

    /// <summary>
    /// XML 格式读取器:从明文 .mxml 场景文件或内存缓冲区还原对象。
    /// 对象登记表在多次 readFiles/readBuffers 调用之间复用,
    /// 因此跨文件的对象引用也能解析。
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
            Objects     result;
            for (auto& file : files)
            {
                std::ifstream   stream(file.c_str(),std::ios::binary);
                if (!stream.is_open())
                {
                    LOG_ERR("xml: cannot open %s",file.c_str());
                    continue;
                }
                std::ostringstream  buffer;
                buffer << stream.rdbuf();
                stream.close();

                auto    objects =   FESceneXmlReader::parse(_ctx,buffer.str(),_objects);
                result.insert(result.end(),objects.begin(),objects.end());
            }
            setProgress(1.0);
            return  result;
        }
        /// <summary>
        /// 从内存缓冲区读取对象
        /// </summary>
        /// <param name="buffers">待解析的内存缓冲区列表</param>
        /// <returns>各缓冲区入口对象的汇总列表</returns>
        virtual Objects readBuffers(const Buffers& buffers) override
        {
            Objects     result;
            for (auto var : buffers)
            {
                if (var == nullptr || var->length() == 0)
                    continue;
                const   uint8*  data    =   var->data();
                if (data == nullptr)
                    continue;
                std::string     text(reinterpret_cast<const char*>(data),size_t(var->length()));
                auto    objects =   FESceneXmlReader::parse(_ctx,text,_objects);
                result.insert(result.end(),objects.begin(),objects.end());
            }
            setProgress(1.0);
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
        /// 对象登记表:每次进入解析的对象都会登记,供后续引用解析
        /// </summary>
        FESceneXml::ObjectMap   _objects;
    };
}
