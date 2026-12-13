#pragma     once
#include    "../../../FEFileFormat.hpp"

namespace   FE
{
    /// <summary>
    /// ATT 格式注册器: 向文件格式系统注册 .att/.ATT 两种扩展名的属性文件格式
    /// </summary>
    class   FEATTFomat
    {
    public:
        /// <summary>
        /// 生成 ATT 属性文件支持的格式描述数组(.att 与 .ATT 两种扩展名)
        /// </summary>
        /// <param name="id">格式所属的加载器 UUID</param>
        /// <returns>格式描述数组</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmtAtt(".att","1.0.0.0","AVEVA RVM Attribute File!");
            fmtAtt._loaderId    =   id;
            fmtAtt._type        =   FEFileFormat::DT_Attribute;
            fmtAtt._mode        =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            FEFileFormat    fmtAttUpper(".ATT","1.0.0.0","AVEVA RVM Attribute File!");
            fmtAttUpper._loaderId   =   id;
            fmtAttUpper._type       =   FEFileFormat::DT_Attribute;
            fmtAttUpper._mode       =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            return  {fmtAtt,fmtAttUpper};
        }
    };
}
