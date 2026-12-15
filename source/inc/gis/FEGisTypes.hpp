#pragma     once

#include    <cmath>
#include    <cstdint>
#include    <string>
#include    <vector>

#include    "../FEDefine.h"
#include    "../FEMath.hpp"
#include    "../FEConst.h"

namespace   FE
{
    class   FEContext;

    /// <summary>
    /// WGS84 瓦片编号:x 为列(自西向东),y 为行(自北向南),z 为级别。
    /// 行列规则与 fepk/FastEarth 一致:cols = 2^(z+1),rows = 2^z。
    /// 三个字段用位域打包进 64 位:级别 0~26(列数最多 2^27),行列各 28 位,
    /// 结构体只占 8 字节,作为 map 键与缓存键都足够且紧凑。
    /// </summary>
    struct  GisTileId
    {
        uint64  _z  :   8;      ///< 级别(0~26 可用)
        uint64  _y  :   28;     ///< 行号(0 ~ 2^27-1)
        uint64  _x  :   28;     ///< 列号(0 ~ 2^27-1)

        /// <summary>
        /// 构造空瓦片编号(位域在 C++17 下不支持默认成员初始化,这里显式清零)
        /// </summary>
        GisTileId()
            : _z(0), _y(0), _x(0)
        {}
        /// <summary>
        /// 构造指定行列级别的瓦片编号
        /// </summary>
        /// <param name="x">列号</param>
        /// <param name="y">行号</param>
        /// <param name="z">级别</param>
        GisTileId(uint64 x,uint64 y,uint64 z)
            : _x(x), _y(y), _z(z)
        {}
        /// <summary>
        /// 严格弱序:级别优先,其次行,最后列
        /// </summary>
        /// <param name="other">对比对象</param>
        /// <returns>是否小于</returns>
        bool    operator < (const GisTileId& other) const
        {
            if (_z != other._z) return  _z < other._z;
            if (_y != other._y) return  _y < other._y;
            return  _x < other._x;
        }
        /// <summary>
        /// 相等比较
        /// </summary>
        /// <param name="other">对比对象</param>
        /// <returns>行列级别是否完全一致</returns>
        bool    operator == (const GisTileId& other) const
        {
            return  _x == other._x && _y == other._y && _z == other._z;
        }
        /// <summary>
        /// 不等比较
        /// </summary>
        /// <param name="other">对比对象</param>
        /// <returns>行列级别是否存在差异</returns>
        bool    operator != (const GisTileId& other) const
        {
            return  !(*this == other);
        }
    };
    static_assert(sizeof(GisTileId) == 8,"GisTileId 应打包为 8 字节");

    /// <summary>
    /// 经纬度范围(单位:弧度)
    /// </summary>
    struct  GisBounds
    {
        real    _lonMin =   real(-PI);      ///< 西边界
        real    _latMin =   real(-HALF_PI); ///< 南边界
        real    _lonMax =   real(PI);       ///< 东边界
        real    _latMax =   real(HALF_PI);  ///< 北边界
    };

    /// <summary>
    /// 视图配置(view 节点)
    /// </summary>
    struct  GisViewConfig
    {
        /// <summary>
        /// 视图模式:3d(球体)/ 2d(正射俯视)/ 25d(倾斜俯视)
        /// </summary>
        String      _mode       =   "3d";
        /// <summary>
        /// 初始视角:经度(度)、纬度(度)、视点高度(米)
        /// </summary>
        real3       _home       =   real3(116.0,40.0,12000000.0);
        /// <summary>
        /// 允许的最小/最大加载级别
        /// </summary>
        int32       _minLevel   =   0;
        int32       _maxLevel   =   99;
    };

    /// <summary>
    /// 图层配置(layers[i])
    /// </summary>
    struct  GisLayerConfig
    {
        /// <summary>
        /// 图层类型:image(影像) / dem(高程)
        /// </summary>
        String      _type       =   "image";
        /// <summary>
        /// 图层名称(调试用)
        /// </summary>
        String      _name;
        /// <summary>
        /// 数据源:fepk 影像文件,或 DEM 瓦片目录
        /// </summary>
        String      _source;
        /// <summary>
        /// DEM 原始值到米的比例与偏移:height = raw * scale + bias
        /// </summary>
        real        _heightScale=   0.2;
        real        _heightBias =   -1000.0;
    };

    /// <summary>
    /// 贴地配置(drape 节点)
    /// </summary>
    struct  GisDrapeConfig
    {
        /// <summary>
        /// 贴地模式:none / terrain(在terrain表面绘制经纬网格)
        /// </summary>
        String      _mode       =   "none";
        /// <summary>
        /// 贴地抬升偏移(米),避免与地形表面 z-fighting
        /// </summary>
        real        _offset     =   2.0;
    };

    /// <summary>
    /// .fearth 配置(JSON)
    /// </summary>
    struct  GisConfig
    {
        GisViewConfig               _view;
        std::vector<GisLayerConfig> _layers;
        GisDrapeConfig              _drape;
        /// <summary>
        /// 是否存在可用的影像图层
        /// </summary>
        bool    hasImage() const
        {
            for (const auto& layer : _layers)
            {
                if (layer._type == "image")
                    return  true;
            }
            return  false;
        }
        /// <summary>
        /// 是否存在可用的 DEM 图层
        /// </summary>
        bool    hasDem() const
        {
            for (const auto& layer : _layers)
            {
                if (layer._type == "dem")
                    return  true;
            }
            return  false;
        }
    };

