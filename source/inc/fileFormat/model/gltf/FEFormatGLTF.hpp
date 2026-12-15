#pragma     once
#include    "../../../FEFileFormat.hpp"
#include    "../../../FEWriterHelper.hpp"
#include    "../../../FEReaderHelper.hpp"

namespace   FE
{
    /// <summary>
    /// glTF 2.0 格式注册器:向文件格式表登记 .gltf(文本)与 .glb(二进制)两种模型格式
    /// </summary>
    class   FEGLTFFormat
    {
    public:
        /// <summary>
        /// 生成加载器支持的格式列表(.gltf 文本 + .glb 二进制,均支持文件/内存两种模式)
        /// </summary>
        /// <param name="id">加载器类的 UUID</param>
        /// <returns>格式描述数组</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmtText(".gltf","1.0.0.0","GLTF text Format!");
            fmtText._loaderId   =   id;
            fmtText._type       =   FEFileFormat::DT_Model;
            fmtText._mode       =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            FEFileFormat    fmtBin(".glb","1.0.0.0","GLTF binary Format!");
            fmtBin._loaderId    =   id;
            fmtBin._type        =   FEFileFormat::DT_Model;
            fmtBin._mode        =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            return  {fmtText,fmtBin};
        }
    };
}
