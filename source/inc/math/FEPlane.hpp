#pragma     once

#include    "glm/glm.hpp"
#include    "FEVec3.hpp"
#include    "FEMat4.hpp"
#include    "FEAabb3.hpp"

namespace   FE
{
    /// <summary>
    /// 平面:由单位法线与到原点的有符号距离定义,
    /// 提供点在面侧判定、线与球/AABB 求交、镜面反射矩阵等计算
    /// </summary>
    template<class T>
    class   tplane
    {
    public:
        /// <summary>
        /// The "positive side" of the plane is the half space to which the
        /// plane normal points. The "negative side" is the other half
        /// space. The flag "no side" indicates the plane itself.
        /// </summary>
        enum    Side : uint32_t
        {
            /// <summary>
            /// 点在平面上
            /// </summary>
            NO_SIDE         ,
            /// <summary>
            /// 点在法线正侧
            /// </summary>
            POSITIVE_SIDE   ,
            /// <summary>
            /// 点在法线负侧
            /// </summary>
            NEGATIVE_SIDE   ,
            /// <summary>
            /// 跨越平面(两侧都有)
            /// </summary>
            BOTH_SIDE       ,
        };
    public:
        /// <summary>
        /// 求交结果:first 表示是否相交,second 为交点
        /// </summary>
        using       Result  =   std::pair<bool,tvec3<T>>;
    public:
        /// <summary>
        /// 单位法线
        /// </summary>
        tvec3<T>    _normal;
        /// <summary>
        /// 到原点的有符号距离
        /// </summary>
        T           _distance;
    public:
        /// <summary>
        /// 构造零平面(法线为 0,距离为 0)
        /// </summary>
        tplane()
        {
            _normal     =   tvec3<T>(0, 0, 0);
            _distance   =   0.0f;
        }
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="right">源平面</param>
        tplane(const tplane& right)
        {
            _normal     =   right._normal;
            _distance   =   right._distance;
        }
        /// <summary>
        /// Construct a plane through a normal, and a distance to move the plane along the normal.
        /// </summary>
        /// <param name="rkNormal">单位法线</param>
        /// <param name="fConstant">沿法线的偏移</param>
        tplane(const tvec3<T>& rkNormal, T fConstant)
        {
            _normal     =   rkNormal;
            _distance   =   -fConstant;
        }
        /// <summary>
        /// Construct a plane using the 4 constants directly
        /// </summary>
        /// <param name="x">法线 x</param>
        /// <param name="y">法线 y</param>
        /// <param name="z">法线 z</param>
        /// <param name="o">平面常数项</param>
        tplane(T x, T y, T z, T o)
        {
            _normal     =   tvec3<T>(x, y, z);
            T invLen    =   T(1.0) / length(_normal);
            _normal     *=  invLen;
            _distance   =   o * invLen;
        }
        /// <summary>
        /// 由法线与平面上一点构造
        /// </summary>
        /// <param name="rkNormal">法线</param>
        /// <param name="rkPoint">平面上的点</param>
        tplane(const tvec3<T>& rkNormal, const tvec3<T>& rkPoint)
        {
            redefine(rkNormal, rkPoint);
        }
        /// <summary>
        /// 由平面上的三个点构造
        /// </summary>
        /// <param name="rkPoint0">平面上的点 0</param>
        /// <param name="rkPoint1">平面上的点 1</param>
        /// <param name="rkPoint2">平面上的点 2</param>
        tplane(const tvec3<T>& rkPoint0, const tvec3<T>& rkPoint1, const tvec3<T>& rkPoint2)
        {
            redefine(rkPoint0, rkPoint1, rkPoint2);
        }
        /// <summary>
        /// 到点的距离
        /// </summary>
        /// <param name="pos">待检测点</param>
        /// <returns>有符号距离(正侧为正)</returns>
        inline  T       distance(const tvec3<T> &pos) const
        {
            return  dot(_normal, pos) + _distance;
        }
        /// <summary>
        /// 面的法线
        /// </summary>
        /// <returns>单位法线</returns>
        inline  auto    normal() const
        {
            return  _normal;
        }
        /// <summary>
        /// 判断点位于平面的哪一侧
        /// </summary>
        /// <param name="rkPoint">待检测点</param>
        /// <returns>POSITIVE_SIDE/NEGATIVE_SIDE/NO_SIDE</returns>
        inline  Side    getSide(const tvec3<T>& rkPoint) const
        {
            T fDistance = distance(rkPoint);

            if (fDistance < (T)(0.0))
                return tplane::NEGATIVE_SIDE;

            if (fDistance > (T)(0.0))
                return tplane::POSITIVE_SIDE;

            return tplane::NO_SIDE;
        }
        /// <summary>
        /// 移动面偏移量
        /// </summary>
        /// <param name="off">位移向量</param>
        inline  void    translate(const tvec3<T> &off)
        {
            _distance   = _distance - dot(_normal,off);
        }
        /// <summary>
        /// 判断与盒子(中心+半长)的相对位置
        /// </summary>
        /// <param name="centre">盒子中心</param>
        /// <param name="halfSize">盒子半长</param>
        /// <returns>POSITIVE_SIDE/NEGATIVE_SIDE/BOTH_SIDE</returns>
        inline  Side    getSide(const tvec3<T>& centre, const tvec3<T>& halfSize) const
        {
            // Calculate the distance between box centre and the plane
            float dist = distance(centre);

            // Calculate the maximise allows absolute distance for
            // the distance between box centre and plane
            // float maxAbsDist = _normal.absDot(halfSize);
            float maxAbsDist = dot(_normal, halfSize);

            if (dist < -maxAbsDist)
                return tplane::NEGATIVE_SIDE;

            if (dist > +maxAbsDist)
                return tplane::POSITIVE_SIDE;

            return tplane::BOTH_SIDE;
        }
        /// <summary>
        /// 根据给定的三个点定义个面
        /// </summary>
        /// <param name="pt0">平面上的点 0</param>
        /// <param name="pt1">平面上的点 1</param>
        /// <param name="pt2">平面上的点 2</param>
        inline  void    redefine(const tvec3<T>& pt0, const tvec3<T>& pt1, const tvec3<T>& pt2)
        {
            const auto  kEdge1  =   pt1 - pt0;
            const auto  kEdge2  =   pt2 - pt0;
            _normal             =   cross(kEdge1, kEdge2);
            _normal             =   normalize(_normal);
            _distance           =   -dot(_normal, pt0);
        }
        /// <summary>
        /// Redefine this plane based on a normal and a point
        /// </summary>
        /// <param name="vNormal">法线</param>
        /// <param name="vPoint">平面上的点</param>
        inline  void    redefine(const tvec3<T>& vNormal, const tvec3<T>& vPoint)
        {
            _normal     =   vNormal;
            _distance   =   -dot(vNormal, vPoint);
        }
        /// <summary>
        /// 获取点到面上投影
        /// 算法:点到直线的距离 distance(p); distance(p) * _normal,类似 t * dir;
        /// 从p - t * dir，得到平面上的点。
        /// </summary>
        /// <param name="p">待投影点</param>
        /// <returns>点在平面上的投影</returns>
        inline  auto    project(const tvec3<T>& p) const
        {
            return p - _normal * distance(p);
        }
        /// <summary>
        /// 平面与线段相交测试
        /// </summary>
        /// <param name="p0">线段的两个端点</param>
        /// <param name="p1">线段的两个端点</param>
        /// <returns>std::pair<bool,tvec3<T>>,是否相交，以及交点</returns>
        inline  auto    intersectLine(const tvec3<T>& p0,const tvec3<T>& p1) const
        {
            const   auto    direction   =   p1 - p0;
            const   auto    denominator =   _normal.dot(direction);

            /// line is coplanar, return origin
            if (denominator == 0)
            {
                return  std::pair<bool,tvec3<T>>(true,p1);
            }
            const auto  t   =   -(p1.dot(this->_normal) + this->_distance) / denominator;

            if (t < 0 || t > 1)
                return  std::pair<bool,tvec3<T>>(false,{});
            else
                return  p0 + direction * t;
        }
        /// <summary>
        /// 检测线段与平面相交速度快，不计算交点
        /// </summary>
        /// <param name="vStart">线段起点</param>
        /// <param name="vEnd">线段终点</param>
        /// <returns>true 表示线段跨越平面</returns>
        inline  bool    intersectsLine(const tvec3<T>& vStart,const tvec3<T>& vEnd) const
        {
            const auto signS    =   distance(vStart);
            const auto signE    =   distance(vEnd);

            return (signS < 0 && signE > 0) || (signE < 0 && signS > 0);
        }
        /// <summary>
        /// 平面与球体相交
        /// </summary>
        /// <param name="vCenter">球体中心点</param>
        /// <param name="radius">球体半径</param>
        /// <returns>true/false</returns>
        inline  bool    intersectsSphere(const tvec3<T>& vCenter,const T& radius) const
        {
            return  (std::abs)(distance(vCenter)) <= radius;
        }
        /// <summary>
        /// 平面与包围盒相交计算
        /// </summary>
        /// <param name="aabb">待检测的包围盒</param>
        /// <returns>true 表示平面与包围盒相交</returns>
        inline  bool    intersectsAABB(const taabb3<T>& aabb)
        {
            /// 计算AABB中心
            const auto  center  =   aabb.center();
            /// 计算AABB半长
            /// const auto  extent  =   aabb.getHalfSize();
            /// 与下面等价，性能更好
            const auto  extent  =   aabb._maximum - center;
            /// extent : e;
            /// 根据几何投影原理,一个 AABB 在任意向量 N 上的最大投影半径 r 等于
            /// 如果(N.x) 是正的,就选 + e.x
            /// 如果(N.x) 是负的,就选 - e.x
            /// 这等价于对每一项取绝对值：
            /// r   =   e.x·|N.x| + e.y·|N.y| + e.z·|N.z|
            /// 计算投影半径
            const auto  radius  =   extent.x * (std::abs)(_normal.x) +
                extent.y * (std::abs)(_normal.y) +
                extent.z * (std::abs)(_normal.z);
            /// 计算距离
            const auto  dist    =   distance(center);
            return  (std::abs)(dist) <= radius;
        }
        /// <summary>
        ///  Normalises the plane.
        ///  This method normalises the plane's normal and the length scale of d
        ///  is as well.
        ///  @note
        ///  This function will not crash for zero-sized vectors, but there
        ///  will be no changes made to their components.
        ///  @returns The previous length of the plane's normal.
        /// </summary>
        /// <returns>归一化前的法线长度</returns>
        inline  float   normalise(void)
        {
            float fLength = _normal.length();

            // Will also work for zero-sized vectors, but will change nothing
            if (fLength > 1e-08f)
            {
                float fInvLength = 1.0f / fLength;
                _normal *= fInvLength;
                _distance *= fInvLength;
            }
            return fLength;
        }
        /// <summary>
        /// 平面相等比较
        /// </summary>
        /// <param name="right">另一平面</param>
        /// <returns>true 表示法线与距离均相同</returns>
        inline  bool    operator==(const tplane& right) const
        {
            return (right._distance == _distance && right._normal == _normal);
        }
        /// <summary>
        /// 平面不等比较
        /// </summary>
        /// <param name="right">另一平面</param>
        /// <returns>true 表示法线或距离不同</returns>
        inline  bool    operator!=(const tplane& right) const
        {
            return (right._distance != _distance && right._normal != _normal);
        }
        /// <summary>
        /// 计算镜面反射矩阵
        /// </summary>
        /// <returns>关于该平面的 4x4 反射矩阵</returns>
        inline  auto    reflectionMatrix()
        {
#if 0
            /// row major order
            return tmat4<T>(
                -2 * p._normal.x * p._normal.x + 1, -2 * p._normal.x * p._normal.y,     -2 * p._normal.x * p._normal.z,     -2 * p._normal.x * p._distance,
                -2 * p._normal.y * p._normal.x,     -2 * p._normal.y * p._normal.y + 1, -2 * p._normal.y * p._normal.z,     -2 * p._normal.y * p._distance,
                -2 * p._normal.z * p._normal.x,     -2 * p._normal.z * p._normal.y,     -2 * p._normal.z * p._normal.z + 1, -2 * p._normal.z * p._distance,
                0.0f,                               0,                                  0.0f,                               1.0f);
#endif
            /// col major order
            return tmat4<T>(
                -2 * _normal.x * _normal.x + 1, -2 * _normal.y * _normal.x,     -2 * _normal.z * _normal.x,     0,
                -2 * _normal.x * _normal.y,     -2 * _normal.y * _normal.y + 1, -2 * _normal.z * _normal.y,     0,
                -2 * _normal.x * _normal.z,     -2 * _normal.y * _normal.z,     -2 * _normal.z * _normal.z + 1, 0,
                -2 * _normal.x * _distance,     -2 * _normal.y * _distance,     -2 * _normal.z * _distance,     1);
        }
    public:
        /// <summary>
        /// 求三个面的交点
        /// 给定三个平面，其法线分别为 n1,n2,n3，距离原点的偏移量为d1,d2,d3
        /// 平面方程为 n· P + d=0 )，它们的交点 P 可以通过以下公式计算
        ///  P = (-d1 * (n2 x n3) - d2(n3 x n1) - d3(n1 x n2))/(n1·(n2 x n3))
        /// </summary>
        /// <param name="p1">平面 1</param>
        /// <param name="p2">平面 2</param>
        /// <param name="p3">平面 3</param>
        /// <returns>first 表示相交,second 为交点</returns>
        static  Result  intersectPlanes(const tplane<T>& p1,const tplane<T>& p2,const tplane<T>& p3)
        {
            const auto& n1  =   p1._normal;
            const auto& n2  =   p2._normal;
            const auto& n3  =   p3._normal;

            const auto  c12 =   cross(n1, n2);
            const auto  c23 =   cross(n2, n3);
            const auto  c31 =   cross(n3, n1);

            const auto  det =   dot(n1, c23);

            // 如果 det 趋近于 0，说明平面平行或共线，但在合法视锥体中不会发生
            if (std::abs(det) < T(1e-8f))
                return {false,tvec3<T>(0)};
            T       detInv  =   T(1.0f)/det;
            auto    temp    =   (c23 * -p1._distance) + (c31 * -p2._distance) + (c12 * -p3._distance);
                    temp    *=  detInv;
            return  {true,temp};
        }
    };

    /// <summary>
    /// real 精度平面
    /// </summary>
    using   PlaneR  =   tplane<real>;
    /// <summary>
    /// float 精度平面
    /// </summary>
    using   PlaneF  =   tplane<float>;
}
