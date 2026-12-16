#pragma     once

#include    <cstdint>
#include    <memory>
#include    <string>
#include    <vector>

#include    "FEGisTypes.hpp"

namespace   FE
{
    class   FETilePackage;
    class   FEContext;

    /// <summary>
    /// GIS 瓦片数据源抽象:只负责判断瓦片是否存在并读取原始字节。
    /// 影像源为 .fepk 包(返回 png/jpg 原始字节),DEM 源为目录(返回 gzip 压缩的 .terrain)。
    /// </summary>
    class   FEGisTileSource
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        FEGisTileSource()   =   default;
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGisTileSource()  =   default;
        /// <summary>
        /// 打开数据源
        /// </summary>
        /// <param name="error">失败原因</param>
        /// <returns>是否成功</returns>
        virtual bool    open(String& error)    =   0;
        /// <summary>
        /// 判断指定瓦片是否存在数据
        /// </summary>
        /// <param name="id">瓦片编号</param>
        /// <returns>是否存在</returns>
        virtual bool    hasTile(const GisTileId& id)    =   0;
        /// <summary>
        /// 读取瓦片原始字节
        /// </summary>
        /// <param name="id">瓦片编号</param>
        /// <param name="bytes">输出字节</param>
        /// <returns>是否读取成功</returns>
        virtual bool    readTile(const GisTileId& id,std::vector<uint8>& bytes)   =   0;
        /// <summary>
        /// 数据类型描述(调试用)
        /// </summary>
        /// <returns>数据源描述文本</returns>
        virtual String  info() const    =   0;
        /// <summary>
        /// 最小级别
        /// </summary>
        /// <returns>最小可用级别</returns>
        virtual int32   minLevel() const    =   0;
        /// <summary>
        /// 最大级别
        /// </summary>
        /// <returns>最大可用级别</returns>
        virtual int32   maxLevel() const    =   0;
    };
    /// <summary>
    /// 数据源智能指针
    /// </summary>
    using   GisTileSourcePtr    =   std::shared_ptr<FEGisTileSource>;

    /// <summary>
    /// 创建 fepk 影像瓦片源
    /// </summary>
    /// <param name="fileName">.fepk 文件路径</param>
    /// <param name="error">失败原因</param>
    /// <returns>数据源,失败为空</returns>
    GisTileSourcePtr    gisCreateFepkSource(FEContext& ctx,const String& fileName,String& error);

    /// <summary>
    /// 创建目录 DEM 瓦片源(.terrain 文件,路径 {lev}/{col}/{row}.terrain)
    /// </summary>
    /// <param name="dir">根目录</param>
    /// <param name="error">失败原因</param>
    /// <returns>数据源,失败为空</returns>
    GisTileSourcePtr    gisCreateTerrainSource(FEContext& ctx,const String& dir,String& error);

    /// <summary>
    /// 解码 .terrain:gzip 解压 → 65x65 int16 → 米制高度(行序与文件一致,北在上)
    /// </summary>
    /// <param name="raw">文件原始字节</param>
    /// <param name="size">输出的边长(通常 65)</param>
    /// <param name="heights">输出的高度(行主序,北在上)</param>
    /// <param name="scale">原始值比例</param>
    /// <param name="bias">原始值偏移</param>
    /// <returns>是否解码成功</returns>
    bool    gisDecodeTerrain(const std::vector<uint8>& raw,int32& size,std::vector<float>& heights,
                             real scale,real bias);

    /// <summary>
    /// gzip 解压(gzip 头部 + 单个 DEFLATE 流)
    /// </summary>
    /// <param name="src">输入字节</param>
    /// <param name="size">输入长度</param>
    /// <param name="out">输出解压字节</param>
    /// <returns>是否成功</returns>
    bool    gisGunzip(const uint8* src,size_t size,std::vector<uint8>& out);
}