    /// <summary>
    /// 判断文件是否为 .fearth 配置(按扩展名,忽略大小写)
    /// </summary>
    /// <param name="fileName">文件路径</param>
    /// <returns>是否是 .fearth</returns>
    bool    gisIsConfigFile(const String& fileName);

    /// <summary>
    /// 解析 .fearth JSON 配置
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    /// <param name="fileName">配置文件路径</param>
    /// <param name="config">输出配置</param>
    /// <param name="error">失败原因</param>
    /// <returns>是否解析成功</returns>
    bool    gisLoadConfig(FEContext& ctx,const String& fileName,GisConfig& config,String& error);

    /// <summary>
    /// GIS 几何/投影辅助:全部使用 WGS84 椭球与 ECEF 世界坐标
    /// </summary>
    namespace   GisGeo
    {
        /// <summary>
        /// 经纬高(弧度/米)转 ECEF 直角坐标
        /// </summary>
        /// <param name="lon">经度(弧度)</param>
        /// <param name="lat">纬度(弧度)</param>
        /// <param name="height">高程(米)</param>
        /// <returns>ECEF 坐标</returns>
        inline  real3   lonLatHeightToEcef(real lon,real lat,real height)
        {
            const   real    sinLat  =   std::sin(lat);
            const   real    cosLat  =   std::cos(lat);
            const   real    sinLon  =   std::sin(lon);
            const   real    cosLon  =   std::cos(lon);
            const   real    a       =   WGS_84_RADIUS_EQUATOR;
            const   real    b       =   WGS_84_RADIUS_POLAR;
            const   real    e2      =   (a * a - b * b) / (a * a);
            const   real    n       =   a / std::sqrt(1.0 - e2 * sinLat * sinLat);
            return  real3((n + height) * cosLat * cosLon
                         ,(n + height) * cosLat * sinLon
                         ,(n * (1.0 - e2) + height) * sinLat);
        }
        /// <summary>
        /// ECEF 直角坐标转经纬高
        /// </summary>
        /// <param name="ecef">ECEF 坐标</param>
        /// <param name="lon">输出经度(弧度)</param>
        /// <param name="lat">输出纬度(弧度)</param>
        /// <param name="height">输出高程(米)</param>
        inline  void    ecefToLonLatHeight(const real3& ecef,real& lon,real& lat,real& height)
        {
            const   real    p       =   std::sqrt(ecef.x * ecef.x + ecef.y * ecef.y);
            const   real    a       =   WGS_84_RADIUS_EQUATOR;
            const   real    b       =   WGS_84_RADIUS_POLAR;
            const   real    e2      =   (a * a - b * b) / (a * a);
            const   real    theta   =   std::atan2(ecef.z * a,p * b);
            const   real    st      =   std::sin(theta);
            const   real    ct      =   std::cos(theta);
            lat     =   std::atan2(ecef.z + (a * a - b * b) / b * st * st * st
                                  , p - e2 * a * ct * ct * ct);
            lon     =   std::atan2(ecef.y,ecef.x);
            const   real    sinLat  =   std::sin(lat);
            const   real    n       =   a / std::sqrt(1.0 - e2 * sinLat * sinLat);
            height  =   p / (std::cos(lat) > 1e-12 ? std::cos(lat) : 1e-12) - n;
        }
        /// <summary>
        /// 指定级别的瓦片角跨度:经度跨度与纬度跨度(弧度)
        /// </summary>
        inline  void    tileAngularSize(uint64 z,real& dLon,real& dLat)
        {
            const   uint64  cols    =   uint64(2) << z;
            const   uint64  rows    =   uint64(1) << z;
            dLon    =   TWO_PI / real(cols);
            dLat    =   PI     / real(rows);
        }
        /// <summary>
        /// 瓦片地理范围:西边界、北边界、经度跨度、纬度跨度
        /// </summary>
        inline  void    tileRect(const GisTileId& id,real& lon0,real& lat0,real& dLon,real& dLat)
        {
            tileAngularSize(id._z,dLon,dLat);
            lon0    =   -PI      + real(id._x) * dLon;
            lat0    =   HALF_PI  - real(id._y) * dLat;
        }
        /// <summary>
        /// 经纬度所在的瓦片编号
        /// </summary>
        inline  GisTileId   tileOfLonLat(real lon,real lat,uint64 z)
        {
            real    dLon    =   0.0;
            real    dLat    =   0.0;
            tileAngularSize(z,dLon,dLat);
            uint64  cols    =   uint64(2) << z;
            uint64  rows    =   uint64(1) << z;
            /// 经度/纬度已限定在 [-PI,PI]/[-HALF_PI,HALF_PI],比值非负,无需再判负
            uint64  x       =   uint64((lon + PI) / dLon);
            uint64  y       =   uint64((HALF_PI - lat) / dLat);
            if (x >= cols) x = cols - 1;
            if (y >= rows) y = rows - 1;
            return  GisTileId(x,y,z);
        }
        /// <summary>
        /// 瓦片中心点的 ECEF 坐标
        /// </summary>
        inline  real3   tileCenterEcef(const GisTileId& id)
        {
            real    lon0    =   0.0;
            real    lat0    =   0.0;
            real    dLon    =   0.0;
            real    dLat    =   0.0;
            tileRect(id,lon0,lat0,dLon,dLat);
            return  lonLatHeightToEcef(lon0 + dLon * 0.5,lat0 - dLat * 0.5,0.0);
        }
        /// <summary>
        /// 瓦片在赤道上的近似边长(米),用于 LOD 计算
        /// </summary>
        inline  real    tileWorldSize(uint64 z)
        {
            return  EARTH_PERIMETER / real(uint64(2) << z);
        }
    }
}
