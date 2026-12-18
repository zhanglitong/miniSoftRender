#pragma     once
#include    "../../../FEFileFormat.hpp"

namespace   FE
{
    /// <summary>
    /// 自研 FBX 格式注册器,登记 Autodesk FBX 二进制模型扩展名
    /// </summary>
    class   FEFbxFormat
    {
    public:
        /// <summary>
        /// 生成 FBX 读取器或写入器的格式描述
        /// </summary>
        /// <param name="id">读取器或写入器的类 UUID</param>
        /// <returns>同时支持文件与内存输入的格式列表</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    format(".fbx","1.0.0.0","Autodesk FBX Binary Format!");
            format._loaderId    =   id;
            format._type        =   FEFileFormat::DT_Model;
            format._mode        =   FEFileFormat::SM_FILE | FEFileFormat::SM_MEMORY;
            return  {format};
        }
    };
}
