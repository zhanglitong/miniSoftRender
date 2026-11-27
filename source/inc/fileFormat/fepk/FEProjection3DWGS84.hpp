#pragma     once
#include    <cmath>

#include    "FEProjection.hpp"
#include    "math/FEAabb2.hpp"


namespace   FE
{
    /// <summary>
    /// WGS84 椭球模型:经纬高与地心直角坐标互转
    /// 移植自 FastEarth tellipsoidModelIn;原实现使用正弦/余弦查表,
    /// 这里直接调用标准库(打包流程对精度更敏感,不追求查表性能)
    /// </summary>
    template <typename T>
    class   tellipsoidModelIn
    {
    public:
        tellipsoidModelIn(T radiusEquator = T(WGS_84_RADIUS_EQUATOR),T radiusPolar = T(WGS_84_RADIUS_POLAR))
        {
            _radiusEquator          =   radiusEquator;
            _radiusPolar            =   radiusPolar;
            T   flattening          =   (_radiusEquator - _radiusPolar) / _radiusEquator;
            _eccentricitySquared    =   T(2) * flattening - flattening * flattening;
        }
        ~tellipsoidModelIn(void)
        {}
        /// <summary>
        /// 纬度/经度/高程 转 地心直角坐标
        /// </summary>
        inline  void    convertLatLongHeightToXYZ(T latitude,T longitude,T height,T& X,T& Y,T& Z) const
        {
            T   sinLat  =   T(std::sin(latitude));
            T   cosLat  =   T(std::cos(latitude));
            T   sinLon  =   T(std::sin(longitude));
            T   cosLon  =   T(std::cos(longitude));

            T   N       =   _radiusEquator / T(std::sqrt(1.0 - _eccentricitySquared * sinLat * sinLat));
            X           =   (N + height) * cosLat * cosLon;
            Y           =   (N + height) * cosLat * sinLon;
            Z           =   (N * (1.0 - _eccentricitySquared) + height) * sinLat;
        }
        /// <summary>
        /// 地心直角坐标 转 纬度/经度/高程
        /// </summary>
        inline  void    convertXYZToLatLongHeight(T X,T Y,T Z,T& latitude,T& longitude,T& height) const
        {
            T   p               =   T(std::sqrt(X * X + Y * Y));
            T   theta           =   T(std::atan2(Z * _radiusEquator,(p * _radiusPolar)));
            T   eDashSquared    =   (_radiusEquator * _radiusEquator - _radiusPolar * _radiusPolar) / (_radiusPolar * _radiusPolar);

            T   sinTheta        =   T(std::sin(theta));
            T   cosTheta        =   T(std::cos(theta));

            /// cosTheta 无限接近 0 时正好在极点,这里按原实现不做特殊处理
            latitude            =   T(std::atan((Z + eDashSquared * _radiusPolar * sinTheta * sinTheta * sinTheta) /
                                                (p - _eccentricitySquared * _radiusEquator * cosTheta * cosTheta * cosTheta)));
            longitude           =   T(std::atan2(Y,X));

            T   sinLatitude     =   T(std::sin(latitude));
            T   N               =   _radiusEquator / T(std::sqrt(1.0 - _eccentricitySquared * sinLatitude * sinLatitude));

            height              =   p / T(std::cos(latitude)) - N;
        }
        /// <summary>
        /// 经纬高 转 世界坐标
        /// </summary>
        inline  tvec3<T>    longlatAltToWorld(const tvec3<T>& lla)
        {
            tvec3<T>    world;
            convertLatLongHeightToXYZ(lla.y,lla.x,lla.z,world.x,world.y,world.z);
            return  world;
        }
        /// <summary>
        /// 世界坐标 转 经纬高
        /// </summary>
        inline  tvec3<T>    worldToLonglatAlt(const tvec3<T>& world)
        {
            tvec3<T>    longlatAlt;
            convertXYZToLatLongHeight(world.x,world.y,world.z,longlatAlt.y,longlatAlt.x,longlatAlt.z);
            return  longlatAlt;
        }
    protected:
        T   _radiusEquator;
        T   _radiusPolar;
        T   _eccentricitySquared;
    };

