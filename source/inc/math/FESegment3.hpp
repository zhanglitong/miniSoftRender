#pragma once

#include "../FEMath.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace FE
{
    /// <summary>
    /// 三维线段:由起止点描述,提供长度、方向以及线段间最近点/距离
    /// </summary>
    template<typename T>
    class TSegment3
    {
    public:
        using Type     = T;
        using Point3   = tvec3<T>;
        using Point3x2 = std::pair<Point3, Point3>;

    protected:
        Point3 _pt0 = Point3(T(0));
        Point3 _pt1 = Point3(T(0));

    public:
        /// <summary>
        /// 默认构造:退化为原点处的零长度线段
        /// </summary>
        TSegment3() = default;
        /// <summary>
        /// 以起止点构造线段
        /// </summary>
        TSegment3(const Point3& pt0, const Point3& pt1)
            : _pt0(pt0), _pt1(pt1)
        {
        }
        /// <summary>
        /// 长度平方
        /// </summary>
        inline T length2() const
        {
            const Point3 diff = _pt1 - _pt0;
            return FE::dot(diff, diff);
        }
        /// <summary>
        /// 长度
        /// </summary>
        inline T length() const
        {
            return std::sqrt(length2());
        }
        /// <summary>
        /// 起点
        /// </summary>
        inline const Point3& start() const
        {
            return _pt0;
        }
        /// <summary>
        /// 终点
        /// </summary>
        inline const Point3& end() const
        {
            return _pt1;
        }
        /// <summary>
        /// 中心点
        /// </summary>
        inline Point3 center() const
        {
            return (_pt0 + _pt1) / T(2);
        }
        /// <summary>
        /// 单位方向,零长度线段返回零向量
        /// </summary>
        inline Point3 direction() const
        {
            const Point3 diff = _pt1 - _pt0;
            const T      len2 = FE::dot(diff, diff);
            if (len2 <= T(0))
                return Point3(T(0));
            return diff / std::sqrt(len2);
        }
        /// <summary>
        /// 返回两条线段的最近点对(第一项来自 this,第二项来自 right)。
        /// 采用 Ericson《Real-Time Collision Detection》5.1.9 的解析解,
        /// 先按无约束直线求参数,再按边界回夹,可处理平行/退化线段
        /// </summary>
        inline Point3x2 closestPoints(const TSegment3<T>& right) const
        {
            const Point3& p1 = _pt0;
            const Point3& q1 = _pt1;
            const Point3& p2 = right._pt0;
            const Point3& q2 = right._pt1;

            const Point3 d1 = q1 - p1;
            const Point3 d2 = q2 - p2;
            const Point3 r  = p1 - p2;

            const T a = FE::dot(d1, d1);
            const T e = FE::dot(d2, d2);
            const T f = FE::dot(d2, r);
            /// 退化阈值随长度量级缩放,避免大坐标下把短线段误判为零长度
            const T eps = (std::numeric_limits<T>::epsilon)() * (std::max)(T(1), (std::max)(a, e));

            T s = T(0);
            T t = T(0);
            if (a <= eps && e <= eps)
            {
                /// 两条线段都退化为点:最近点即两个起点
            }
            else if (a <= eps)
            {
                /// this 退化为点,投影到 right 上
                t = std::clamp(f / e, T(0), T(1));
            }
            else
            {
                const T c = FE::dot(d1, r);
                if (e <= eps)
                {
                    /// right 退化为点,投影到 this 上
                    s = std::clamp(-c / a, T(0), T(1));
                }
                else
                {
                    const T b     = FE::dot(d1, d2);
                    const T denom = a * e - b * b;
                    /// denom 接近 0 表示两线段平行,取 s=0 后由后续回夹修正
                    s = denom > eps ? std::clamp((b * f - c * e) / denom, T(0), T(1)) : T(0);
                    t = (b * s + f) / e;
                    if (t < T(0))
                    {
                        t = T(0);
                        s = std::clamp(-c / a, T(0), T(1));
                    }
                    else if (t > T(1))
                    {
                        t = T(1);
                        s = std::clamp((b - c) / a, T(0), T(1));
                    }
                }
            }
            Point3x2 result;
            result.first  = p1 + d1 * s;
            result.second = p2 + d2 * t;
            return result;
        }
        /// <summary>
        /// 两条线段最近距离的平方
        /// </summary>
        inline T distance2(const TSegment3<T>& right) const
        {
            const Point3x2 points = closestPoints(right);
            const Point3   diff   = points.first - points.second;
            return FE::dot(diff, diff);
        }
        /// <summary>
        /// 两条线段最近距离
        /// </summary>
        inline T distance(const TSegment3<T>& right) const
        {
            return std::sqrt(distance2(right));
        }
    };

    using Segment3f = TSegment3<float>;
    using Segment3r = TSegment3<real>;
}
