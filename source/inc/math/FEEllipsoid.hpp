#pragma     once

#include    "FEVec3.hpp"

namespace   FE
{
    /// <summary>
    /// 三维椭球体:以中心与三轴半径(x,y,z)描述,
    /// 提供射线求交所需的三轴半径与中心信息
    /// </summary>
    template<typename T>
    class   tellipsoid
    {
    public:
        /// <summary>
        /// 分量类型
        /// </summary>
        using   Type    =   T;
    public:
        /// <summary>
        /// 椭球中心
        /// </summary>
        tvec3<T>    _center;
        /// <summary>
        /// 三个轴向的半径
        /// </summary>
        tvec3<T>    _radius;
    public:
        /// <summary>
        /// 默认构造:单位球,中心在原点
        /// </summary>
        tellipsoid() :
            _center(T(0),T(0),T(0)),
            _radius(T(1),T(1),T(1))
        {
        }
        /// <summary>
        /// 以三轴半径与中心构造椭球体
        /// </summary>
        /// <param name="radius">三轴半径(x,y,z)</param>
        /// <param name="center">椭球中心,默认为原点</param>
        tellipsoid(const tvec3<T>& radius,const tvec3<T>& center = tvec3<T>(T(0),T(0),T(0))) :
            _center(center),
            _radius(radius)
        {
        }
        /// <summary>
        /// 获取中心点
        /// </summary>
        inline  const   tvec3<T>&   getCenter() const
        {
            return  _center;
        }
        /// <summary>
        /// 获取三轴半径
        /// </summary>
        inline  const   tvec3<T>&   getRadius() const
        {
            return  _radius;
        }
    };
}
