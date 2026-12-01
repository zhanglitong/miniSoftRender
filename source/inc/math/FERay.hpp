#pragma     once

#include    "FEVec3.hpp"
#include    "FEVec4.hpp"
#include    "FEAabb3.hpp"
#include    "FEEllipsoid.hpp"

namespace   FE
{
    /// <summary>
    /// 逐分量求倒数,分量为 0 时返回无穷大
    /// </summary>
    /// <param name="val">输入向量</param>
    /// <returns>倒数向量</returns>
    template<typename T>
    static  tvec3<T>    inverse(const tvec3<T>& val)
    {
        const auto  xx  =  (val.x != T(0)) ? (T(1)/val.x) : std::numeric_limits<T>::infinity();
        const auto  yy  =  (val.y != T(0)) ? (T(1)/val.y) : std::numeric_limits<T>::infinity();
        const auto  zz  =  (val.z != T(0)) ? (T(1)/val.z) : std::numeric_limits<T>::infinity();
        return      tvec3<T>(xx,yy,zz);
    }

    /// <summary>
    /// 射线:由起点与方向描述,缓存方向倒数以加速 AABB 求交,
    /// 提供与包围盒/球/平面/三角形/线段等的相交计算
    /// </summary>
    template<typename T>
    class   tray
    {
        /// <summary>
        /// 分量类型
        /// </summary>
        typedef T           value_type;
        /// <summary>
        /// 本类型别名
        /// </summary>
        typedef tray<T>     type;
    protected:
        /// <summary>
        /// 射线起点
        /// </summary>
        tvec3<T>    _origin;
        /// <summary>
        /// 射线方向(不要求单位化)
        /// </summary>
        tvec3<T>    _direction;
        /// <summary>
        /// 方向逐分量倒数(AABB 求交用)
        /// </summary>
        tvec3<T>    _dirInverse;
    public:
        /// <summary>
        /// 构造默认射线:起点原点,方向 +Z
        /// </summary>
        tray() :
            _origin(value_type(0), value_type(0), value_type(0)),
            _direction(value_type(0), value_type(0), value_type(1))
        {
            _dirInverse =   inverse(_direction);
        }
        /// <summary>
        /// 以起点与方向构造射线
        /// </summary>
        /// <param name="origin">射线起点</param>
        /// <param name="direction">射线方向</param>
        tray(const tvec3<T>& origin, const tvec3<T>& direction) :
            _origin(origin),
            _direction(direction)
        {
            _dirInverse =   inverse(_direction);
        }
        /// <summary>
        /// 射线是否有效(起点与方向不相等)
        /// </summary>
        /// <returns>true 表示有效</returns>
        inline  bool    isValid() const
        {
            return  _origin != _direction;
        }
        /// <summary>
        /// 设置射线的起点
        /// </summary>
        /// <param name="origin">新的起点</param>
        inline  void    setOrigin(const tvec3<T>& origin)
        {
            _origin = origin;
        }
        /// <summary>
        /// 返回射线的起点
        /// </summary>
        /// <returns>起点引用</returns>
        inline  auto&   getOrigin(void) const
        {
            return _origin;
        }
        /// <summary>
        /// 返回射线的起点
        /// </summary>
        /// <returns>起点引用</returns>
        inline  auto&   origin(void) const
        {
            return _origin;
        }
        /// <summary>
        /// 返回射线的方向
        /// </summary>
        /// <returns>方向引用</returns>
        inline  auto&   dir(void) const
        {
            return _direction;
        }

