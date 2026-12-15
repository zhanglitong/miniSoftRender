#pragma     once
#include    "../../../FEFileFormat.hpp"

namespace   FE
{
    /// <summary>
    /// 3D Tiles 倾斜摄影数据格式(tileset.json + glb 瓦片)
    /// </summary>
    class   FETilesFormat
    {
    public:
        /// <summary>
        /// 返回 3D Tiles 格式注册项。
        /// 数据本体是 tileset.json,但为避免占用通用 .json 扩展名,
        /// 这里注册专属扩展名并在加载时校验根节点结构。
        /// </summary>
        /// <param name="id">加载器 CLSId, 写入格式项的 _loaderId</param>
        /// <returns>3D Tiles 格式项列表</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmtTiles(".3dtiles","1.0.0.0","3D Tiles Dataset!");
            fmtTiles._loaderId  =   id;
            fmtTiles._type      =   FEFileFormat::DT_Model;
            fmtTiles._mode      =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            FEFileFormat    fmtTile(".3dtile","1.0.0.0","3D Tiles Dataset!");
            fmtTile._loaderId   =   id;
            fmtTile._type       =   FEFileFormat::DT_Model;
            fmtTile._mode       =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            FEFileFormat    fmtTileset(".tileset","1.0.0.0","3D Tiles Dataset!");
            fmtTileset._loaderId    =   id;
            fmtTileset._type        =   FEFileFormat::DT_Model;
            fmtTileset._mode        =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            return  {fmtTiles,fmtTile,fmtTileset};
        }
    };
}
