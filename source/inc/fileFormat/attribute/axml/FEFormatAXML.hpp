#pragma     once

#include    "../../../FEFileFormat.hpp"

namespace   FE
{
    /// <summary>
    /// 节点属性 XML 文件格式描述:扩展名 .axml,内部为标准 XML 文本。
    /// 用于导出/导入节点层级与节点上的属性组件(FEProperty),
    /// 资源类型归入属性类(DT_Attribute),与模型/点云等格式互不影响
    /// </summary>
    class   FEFormatAXML
    {
    public:
        /// <summary>
        /// 构造节点属性 XML 格式描述表
        /// </summary>
        /// <param name="id">加载器或写出器的 CLSId</param>
        /// <returns>仅包含一个 .axml 格式项的格式数组</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmt(".axml","1.0.0.0","FE Node Attribute XML!");
            fmt._loaderId   =   id;
            fmt._type       =   FEFileFormat::DT_Attribute;
            fmt._mode       =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;
            return  {fmt};
        }
    };
}