        /// <summary>
        /// 设置射线的方向
        /// </summary>
        /// <param name="dir">新的方向</param>
        inline  void    setDirection(const tvec3<T>& dir)
        {
            _direction  =   dir;
            _dirInverse =   inverse(dir);
        }
        /// <summary>
        /// 返回射线的方向
        /// </summary>
        /// <returns>方向引用</returns>
        const   auto&   getDirection(void) const
        {
            return _direction;
        }
        /// <summary>
        /// Gets the position of a point t units along the ray.
        /// </summary>
        /// <param name="time">沿射线的参数 t</param>
        /// <returns>射线上的点 origin + direction*t</returns>
        inline  auto    getPoint(T time) const
        {
            return tvec3<T>(_origin + (_direction * time));
        }
        /// <summary>
        /// 射线做矩阵变换
        /// 典型应用场景: 几何体相交计算
        /// </summary>
        /// <param name="m">变换矩阵</param>
        /// <returns>自己</returns>
        inline  auto&   transform(const tmat4<T>& m)
        {
            /// <summary>
            /// 1. 起点（点）：受平移、旋转、缩放影响
            /// 在齐次坐标中，w分量为1
            /// </summary>
            tvec4<T>    worldOrigin =   tvec4<T>(this->_origin, T(1));
            _origin                 =   (m * worldOrigin);

            /// <summary>
            /// 2. 方向（向量）：仅受旋转、缩放影响，不受平移影响
            /// 在齐次坐标中，w分量为0
            /// </summary>
            tvec4<T>    worldDir    =   tvec4<T>(this->_direction, 0.0f);
            _direction              =   (m * worldDir);
            _dirInverse             =   inverse(_direction);
            /// 3. 注意：如果矩阵包含缩放，方向向量的长度会改变，
            /// 许多求交算法要求方向向量必须单位化,这里不做归一化，目的是计算出来的time在新的矩阵上依然可用
            /// _direction.normalize();
            return  *this;
        }
        /// <summary>
        /// 射线做矩阵变换
        /// 典型应用场景: 几何体相交计算
        /// </summary>
        /// <param name="m">变换矩阵</param>
        /// <returns>变换后的射线</returns>
        inline  auto    transformed(const tmat4<T>& m) const
        {
            tray<T>     result;

            /// <summary>
            /// 1. 起点（点）：受平移、旋转、缩放影响
            /// 在齐次坐标中，w分量为1
            /// </summary>
            tvec4<T>    worldOrigin =   tvec4<T>(this->_origin, T(1));
            result._origin          =   (m * worldOrigin);

            /// <summary>
            /// 2. 方向（向量）：仅受旋转、缩放影响，不受平移影响
            /// 在齐次坐标中，w分量为0
            /// </summary>
            tvec4<T> worldDir       =   tvec4<T>(this->_direction, T(0));
            result._direction       =   (m * worldDir);
            result._dirInverse      =   inverse(result._direction);
            /// 3. 注意：如果矩阵包含缩放，方向向量的长度会改变，
            /// 许多求交算法要求方向向量必须单位化,目的是计算出来的time在新的矩阵上依然可用
            /// result._direction.normalize();
            return  result;
        }
        /// <summary>
        /// 测试射线与轴对齐包围盒相交
        /// 内部直接转发到 intersectAabb(Slab 算法),避免两套实现不一致,
        /// 同时省去逐个面判断交点并重建 hitpoint 的开销
        /// </summary>
        /// <param name="box">待检测包围盒</param>
        /// <returns>first 表示是否相交,second 为最近的射线参数 t,可用 getPoint(t) 求交点</returns>
        inline  auto    intersects(const taabb3<T>& box) const
        {
            return  intersectAabb(box);
        }

        /// <summary>
        /// 射线与球相交测试
        /// </summary>
        /// <param name="center">球心</param>
        /// <param name="radius">球半径</param>
        /// <returns>first 表示是否相交,second 为最近的射线参数 t</returns>
        inline  auto    intersectSphere(const tvec3<T>& center, T radius)  const
        {
            const auto  raydir  =   _direction;
            // Adjust ray origin relative to sphere center
            const auto  rayorig =   _origin - center;
            const T     len     =   FE::length(rayorig) *  FE::length(rayorig);
            // Check origin inside first
            if (len <= radius * radius)
            {
                return std::pair<bool, T>(true, (T)0);
            }

            /// Mmm, quadratics
            /// Build coeffs which can be used with std quadratic solver
            /// ie t = (-b +/- sqrt(b*b + 4ac)) / 2a
            const   T   a   =   FE::dot(raydir, raydir);
            const   T   b   =   2 * FE::dot(rayorig, raydir);
            const   T   c   =   FE::dot(rayorig, rayorig) - radius * radius;
            const   T   d   =   (b*b) - (4 * a * c);
            if (d < 0)
            {
                // No intersection
                return std::pair<bool, T>(false, (T)0);
            }
            else
            {
                /// BTW, if d=0 there is one intersection, if d > 0 there are 2
                /// But we only want the closest one, so that's ok, just use the
                /// '-' version of the solver
                T   t = (-b - sqrt(d)) / (2 * a);
                if (t < 0)
                    t = (-b + sqrt(d)) / (2 * a);
                return std::pair<bool, T>(true, (T)t);
            }
        }

