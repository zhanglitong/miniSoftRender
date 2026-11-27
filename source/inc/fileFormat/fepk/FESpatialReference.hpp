#pragma     once
#include    "FEMath.hpp"


namespace   FE
{
    /// <summary>
    /// 球面墨卡托参考系:经纬度与瓦片编号/世界坐标互转
    /// 移植自 FastEarth FESpatialReference
    /// </summary>
    class   GlobalMercator
    {
    protected:
        int     _tileSize;
        real    _initialResolution;
        real    _originShift;
    public:
        GlobalMercator()
        {
            _tileSize           =   256;
            _initialResolution  =   2 * PI * WGS_84_RADIUS_EQUATOR / _tileSize;
            _originShift        =   2 * PI * WGS_84_RADIUS_EQUATOR / 2.0;
        }
        /// <summary>
        /// 经纬度(度)转墨卡托米
        /// </summary>
        real2   latLonToMeters(real lat,real lon)
        {
            real    mx  =   lon * _originShift / 180.0;
            real    my  =   log(tan((90 + lat) * PI / 360.0)) / (PI / 180.0);
                    my  =   my * _originShift / 180.0;
            return  real2(mx,my);
        }
        /// <summary>
        /// 墨卡托米转经纬度(度)
        /// </summary>
        real2   metersToLatLon(real mx,real my)
        {
            real    lon =   (mx / _originShift) * 180.0;
            real    lat =   (my / _originShift) * 180.0;
                    lat =   180 / PI * (2 * atan(exp(lat * PI / 180.0)) - PI / 2.0);
            return  real2(lon,lat);
        }
        /// <summary>
        /// 当前级别下每像素的米数
        /// </summary>
        real    resolution(int zoom)
        {
            return  _initialResolution / pow(2.0,real(zoom));
        }
        /// <summary>
        /// 瓦片(像素)坐标转米
        /// </summary>
        real2   pixelsToMeters(int px,int py,int zoom)
        {
            real    res =   resolution(zoom);
            real    mx  =   px * res - _originShift;
            real    my  =   py * res - _originShift;
            return  real2(mx,my);
        }
        /// <summary>
        /// 米转瓦片(像素)坐标
        /// </summary>
        int2    metersToPixels(real mx,real my,int zoom)
        {
            real    res =   resolution(zoom);
            int     px  =   int((mx + _originShift) / res);
            int     py  =   int((my + _originShift) / res);
            return  int2(px,py);
        }
        int2    pixelsToTile(int px,int py)
        {
            int tx  =   int(ceil(px / real(_tileSize)) - 1);
            int ty  =   int(ceil(py / real(_tileSize)) - 1);
            return  int2(tx,ty);
        }
        int2    metersToTile(real mx,real my,int zoom)
        {
            int2    vPt =   metersToPixels(mx,my,zoom);
            return  pixelsToTile(vPt.x,vPt.y);
        }
        int2    longLatToTile(real dLon,real dLat,int zoom)
        {
            real2   vMeter  =   latLonToMeters(dLat,dLon);
            return  metersToTile(vMeter.x,vMeter.y,zoom);
        }
    };

    /// <summary>
    /// 空间参考:瓦片编号与经纬度换算(输入输出经纬度为角度)
    /// </summary>
    class   FESpatialReference
    {
    protected:
        GlobalMercator   _proj;
    public:
        FESpatialReference()
        {}
        ~FESpatialReference()
        {}
        /// <summary>
        /// 经度转 x 瓦片编号
        /// </summary>
        static  int     long2tilex(real lon,int z)
        {
            return  (int)(floor((lon + 180.0) / 360.0 * pow(2.0,z)));
        }
        /// <summary>
        /// 纬度转 y 瓦片编号
        /// </summary>
        static  int     lat2tiley(real lat,int z)
        {
            return  (int)(floor((1.0 - log(tan(lat * PI / 180.0) + 1.0 / cos(lat * PI / 180.0)) / PI) / 2.0 * pow(2.0,z)));
        }
        /// <summary>
        /// x 瓦片编号转经度
        /// </summary>
        static  real    tilex2long(int x,int z)
        {
            return  x / pow(2.0,z) * 360.0 - 180;
        }
        /// <summary>
        /// y 瓦片编号转纬度
        /// </summary>
        static  real    tiley2lat(int y,int z)
        {
            real    n   =   PI - 2.0 * PI * y / pow(2.0,z);
            return  180.0 / PI * atan(0.5 * (exp(n) - exp(-n)));
        }
        /// <summary>
        /// 瓦片编号转经纬度
        /// </summary>
        static  real2   tile2lonlat(int x,int y,int z)
        {
            real    p   =   pow(2.0,z);
            real    n   =   PI - 2.0 * PI * y / p;
            real    lat =   180.0 / PI * atan(0.5 * (exp(n) - exp(-n)));
            real    lon =   x / p * 360.0 - 180;
            return  real2(lon,lat);
        }
        real2   tile2World(int x,int y,int z)
        {
            real2   lonLat  =   tile2lonlat(x,y,z);
            return  _proj.latLonToMeters(lonLat.x,lonLat.y);
        }
        /// <summary>
        /// 根据经纬度与级别返回瓦片编号
        /// </summary>
        static  int2    getKey(unsigned level,real rLong,real rLat)
        {
            /// 注意:这里不做显示,是为了处理地图滚动,即地图的显示范围可以不进行限制
            if (rLong <= -180)
            {
                rLong   =   -179.9;
            }
            if (rLong >= 180)
            {
                rLong   =   179.9;
            }
            if (rLat < -85)
            {
                rLat    =   -85;
            }
            if (rLat > 85)
            {
                rLat    =   85;
            }
            int     xTile   =   long2tilex(rLong,level);
            int     yTile   =   lat2tiley(rLat,level);
            return  int2(xTile,yTile);
        }
        /// <summary>
        /// 经纬度(角度)转世界坐标
        /// </summary>
        real2   longLatToWorld(const real2& longLat)
        {
            return  _proj.latLonToMeters(longLat.y,longLat.x);
        }
        /// <summary>
        /// 世界坐标转经纬度(角度)
        /// </summary>
        real2   worldToLongLat(const real2& world)
        {
            /// 不能截断成整数:墨卡托米坐标是浮点,截断会丢失精度
            return  _proj.metersToLatLon(world.x,world.y);
        }
        /// <summary>
        /// 当前级别下瓦片的个数
        /// </summary>
        static  int     getTileNumber(int lev)
        {
            return  (int)pow(2.0,real(lev));
        }
    };

    typedef FESpatialReference   SpatialReference;
}
