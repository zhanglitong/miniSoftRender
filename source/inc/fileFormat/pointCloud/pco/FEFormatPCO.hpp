#pragma     once
#include    "../../../FEFileFormat.hpp"

namespace   FE
{
    /// <summary>
    /// PCO 点云八叉树格式(由 tool.las2pco 生成)
    /// </summary>
    class   FEPCOFormat
    {
    public:
        /// <summary>
        /// 返回 PCO 格式注册项(小写 .pco 与大写 .PCO 两条)
        /// </summary>
        /// <param name="id">加载器 CLSId, 写入格式项的 _loaderId</param>
        /// <returns>PCO 格式项列表</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmtPco(".pco","1.0.0.0","PCO Point Cloud!");
            fmtPco._loaderId    =   id;
            fmtPco._type        =   FEFileFormat::DT_PointCloud;
            fmtPco._mode        =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            FEFileFormat    fmtPcoUpper(".PCO","1.0.0.0","PCO Point Cloud!");
            fmtPcoUpper._loaderId   =   id;
            fmtPcoUpper._type       =   FEFileFormat::DT_PointCloud;
            fmtPcoUpper._mode       =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            return  {fmtPco,fmtPcoUpper};
        }
    };
}