        /// <summary>
        /// 射线与椭球体相交测试,返回射线正方向上最近的交点。
        /// 实现原理:
        /// 设 w = _origin - center,d = _direction,把射线 p(t) = _origin + d*t 代入
        /// 椭球隐式方程 (x/rx)^2 + (y/ry)^2 + (z/rz)^2 = 1,得到关于 t 的一元二次方程:
        ///   A = dx^2/rx^2 + dy^2/ry^2 + dz^2/rz^2
        ///   B = 2 * (wx*dx/rx^2 + wy*dy/ry^2 + wz*dz/rz^2)
        ///   C = wx^2/rx^2 + wy^2/ry^2 + wz^2/rz^2 - 1
        /// 判别式 disc = B^2 - 4AC < 0 时无交点;
        /// 否则取最小非负根:起点在椭球外时返回进入点,起点在椭球内时返回穿出点,
        /// 两个根都为负说明交点在射线起点背后,判定为不相交。
        /// 注意:这里使用三轴半径 (rx,ry,rz),不是只取 x/z 两轴。
        /// </summary>
        /// <param name="ellip">待检测的椭球体(中心与三轴半径)</param>
        /// <param name="result">命中时返回最近交点,未命中时置为 (0,0,0)</param>
        /// <returns>true 表示射线正方向与椭球相交</returns>
        inline  bool    intersectEllipsoid(const tellipsoid<T>& ellip,tvec3<T>& result) const
        {
            result  =   tvec3<T>(T(0),T(0),T(0));

            const   tvec3<T>&   radius  =   ellip._radius;
            if (radius.x <= T(0) || radius.y <= T(0) || radius.z <= T(0))
                return  false;

            /// 逐轴半径平方的倒数,避免重复除法
            const   tvec3<T>    invR    =   tvec3<T>(T(1)/radius.x,T(1)/radius.y,T(1)/radius.z);
            const   tvec3<T>    invR2   =   invR * invR;
            const   tvec3<T>    w       =   _origin - ellip._center;

            const   T   A   =   _direction.x*_direction.x*invR2.x +
                                _direction.y*_direction.y*invR2.y +
                                _direction.z*_direction.z*invR2.z;
            /// 方向为零(非法射线)时退化,视为不相交
            if (A <= std::numeric_limits<T>::epsilon())
                return  false;

            const   T   B   =   T(2) * (w.x*_direction.x*invR2.x +
                                        w.y*_direction.y*invR2.y +
                                        w.z*_direction.z*invR2.z);
            const   T   C   =   w.x*w.x*invR2.x + w.y*w.y*invR2.y + w.z*w.z*invR2.z - T(1);

            const   T   disc    =   B*B - T(4)*A*C;
            if (disc < T(0))
                return  false;

            const   T   sqrtDisc    =   std::sqrt(disc);
            const   T   invTwoA     =   T(1) / (T(2) * A);
            T           t0          =   (-B - sqrtDisc) * invTwoA;
            const   T   t1          =   (-B + sqrtDisc) * invTwoA;

            /// 取最小非负根
            if (t0 < T(0))
                t0 = t1;
            if (t0 < T(0))
                return  false;

            result  =   _origin + _direction * t0;
            return  true;
        }
        /// <summary>
        /// 射线与平面的交点
        /// </summary>
        /// <param name="normal">平面法向量</param>
        /// <param name="pos">平面上的任意一点</param>
        /// <returns>first 表示是否相交,second 为射线参数 t</returns>
        inline  auto    intersectSurface(const tvec3<T>& normal, const tvec3<T>& pos)
        {
            const   T t =   dot(normal, pos - _origin) / dot(normal, _direction);
            if (t >= FLT_EPSILON)
                return std::pair<bool, T>(true, (T)t);
            else
                return std::pair<bool, T>(false,(T)0);
        }
        /// <summary>
        /// 射线与平面的交点
        /// </summary>
        /// <param name="normal">平面法向量</param>
        /// <param name="distance">平面到原点的距离</param>
        /// <returns>first 表示是否相交,second 为射线参数 t</returns>
        inline  auto    intersectSurface(const tvec3<T>& normal, T distance)
        {
            const   auto    pos =   normal * distance;
            const   T       t   =   dot(normal, pos - _origin) / dot(normal, _direction);
            if (t >= FLT_EPSILON)
                return  std::pair<bool, T>(true,    (T)t);
            else
                return  std::pair<bool, T>(false,   (T)0);
        }
        /// <summary>
        /// 射线与轴对齐包围盒(AABB)相交测试,采用 Slab(平板)算法:
        /// 分别求射线在 X/Y/Z 三个轴向上与 AABB 两块平行平面之间的参数区间 [t1,t2],
        /// 再将三个区间求交集,交集非空且位于射线正方向时即判定相交。
        /// 实现原理:
        /// 1. 构造时已缓存方向的逐分量倒数 _dirInverse,这里用乘法代替除法,
        ///    把每个轴 2 次除法降为 2 次乘法,是该方法高效的关键;
        /// 2. 每个轴先取 min(t1,t2)/max(t1,t2) 得到该轴区间的进入/离开参数,
        ///    再以 tmin = max(tmin, 进入参数)、tmax = min(tmax, 离开参数) 逐轴收缩;
        /// 3. 区间判断: tmax >= max(0, tmin) 表示三轴区间存在重叠且盒子不在射线后方;
        /// 4. 若 tmin > 0,射线起点在盒外,取 tmin 为进入盒子的参数;
        ///    否则起点在盒内(tmin < 0 < tmax),取 tmax 为穿出盒子的参数。
        /// 说明:
        /// - 方向分量接近 0 时 _dirInverse 对应分量为 inf,slab 计算会退化为该轴上的
        ///   平行平面判断,通常能正确处理;但若起点恰好落在该轴上某一平面上,
        ///   会出现 0 * inf = NaN,属于极端退化情况,常规拾取射线不会触发;
        /// - 返回的 t 以 _direction 为单位,方向未单位化时它不是真实距离。
        /// </summary>
        /// <param name="box">待检测的轴对齐包围盒,需与射线处于同一坐标空间</param>
        /// <returns>first 表示是否相交,second 为最近的射线参数 t</returns>
        inline  auto    intersectAabb(const taabb3<T>& box) const
        {
            const T tx1     =    (box._minimum.x - _origin.x) * _dirInverse.x;
            const T tx2     =    (box._maximum.x - _origin.x) * _dirInverse.x;

            T       tmin    =    (std::min)(tx1, tx2);
            T       tmax    =    (std::max)(tx1, tx2);

            // Y 轴区间
            const T ty1     =   (box._minimum.y - _origin.y) * _dirInverse.y;
            const T ty2     =   (box._maximum.y - _origin.y) * _dirInverse.y;

            tmin            =   (std::max)(tmin, (std::min)(ty1, ty2));
            tmax            =   (std::min)(tmax, (std::max)(ty1, ty2));

            // Z 轴区间
            const T tz1     =   (box._minimum.z - _origin.z) * _dirInverse.z;
            const T tz2     =   (box._maximum.z - _origin.z) * _dirInverse.z;

            tmin            =   (std::max)(tmin, (std::min)(tz1, tz2));
            tmax            =   (std::min)(tmax, (std::max)(tz1, tz2));

            /// 判断逻辑：
            /// 1. tmax >= max(0,tmin): 三轴区间存在重叠,且盒子不在射线后方
            /// 2. tmin > 0: 射线起点在盒子外,返回进入盒子的参数 tmin
            /// 3. tmin <= 0: 射线起点在盒子内部,返回穿出盒子的参数 tmax
            if (tmax >= (std::max)(T(0), tmin))
                return  std::pair<bool, T>(true, (tmin > 0) ? tmin : tmax);
            else
                return  std::pair<bool, T>(false, T(0));
        }
        /// <summary>
        /// 计算射线(Ray)上距离空间中给定点(point)最近的一个点
        /// </summary>
        /// <param name="point">空间中给定点</param>
        /// <returns>返回点</returns>
        inline  auto    closestPointToPoint(const tvec3<T>& point) const
        {
            /// 计算从射线的起点_origin 指向目标点 point 的向量
            const   auto    dir     =   point - _origin;
            /// 点积 Dot Product 计算该偏移向量在射线方向 _direction，通常为单位向量上的投影长度
            /// 如果在起点后方 dirDist < 0
            const   auto    dirDist =   FE::dot(dir,_direction);
            if (dirDist < 0)
                return  _origin;
            else
                return  _origin + _direction * dirDist;
        }
        /// <summary>
        /// 根据给定点重新计算方向
        /// </summary>
        /// <param name="v">目标点</param>
        /// <returns>自身引用</returns>
        inline  auto&   lookAt(const tvec3<T>& v)
        {
            _direction  =   FE::normalize(v - _origin);
            return  *this;
        }

