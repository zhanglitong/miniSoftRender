#pragma     once
#include    "FEProjection.hpp"
#include    "FESpatialReference.hpp"
#include    "../../../math/FEAabb2.hpp"


namespace   FE
{
    /// <summary>
    /// 二维墨卡托投影:瓦片为正方形,经纬度为弧度
    /// </summary>
    class   FEProjection2DMercator :public FEProjection
    {
    public:
        typedef FESpatialReference  SpatialRef;
    public:
        /// <summary>
        /// 空间参考对象,负责角度制经纬度与瓦片/世界坐标换算
        /// </summary>
        SpatialRef  _spr;
    public:
        /// <summary>
        /// 构造二维墨卡托投影
        /// </summary>
        FEProjection2DMercator()
        {}
        /// <summary>
        /// 析构二维墨卡托投影
        /// </summary>
        virtual ~FEProjection2DMercator()
        {}
        /// <summary>
        /// 经纬高转世界坐标
        /// </summary>
        /// <param name="longLatHt">经纬度(弧度)与高程</param>
        /// <returns>世界坐标</returns>
        virtual real3   longLatToWorld(const real3& longLatHt)
        {
            real2   world   =   _spr.longLatToWorld(real2(longLatHt.x * RAD2DEG_FACTOR,longLatHt.y * RAD2DEG_FACTOR));
            return  real3(world.x,world.y,longLatHt.z);
        }
        /// <summary>
        /// 经纬高转世界坐标(输出参数形式)
        /// </summary>
        /// <param name="longLatHt">经纬度(弧度)与高程</param>
        /// <param name="world">输出的世界坐标</param>
        virtual void    longLatToWorld(const real3& longLatHt,real3& world)
        {
            real2   world1  =   _spr.longLatToWorld(real2(longLatHt.x * RAD2DEG_FACTOR,longLatHt.y * RAD2DEG_FACTOR));
                    world   =   real3(world1.x,world1.y,longLatHt.z);
        }
        /// <summary>
        /// 世界坐标转经纬度
        /// </summary>
        /// <param name="world">世界坐标</param>
        /// <returns>经纬度(弧度)与高程</returns>
        virtual real3   worldToLongLat(const real3& world)
        {
            real2   lll =   _spr.worldToLongLat(real2(world.x,world.y));
            return  real3(DEG2RAD(lll.x),DEG2RAD(lll.y),world.z);
        }
        /// <summary>
        /// 获取瓦片编号
        /// </summary>
        /// <param name="longLat">经纬度(弧度)</param>
        /// <param name="lev">级别</param>
        /// <returns>瓦片的行列编号</returns>
        virtual int2    getTileId(const real2& longLat,unsigned lev)
        {
            /// 接口约定经纬度为弧度,而 getKey 内部按角度换算,这里统一转换
            return  _spr.getKey(lev,longLat.x * RAD2DEG_FACTOR,longLat.y * RAD2DEG_FACTOR);
        }
        /// <summary>
        /// 获取瓦片编号(取给定范围的中间点)
        /// </summary>
        /// <param name="vStart">范围起点经纬度</param>
        /// <param name="vEnd">范围终点经纬度</param>
        /// <param name="lev">级别</param>
        /// <returns>瓦片的行列编号</returns>
        virtual int2    getTileId(const real2& vStart,const real2& vEnd,unsigned lev)
        {
            real2   vCenter   =   (vStart + vEnd) * 0.5;
            return  getTileId(vCenter,lev);
        }
        /// <summary>
        /// 获取给定级别下瓦片的大小范围(单张瓦片大小)
        /// </summary>
        /// <param name="lev">级别</param>
        /// <returns>瓦片大小(经度跨度与纬度跨度)</returns>
        virtual real2   getTileSize(unsigned lev) override
        {
            unsigned    xTiles =   1 << (lev);
            unsigned    yTiles =   1 << (lev);

            double      xTileWidth  =   TWO_PI / xTiles;
            double      yTileHeight =   PI / yTiles;
            return  real2(xTileWidth,yTileHeight);
        }
        /// <summary>
        /// 获取瓦片范围
        /// </summary>
        /// <param name="tileKey">瓦片编号(x 列,y 行,z 级别)</param>
        /// <returns>瓦片对应的世界坐标范围</returns>
        virtual aabb2dr getRange(const int3& tileKey) override
        {
            real2   vSize       =   worldSize();
            real2   vHalfSize   =   vSize * 0.5;
            int     nTile       =   1 << tileKey.z;
            real2   vTileSize   =   vSize / real(nTile);

            real    vStartX     =   -vHalfSize.x;
            real    vXMin       =   vStartX + real(tileKey.x) * vTileSize.x;

            real    vStartY     =   -vHalfSize.y;
            real    vYMin       =   vStartY + real(nTile - (tileKey.y + 1)) * vTileSize.y;

            real    vXMax       =   vXMin + vTileSize.x;
            real    vYMax       =   vYMin + vTileSize.y;
            aabb2dr abbb;
            abbb.setExtents(vXMin,vYMin,vXMax,vYMax);
            return  abbb;
        }
        /// <summary>
        /// 得到该投影的最大包围盒
        /// </summary>
        /// <returns>最大包围盒</returns>
        virtual aabb3dr getAabb()
        {
            real2   vHalfSize   =   worldSize() * 0.5;
            return  aabb3dr(-vHalfSize.x,-vHalfSize.y,0.0,vHalfSize.x,vHalfSize.y,0.0);
        }
        /// <summary>
        /// 得到该投影下指定经纬度范围的包围盒
        /// </summary>
        /// <param name="start">范围起点经纬度</param>
        /// <param name="end">范围终点经纬度</param>
        /// <param name="hei">高度范围(当前未使用)</param>
        /// <returns>指定范围的包围盒</returns>
        virtual aabb3dr getAabb(const real2& start,const real2& end,const real& hei = 10000)
        {
            UNUSED(hei);
            real3   worldStart  =   longLatToWorld(real3(start.x,start.y,0));
            real3   worldEnd    =   longLatToWorld(real3(end.x,end.y,0));
            return  aabb3dr(worldStart.x,worldStart.y,0.0,worldEnd.x,worldEnd.y,0.0);
        }
        /// <summary>
        /// 计算世界坐标的大小(世界坐标长宽)
        /// </summary>
        /// <returns>世界坐标的宽高</returns>
        virtual real2   worldSize() override
        {
            real2   llt0    =   real2(_spr.tilex2long(0,0),_spr.tiley2lat(0,0));
            real2   llt1    =   real2(_spr.tilex2long(1,0),_spr.tiley2lat(1,0));
            real2   vStart  =   _spr.longLatToWorld(llt0);
            real2   vEnd    =   _spr.longLatToWorld(llt1);
            real    vStartX =   (std::min)(vStart.x,vEnd.x);
            real    vStartY =   (std::min)(vStart.y,vEnd.y);
            real    vEndX   =   (std::max)(vStart.x,vEnd.x);
            real    vEndY   =   (std::max)(vStart.y,vEnd.y);
            return  real2(vEndX,vEndY) - real2(vStartX,vStartY);
        }
        /// <summary>
        /// 经度的最小值和最大值(弧度)
        /// </summary>
        /// <returns>经度范围</returns>
        virtual real2   longRange() const override
        {
            real2   ret(DEG2RAD(-180),DEG2RAD(180));
            ret.x   =   DEG2RAD(_spr.tilex2long(0,0));
            ret.y   =   DEG2RAD(_spr.tilex2long(1,0));
            return  ret;
        }
        /// <summary>
        /// 纬度的最小值和最大值(弧度)
        /// </summary>
        /// <returns>纬度范围</returns>
        virtual real2   latRange() const override
        {
            real2   ret(DEG2RAD(-85),DEG2RAD(85));
            ret.x   =   DEG2RAD(_spr.tiley2lat(1,0));
            ret.y   =   DEG2RAD(_spr.tiley2lat(0,0));
            return  ret;
        }
        /// <summary>
        /// 是否是墨卡托投影
        /// </summary>
        /// <returns>true 表示墨卡托投影</returns>
        virtual bool    isMercator()
        {
            return  true;
        }
    };
}
