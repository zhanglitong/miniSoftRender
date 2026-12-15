#pragma     once
#include    "../../../FEFileFormat.hpp"

namespace   FE
{
    /// <summary>
    /// STEP 格式注册器:向文件格式表登记 .step(AP203 faceted BREP)模型格式
    /// </summary>
    class   FESTEPFormat
    {
    public:
        /// <summary>
        /// 生成写出器支持的格式列表(.step,支持文件/内存两种模式)
        /// </summary>
        /// <param name="id">写出器类的 UUID</param>
        /// <returns>格式描述数组</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmt(".step","1.0.0.0","STEP AP203 faceted Format!");
            fmt._loaderId   =   id;
            fmt._type       =   FEFileFormat::DT_Model;
            fmt._mode       =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            return  {fmt};
        }
    };
}