        /// <summary>
        /// 计算一条射线（Ray）与一条线段（Segment）之间的最短距离的平方
        /// </summary>
        /// <param name="v0">Segment的端点</param>
        /// <param name="v1">Segment的端点</param>
        /// <param name="optionalPointOnSegment">输出线段距离射线最近的点</param>
        /// <param name="optionalPointOnRay">输出射线上距离线段最近的点</param>
        /// <returns>result.x 距离平方,result.y 射线的参数t,result.z 线段参数 t(以中心点为原点)</returns>
        inline  tvec3<T>    distanceSqToSegment(const tvec3<T>& v0, const tvec3<T>& v1, tvec3<T>* optionalPointOnSegment,tvec3<T>* optionalPointOnRay) const
        {
            /// from http://www.geometrictools.com/GTEngine/Include/Mathematics/GteDistRaySegment.h
            /// It returns the min distance between the ray and the segment
            /// defined by v0 and v1
            /// It can also set two optional targets :
            /// - The closest point on the ray
            /// - The closest point on the segment
            const   auto    segCenter   =   (v0 + v1) * T(0.5);
            const   auto    segDir      =   normalize(v1 - v0);
            const   auto    diff        =   _origin - segCenter;

            const   T       segExtent   =   FE::distance(v0,v1) * T(0.5);
            const   T       a01         =   -FE::dot(_direction,segDir);
            const   T       b0          =   FE::dot(diff,_direction);
            const   T       b1          =   -FE::dot(diff,segDir);
            const   T       c           =   FE::length2(diff);
            const   T       det         =   std::abs(T(1) - a01 * a01);

            T       s0              =   T(0);
            T       s1              =   T(0);
            T       sqrDist         =   T(0);
            T       extDet          =   T(0);
            if (det > 0)
            {
                // The ray and segment are not parallel.
                s0      =   a01 * b1 - b0;
                s1      =   a01 * b0 - b1;
                extDet  =   segExtent * det;

                if (s0 >= 0)
                {
                    if (s1 >= -extDet)
                    {
                        if (s1 <= extDet)
                        {
                            // region 0
                            // Minimum at interior points of ray and segment.
                            const T invDet = T(1) / det;
                            s0      *=  invDet;
                            s1      *=  invDet;
                            sqrDist =   s0 * (s0 + a01 * s1 + 2 * b0) + s1 * (a01 * s0 + s1 + 2 * b1) + c;
                        }
                        else
                        {
                            // region 1
                            s1      =   segExtent;
                            s0      =   (std::max)(T(0), -(a01 * s1 + b0));
                            sqrDist =   -s0 * s0 + s1 * (s1 + 2 * b1) + c;
                        }
                    }
                    else
                    {
                        // region 5
                        s1      =   -segExtent;
                        s0      =   (std::max)(T(0), -(a01 * s1 + b0));
                        sqrDist =   -s0 * s0 + s1 * (s1 + 2 * b1) + c;
                    }
                }
                else
                {
                    if (s1 <= -extDet)
                    {
                        // region 4
                        s0      =   (std::max)(T(0), -(-a01 * segExtent + b0));
                        s1      =   (s0 > 0) ? -segExtent : (std::min)((std::max)(-segExtent, -b1), segExtent);
                        sqrDist =   -s0 * s0 + s1 * (s1 + 2 * b1) + c;

                    }
                    else if (s1 <= extDet)
                    {
                        // region 3
                        s0      =   0;
                        s1      =   (std::min)((std::max)(-segExtent, -b1), segExtent);
                        sqrDist =   s1 * (s1 + 2 * b1) + c;

                    } else
                    {
                        // region 2
                        s0      =   (std::max)(T(0), -(a01 * segExtent + b0));
                        s1      =   (s0 > 0) ? segExtent : (std::min)((std::max)(-segExtent, -b1), segExtent);
                        sqrDist =   -s0 * s0 + s1 * (s1 + 2 * b1) + c;
                    }
                }
            }
            else
            {
                // Ray and segment are parallel.
                s1      =   (a01 > 0) ? -segExtent : segExtent;
                s0      =   (std::max)(T(0), -(a01 * s1 + b0));
                sqrDist =   -s0 * s0 + s1 * (s1 + 2 * b1) + c;
            }

            if (optionalPointOnRay)
                *optionalPointOnRay     =   _origin + _direction * s0;

            if (optionalPointOnSegment)
                *optionalPointOnSegment =   segCenter + segDir * s1;
            return tvec3<T>(sqrDist,s0,s1);
        }

