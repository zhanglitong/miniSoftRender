#pragma     once

#include    <fstream>
#include    <string>

#include    "../../../FEStreamWriter.hpp"
#include    "../../../FEWriterHelper.hpp"
#include    "FEFormatXML.hpp"
#include    "FESceneXmlWriter.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatXMLWriter,"{0EAF693E-09CA-4591-8DF8-3ADDA1A30097}");

    /// <summary>
    /// XML 格式写出器:把对象集合写成完全明文的 .mxml 场景文件。
    /// 节点/网格/参数化几何体/材质全部以可读文本输出,纹理只保留引用与采样参数,
    /// 不写出任何像素数据。与 fepj 二进制链路完全独立。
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
        /// 写文件:生成明文文本后直接写入目标路径
        /// </summary>
        /// <param name="ojects">待写出的根对象列表</param>
        /// <param name="filePathName">目标文件路径</param>
        /// <returns>true 表示写入成功</returns>
        virtual bool    writeFile(const Objects&ojects,const String& filePathName) override
        {
            const   String  text    =   FESceneXmlWriter::build(_ctx,ojects);
            if (text.empty())
                return  false;

            std::ofstream   stream(filePathName.c_str(),std::ios::binary | std::ios::trunc);
            if (!stream.is_open())
            {
                LOG_ERR("xml: cannot open %s for write",filePathName.c_str());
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
        /// 写内存/虚拟写入器:把明文文本交给目标写入器
        /// </summary>
        /// <param name="ojects">待写出的根对象列表</param>
        /// <param name="writer">目标写入器</param>
        /// <returns>true 表示至少写出了一个字节</returns>
        virtual bool    writeBuffer(const Objects&ojects,FEWriter& writer) override
        {
            const   String  text    =   FESceneXmlWriter::build(_ctx,ojects);
            if (text.empty())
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
    };
}
