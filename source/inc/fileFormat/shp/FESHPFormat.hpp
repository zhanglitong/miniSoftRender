#pragma     once
#include    "../../FEFileFormat.hpp"

namespace   FE
{
    /// <summary>
    /// ESRI Shapefile 格式声明。
    /// .shp 主文件 + .dbf 属性 + .prj 坐标系 + .cpg 代码页必须位于同一目录,
    /// 因此只支持文件模式(SM_FILE),不支持从内存缓冲区整体加载。
    /// </summary>
    class   FESHPFormat
    {
    public:
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmtShp(".shp","1.0.0.0","ESRI Shapefile!");
            fmtShp._loaderId    =   id;
            fmtShp._type        =   FEFileFormat::DT_Feature;
            fmtShp._mode        =   FEFileFormat::SM_FILE;

            FEFileFormat    fmtShpUpper(".SHP","1.0.0.0","ESRI Shapefile!");
            fmtShpUpper._loaderId   =   id;
            fmtShpUpper._type       =   FEFileFormat::DT_Feature;
            fmtShpUpper._mode       =   FEFileFormat::SM_FILE;

            return  {fmtShp,fmtShpUpper};
        }
    };
}