        /// <summary>
        /// 射线与线段的距离平方(参数为两个端点的数组)
        /// </summary>
        /// <param name="segment">线段两个端点</param>
        /// <param name="pSegmentPoint">输出线段上最近点(可选)</param>
        /// <param name="pRayPoint">输出射线上最近点(可选)</param>
        /// <returns>与 distanceSqToSegment 相同的结果向量</returns>
        inline  tvec3<T>    distance2(const tvec3<T> segment[2]
                                    , tvec3<T>* pSegmentPoint = nullptr
                                    , tvec3<T>* pRayPoint = nullptr) const
        {
            return  distanceSqToSegment(segment[0],segment[1],pSegmentPoint,pRayPoint);
        }
        /// <summary>
        /// 射线与三角形相交计算
        /// </summary>
        /// <param name="v0">三角形顶点 0</param>
        /// <param name="v1">三角形顶点 1</param>
        /// <param name="v2">三角形顶点 2</param>
        /// <param name="t">输出射线参数</param>
        /// <param name="u">输出重心坐标 u</param>
        /// <param name="v">输出重心坐标 v</param>
        /// <returns>true 表示相交</returns>
        inline  bool    intersect(  const tvec3<T>& v0,
                                    const tvec3<T>& v1,
                                    const tvec3<T>& v2,
                                    T* t,
                                    T* u,
                                    T* v) const
        {
            return  intersectTriangle(_origin,_direction,v0,v1,v2,t,u,v);
        }
        /// <summary>
        /// 射线与三角形相交
        /// 如果dir有大小,可以计算线段与三角形的交点 orig:线段起点，线段终点: orig + dir,t >=0 && t<=1 有交点
        /// M?ller-Trumbore 算法。
        /// (S + t dot dir = v0 + u dot edge1 + v dot edge2)
        /// </summary>
        /// <param name="orig">线段起点</param>
        /// <param name="dir">如果dir有大小，orig认为是起点，终点: orig + dir</param>
        /// <param name="v0">三角形的顶点</param>
        /// <param name="v1">三角形的顶点</param>
        /// <param name="v2">三角形的顶点</param>
        /// <param name="t">线段上的点可表示为: P(t)=S+t(E-S))，其中 (t in [0,1] )</param>
        /// <param name="u">三角形上的点可表示为:T(u,v)=(1-u-v ) * v0 + u * v1 + v * v2)</param>
        /// <param name="v">三角形上的点可表示为:T(u,v)=(1-u-v ) * v0 + u * v1 + v * v2)</param>
        /// <returns>是否相交</returns>
        static  bool    intersectTriangle(  const tvec3<T>& orig,
                                            const tvec3<T>& dir,
                                            const tvec3<T>& v0,
                                            const tvec3<T>& v1,
                                            const tvec3<T>& v2,
                                            T* t,
                                            T* u,
                                            T* v)
        {
            // Find vectors for two edges sharing vert0
            const   auto    edge1 = v1 - v0;
            const   auto    edge2 = v2 - v0;
            // 算法。穆勒-特朗博尔
            // 线段上的点可表示为：   P(t)=S+t(E-S))，其中 (t in [0,1])
            // 三角形上的点可表示为：  T(u,v)=(1-u-v ) * V0+u * V1+v * V2)
            // 相交条件：?(u >= 0,v >= 0,u+v <= 1)
            // 交点在三角形内 (0 <= t <= 1) （交点在线段上）
            // Begin calculating determinant - also used to calculate U parameter
            const   auto    pvec    =   cross(dir, edge2);
            // If determinant is near zero, ray lies in plane of triangle
            T   det = dot(edge1, pvec);

            tvec3<T>    tvec;
            if (det > 0)
            {
                tvec = orig - v0;
            }
            else
            {
                tvec = v0 - orig;
                det = -det;
            }
            if (det < 1e-9)
                return false;
            // Calculate U parameter and test bounds
            *u = dot(tvec, pvec);
            if (*u < 0.0f || *u > det)
                return false;
            // Prepare to test V parameter
            const   auto    qvec    =   cross(tvec, edge1);
            // Calculate V parameter and test bounds
            *v = dot(dir, qvec);
            if (*v < T(0.0f) || *u + *v > det)
                return false;
            *t = dot(edge2, qvec);
            T   fInvDet = T(1.0) / det;
            *t *= fInvDet;
            *u *= fInvDet;
            *v *= fInvDet;

            return true;
        }
    };


    /// <summary>
    /// real 精度射线
    /// </summary>
    using   Ray     =   tray<real>;
    /// <summary>
    /// real 精度射线
    /// </summary>
    using   RayR    =   tray<real>;
    /// <summary>
    /// float 精度射线
    /// </summary>
    using   RayF    =   tray<float>;

}