    /// <summary>
    /// 三维 WGS84 球面投影:经纬度为弧度
    /// </summary>
    class   FEProjection3DWGS84 :public FEProjection
    {
    public:
        tellipsoidModelIn<real>   _proj;
    public:
        FEProjection3DWGS84()
        {}
        virtual ~FEProjection3DWGS84()
        {}
        /// <summary>
        /// 经纬高转世界坐标
        /// </summary>
        virtual real3   longLatToWorld(const real3& longLat)
        {
            real3   world;
            _proj.convertLatLongHeightToXYZ(longLat.y,longLat.x,longLat.z,world.x,world.y,world.z);
            return  world;
        }
        virtual void    longLatToWorld(const real3& longLat,real3& world)
        {
            _proj.convertLatLongHeightToXYZ(longLat.y,longLat.x,longLat.z,world.x,world.y,world.z);
        }
        /// <summary>
        /// 世界坐标转经纬度
        /// </summary>
        virtual real3   worldToLongLat(const real3& world)
        {
            real3   lonlatHeight;
            _proj.convertXYZToLatLongHeight(world.x,world.y,world.z,lonlatHeight.y,lonlatHeight.x,lonlatHeight.z);
            return  lonlatHeight;
        }
        virtual real3   normalize(const real3& world)
        {
            return  -FE::normalize(world);
        }
        virtual real3   getUp(const real2& longlat)
        {
            double  ex  =   std::cos(longlat.y) * std::cos(longlat.x);
            double  ey  =   std::sin(longlat.y);
            double  ez  =   std::cos(longlat.y) * std::sin(longlat.x);
            return  real3(ex,ey,ez);
        }
        virtual real3   getUp(const real3& world)
        {
            real3   lonlatHeight;
            _proj.convertXYZToLatLongHeight(world.x,world.y,world.z,lonlatHeight.y,lonlatHeight.x,lonlatHeight.z);
            return  getUp(real2(lonlatHeight.x,lonlatHeight.y));
        }
        /// <summary>
        /// 获取给定级别下瓦片的大小范围
        /// </summary>
        /// <param name="lev">级别</param>
        virtual real2   getTileSize(unsigned lev) override
        {
            unsigned    xTiles      =   2 << (lev);
            unsigned    yTiles      =   1 << (lev);

            double      xTileWidth  =   TWO_PI / xTiles;
            double      yTileHeight =   PI / yTiles;
            return  real2(xTileWidth,yTileHeight);
        }
        /// <summary>
        /// 获取瓦片编号
        /// </summary>
        /// <param name="longLat">经纬度</param>
        /// <param name="lev">级别</param>
        virtual int2    getTileId(const real2& longLat,unsigned lev)
        {
            unsigned    xTiles      =   2 << (lev);
            unsigned    yTiles      =   1 << (lev);

            double      xTileWidth  =   TWO_PI / xTiles;
            double      yTileHeight =   PI / yTiles;

            double      xTileCoordinate =   (longLat.x + PI) / xTileWidth;
            double      yTileCoordinate =   (HALF_PI - longLat.y) / yTileHeight;
            if (xTileCoordinate >= xTiles)
            {
                xTileCoordinate =   xTiles - 1;
            }
            if (yTileCoordinate >= yTiles)
            {
                yTileCoordinate =   yTiles - 1;
            }
            return  int2(int(xTileCoordinate),int(yTileCoordinate));
        }
        /// <summary>
        /// 获取瓦片编号
        /// </summary>
        virtual int2    getTileId(const real2& vStart,const real2& vEnd,unsigned lev)
        {
            real2   vCenter   =   (vStart + vEnd) * 0.5;
            return  getTileId(vCenter,lev);
        }
        /// <summary>
        /// 获取瓦片对应的经纬度范围
        /// </summary>
        virtual aabb2dr getRange(const int3& tileKey)
        {
            unsigned    xTiles      =   2 << (tileKey.z);
            unsigned    yTiles      =   1 << (tileKey.z);

            double      xTileWidth  =   TWO_PI / xTiles;
            double      yTileHeight =   PI / yTiles;
            double      dLon0       =   tileKey.x * xTileWidth - PI;
            double      dLat0       =   HALF_PI - tileKey.y * yTileHeight;

            aabb2dr     abbb;
            abbb.setExtents(dLon0,dLat0 - yTileHeight,dLon0 + xTileWidth,dLat0);
            return  abbb;
        }
        /// <summary>
        /// 得到该投影的最大包围盒
        /// </summary>
        virtual aabb3dr getAabb()
        {
            return  aabb3dr( -WGS_84_RADIUS_EQUATOR
                            ,-WGS_84_RADIUS_EQUATOR
                            ,-WGS_84_RADIUS_EQUATOR
                            , WGS_84_RADIUS_EQUATOR
                            , WGS_84_RADIUS_EQUATOR
                            , WGS_84_RADIUS_EQUATOR
            );
        }
        /// <summary>
        /// 得到该投影下指定经纬度范围的包围盒
        /// </summary>
        virtual aabb3dr getAabb(const real2& start,const real2& end,const real& hei = 10000)
        {
            UNUSED(start,end,hei);
            return  getAabb();
        }
        /// <summary>
        /// 是否是球体投影
        /// </summary>
        virtual bool    isSphere()
        {
            return  true;
        }
    };
}
