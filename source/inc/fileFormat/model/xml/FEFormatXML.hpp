#pragma     once

#include    "../../../FEFileFormat.hpp"

namespace   FE
{
    /// <summary>
    /// FE 模型 XML 文件格式描述:声明 .mxml 加载器的扩展名、版本、类型与读写模式。
    /// 前缀 m 表示模型,便于后续增加其他用途的 XML 格式
    /// </summary>
    class   FEFormatXML
    {
    public:
        /// <summary>
        /// 构造模型 XML 格式描述表,按给定加载器 CLSId 填充扩展名/版本/类型/读写模式
        /// </summary>
        /// <param name="id">加载器或写出器的 CLSId</param>
        /// <returns>仅包含一个模型 XML 格式项的格式数组</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmt(".mxml","1.0.0.0","FE XML Format!");
            fmt._loaderId   =   id;
            fmt._type       =   FEFileFormat::DT_Model;
            fmt._mode       =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;
            return  {fmt};
        }
    };
}
