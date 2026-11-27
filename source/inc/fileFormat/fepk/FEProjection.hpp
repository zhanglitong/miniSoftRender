#pragma     once
#include    "FEMath.hpp"
#include    "math/FEAabb2.hpp"


namespace   FE
{
    /// <summary>
    /// 投影接口:把经纬度映射到世界坐标以及瓦片编号
    /// 移植自 FastEarth FEProjection,只保留瓦片打包/读取所需的接口;
    /// 依赖坐标系矩阵/四元数的节点摆放接口未移植(打包流程不使用)
    /// </summary>
    class   FEProjection
    {
    public:
        FEProjection()
        {}
        virtual ~FEProjection()
        {}
        /// <summary>
        /// 经纬度转世界坐标
        /// </summary>
        virtual real3   longLatToWorld(const real3& longLat)    =   0;
        virtual void    longLatToWorld(const real3& longLat,real3& world)   =   0;
        /// <summary>
        /// 世界坐标转经纬度
        /// </summary>
        virtual real3   worldToLongLat(const real3& world)    =   0;
        /// <summary>
        /// 获取瓦片编号
        /// </summary>
        virtual int2    getTileId(const real2& longLat,unsigned lev) = 0;
        /// <summary>
        /// 获取瓦片编号(取给定范围的中间点)
        /// </summary>
        virtual int2    getTileId(const real2& vStart, const real2& vEnd,unsigned lev) = 0;
        /// <summary>
        /// 获取瓦片对应的经纬度范围
        /// </summary>
        virtual aabb2dr getRange(const int3& tileKey)
        {
            UNUSED(tileKey);
            return  aabb2dr();
        }
        /// <summary>
        /// 得到该投影的最大包围盒
        /// </summary>
        virtual aabb3dr getAabb()   =   0;
        /// <summary>
        /// 得到该投影下指定经纬度范围的包围盒
        /// </summary>
        virtual aabb3dr getAabb(const real2& start,const real2& end,const real& hei = 10000) = 0;
        /// <summary>
        /// 获取给定级别下瓦片的大小范围
        /// </summary>
        /// <param name="lev">级别</param>
        virtual real2   getTileSize(unsigned lev)   =   0;
        /// <summary>
        /// 计算表面上某点的法线方向
        /// </summary>
        virtual real3   normalize(const real3& world)
        {
            return  FE::normalize(world);
        }
        /// <summary>
        /// 计算方向
        /// </summary>
        virtual real3   getUp(const real2&)
        {
            return  real3(0, 1, 0);
        }
        virtual real3   getUp(const real3&)
        {
            return  real3(0, 1, 0);
        }
        /// <summary>
        /// 是否是球体投影
        /// </summary>
        virtual bool    isSphere()
        {
            return  false;
        }
        /// <summary>
        /// 是否是墨卡托投影
        /// </summary>
        virtual bool    isMercator()
        {
            return  false;
        }
        /// <summary>
        /// 世界坐标的大小(长宽)
        /// </summary>
        virtual real2   worldSize()
        {
            double  width   =   TWO_PI * WGS_84_RADIUS_EQUATOR;
            double  height  =   PI * WGS_84_RADIUS_EQUATOR;
            return  real2(width,height);
        }
        /// <summary>
        /// 经度的最小值和最大值(弧度)
        /// </summary>
        virtual real2   longRange() const
        {
            return  real2(DEG2RAD(-180.0),DEG2RAD(180.0));
        }
        /// <summary>
        /// 纬度的最小值和最大值(弧度)
        /// </summary>
        virtual real2   latRange() const
        {
            return  real2(DEG2RAD(-90.0),DEG2RAD(90.0));
        }
    };

    typedef FEProjection*   PPROJ;
}
