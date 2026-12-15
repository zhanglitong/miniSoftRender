#pragma     once
#include    "../../../FEFileFormat.hpp"

namespace   FE
{
    /// <summary>
    /// LAS 点云格式注册器: 声明 .las/.LAS 扩展名对应的加载器与读写模式
    /// </summary>
    class   FELASFormat
    {
    public:
        /// <summary>
        /// 构造 LAS 格式描述列表(大小写扩展名各一项)
        /// </summary>
        /// <param name="id">格式对应加载器的类 UUID</param>
        /// <returns>格式描述数组(.las 与 .LAS)</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmtLas(".las","1.0.0.0","LAS Point Cloud!");
            fmtLas._loaderId    =   id;
            fmtLas._type        =   FEFileFormat::DT_PointCloud;
            fmtLas._mode        =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            FEFileFormat    fmtLasUpper(".LAS","1.0.0.0","LAS Point Cloud!");
            fmtLasUpper._loaderId   =   id;
            fmtLasUpper._type       =   FEFileFormat::DT_PointCloud;
            fmtLasUpper._mode       =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            return  {fmtLas,fmtLasUpper};
        }
    };
}
