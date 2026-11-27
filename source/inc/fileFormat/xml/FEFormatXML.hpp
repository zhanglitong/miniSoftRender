#pragma     once

#include    "../../FEFileFormat.hpp"

namespace   FE
{
    /// <summary>
    /// FE XML 文件格式描述:声明 .xml 加载器的扩展名、版本、类型与读写模式
    /// </summary>
    class   FEFormatXML
    {
    public:
        /// <summary>
        /// 构造 XML 格式描述表,按给定加载器 CLSId 填充扩展名/版本/类型/读写模式
        /// </summary>
        /// <param name="id">加载器或写出器的 CLSId</param>
        /// <returns>仅包含一个 XML 格式项的格式数组</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmt(".xml","1.0.0.0","FE XML Format!");
            fmt._loaderId   =   id;
            fmt._type       =   FEFileFormat::DT_Model;
            fmt._mode       =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;
            return  {fmt};
        }
    };
}
