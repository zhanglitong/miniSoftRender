#pragma once

#include "../FEMath.hpp"
#include "FESegment3.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace FE
{
    /// <summary>
    /// 三维三角形:提供法线/面积/包围盒,以及三角形之间的相交与最近距离
    /// </summary>
    template<class T>
    class TTriangle3
    {
    public:
        using Type    = T;
        using Point3  = tvec3<T>;
        using Point3s = std::array<Point3, 3>;
        using Box     = taabb3<T>;
        using Result  = std::pair<bool, T>;

    protected:
        Point3s _points;

    public:
        /// <summary>
        /// 默认构造:退化三角形
        /// </summary>
        TTriangle3()
            : _points{Point3(T(0)), Point3(T(0)), Point3(T(0))}
        {
        }
        /// <summary>
        /// 由三个顶点构造
        /// </summary>
        TTriangle3(const Point3& v0, const Point3& v1, const Point3& v2)
            : _points{v0, v1, v2}
        {
        }
        /// <summary>
        /// 由顶点数组构造
        /// </summary>
        TTriangle3(const Point3* pList)
            : _points{pList[0], pList[1], pList[2]}
        {
        }
        /// <summary>
        /// 顶点数据
        /// </summary>
        inline const Point3* data() const
        {
            return _points.data();
        }
        /// <summary>
        /// 顶点数组
        /// </summary>
        inline const Point3s& points() const
        {
            return _points;
        }
        /// <summary>
        /// 顶点访问(只读)
        /// </summary>
        inline const Point3& operator[](size_t id) const
        {
            return _points[id];
        }
        /// <summary>
        /// 顶点访问(可写)
        /// </summary>
        inline Point3& operator[](size_t id)
        {
            return _points[id];
        }
        /// <summary>
        /// 中心点
        /// </summary>
        inline Point3 center() const
        {
            return (_points[0] + _points[1] + _points[2]) / T(3);
        }
        /// <summary>
        /// 三角形面积
        /// </summary>
        inline T area() const
        {
            return area(_points[0], _points[1], _points[2]);
        }
        /// <summary>
        /// 面法线(单位化)
        /// </summary>
        inline Point3 normal() const
        {
            return normal(_points[0], _points[1], _points[2]);
        }
        /// <summary>
        /// 三角形包围盒
        /// </summary>
        inline Box aabb() const
        {
            Box result;
            result.merge(_points[0]);
            result.merge(_points[1]);
            result.merge(_points[2]);
            return result;
        }
        /// <summary>
        /// 三角形上与指定点最近的点(按 Voronoi 区域判定顶点/边/面),
        /// 参考 Christer Ericson《Real-Time Collision Detection》5.1.5
        /// </summary>
        inline Point3 closestPointToPoint(const Point3& p) const
        {
            const Point3& a = _points[0];
            const Point3& b = _points[1];
            const Point3& c = _points[2];

            const Point3 ab = b - a;
            const Point3 ac = c - a;
            const Point3 ap = p - a;
            const T      d1 = FE::dot(ab, ap);
            const T      d2 = FE::dot(ac, ap);
            /// 顶点 A 区域
            if (d1 <= T(0) && d2 <= T(0))
                return a;

            const Point3 bp = p - b;
            const T      d3 = FE::dot(ab, bp);
            const T      d4 = FE::dot(ac, bp);
            /// 顶点 B 区域
            if (d3 >= T(0) && d4 <= d3)
                return b;

            /// AB 边区域
            const T vc = d1 * d4 - d3 * d2;
            if (vc <= T(0) && d1 >= T(0) && d3 <= T(0))
            {
                const T v = d1 / (d1 - d3);
                return a + ab * v;
            }

            const Point3 cp = p - c;
            const T      d5 = FE::dot(ab, cp);
            const T      d6 = FE::dot(ac, cp);
            /// 顶点 C 区域
            if (d6 >= T(0) && d5 <= d6)
                return c;

            /// AC 边区域
            const T vb = d5 * d2 - d1 * d6;
            if (vb <= T(0) && d2 >= T(0) && d6 <= T(0))
            {
                const T w = d2 / (d2 - d6);
                return a + ac * w;
            }

            /// BC 边区域
            const T va = d3 * d6 - d5 * d4;
            if (va <= T(0) && (d4 - d3) >= T(0) && (d5 - d6) >= T(0))
            {
                const T w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
                return b + (c - b) * w;
            }

            /// 面区域
            const T denom = T(1) / (va + vb + vc);
            const T v     = vb * denom;
            const T w     = vc * denom;
            return a + ab * v + ac * w;
        }
        /// <summary>
        /// 应用矩阵变换
        /// </summary>
        inline TTriangle3<T>& tranform(const tmat4<T>& mat)
        {
            for (auto& var : _points)
                var = Point3(mat * tvec4<T>(var, T(1)));
            return *this;
        }
        /// <summary>
        /// 应用矩阵变换(其他数值类型)
        /// </summary>
        template<class U>
        inline TTriangle3<T>& tranform(const tmat4<U>& mat)
        {
            for (auto& var : _points)
                var = Point3(mat * tvec4<U>(tvec3<U>(var), U(1)));
            return *this;
        }
        /// <summary>
        /// 返回变换后的新三角形
        /// </summary>
        inline TTriangle3<T> tranformed(const tmat4<T>& mat) const
        {
            TTriangle3<T> result = *this;
            result.tranform(mat);
            return result;
        }
        /// <summary>
        /// 返回变换后的新三角形(其他数值类型)
        /// </summary>
        template<class U>
        inline TTriangle3<T> tranformed(const tmat4<U>& mat) const
        {
            TTriangle3<T> result = *this;
            result.tranform<U>(mat);
            return result;
        }

    public:
        /// <summary>
        /// 由三个顶点计算单位法线
        /// </summary>
        static inline Point3 normal(const Point3& v0, const Point3& v1, const Point3& v2)
        {
            return FE::normalize(FE::cross(v1 - v0, v2 - v0));
        }
        /// <summary>
        /// 由三个顶点计算面积
        /// </summary>
        static inline T area(const Point3& A, const Point3& B, const Point3& C)
        {
            return FE::length(FE::cross(B - A, C - A)) * T(0.5);
        }
    };

    using Triangle3f = TTriangle3<float>;
    using Triangle3r = TTriangle3<real>;

    namespace detail
    {
        /// <summary>
        /// 重心坐标判断点是否在三角形内
        /// </summary>
        template<typename T>
        inline bool insideTriangle(const tvec3<T>& A, const tvec3<T>& B, const tvec3<T>& C, const tvec3<T>& P)
        {
            const tvec3<T> v0 = C - A;
            const tvec3<T> v1 = B - A;
            const tvec3<T> v2 = P - A;

            const T dot00 = FE::dot(v0, v0);
            const T dot01 = FE::dot(v0, v1);
            const T dot02 = FE::dot(v0, v2);
            const T dot11 = FE::dot(v1, v1);
            const T dot12 = FE::dot(v1, v2);

            const T denom = dot00 * dot11 - dot01 * dot01;
            if (denom == T(0))
                return false;
            const T invDeno = T(1) / denom;
            const T u       = (dot11 * dot02 - dot01 * dot12) * invDeno;
            if (u < T(0) || u > T(1))
                return false;
            const T v = (dot00 * dot12 - dot01 * dot02) * invDeno;
            if (v < T(0) || v > T(1))
                return false;
            return u + v <= T(1);
        }
        /// <summary>
        /// 三角形 V 与三角形 U 所在平面相交的交线段
        /// </summary>
        template<typename T>
        inline bool intersectPlane(const tvec3<T> U[3], const tvec3<T> V[3], tvec3<T> segment[2])
        {
            const tvec3<T> edge1 = U[1] - U[0];
            const tvec3<T> edge2 = U[2] - U[0];
            const tvec3<T> N     = FE::normalize(FE::cross(edge1, edge2));

            T   d[3]     = {T(0), T(0), T(0)};
            int positive = 0;
            int negative = 0;

            for (int i = 0; i < 3; ++i)
            {
                d[i] = FE::dot(N, V[i] - U[0]);
                if (d[i] > T(0))
                    ++positive;
                else if (d[i] < T(0))
                    ++negative;
            }
            if (positive == 0 || negative == 0)
                return false;

            if (positive == 2)
            {
                if (d[0] < T(0))
                {
                    segment[0] = (d[1] * V[0] - d[0] * V[1]) / (d[1] - d[0]);
                    segment[1] = (d[2] * V[0] - d[0] * V[2]) / (d[2] - d[0]);
                }
                else if (d[1] < T(0))
                {
                    segment[0] = (d[0] * V[1] - d[1] * V[0]) / (d[0] - d[1]);
                    segment[1] = (d[2] * V[1] - d[1] * V[2]) / (d[2] - d[1]);
                }
                else
                {
                    segment[0] = (d[0] * V[2] - d[2] * V[0]) / (d[0] - d[2]);
                    segment[1] = (d[1] * V[2] - d[2] * V[1]) / (d[1] - d[2]);
                }
            }
            else if (negative == 2)
            {
                if (d[0] > T(0))
                {
                    segment[0] = (d[1] * V[0] - d[0] * V[1]) / (d[1] - d[0]);
                    segment[1] = (d[2] * V[0] - d[0] * V[2]) / (d[2] - d[0]);
                }
                else if (d[1] > T(0))
                {
                    segment[0] = (d[0] * V[1] - d[1] * V[0]) / (d[0] - d[1]);
                    segment[1] = (d[2] * V[1] - d[1] * V[2]) / (d[2] - d[1]);
                }
                else
                {
                    segment[0] = (d[0] * V[2] - d[2] * V[0]) / (d[0] - d[2]);
                    segment[1] = (d[1] * V[2] - d[2] * V[1]) / (d[1] - d[2]);
                }
            }
            else
            {
                /// 一正一负一零
                if (d[0] == T(0))
                {
                    segment[0] = V[0];
                    segment[1] = (d[2] * V[1] - d[1] * V[2]) / (d[2] - d[1]);
                }
                else if (d[1] == T(0))
                {
                    segment[0] = V[1];
                    segment[1] = (d[0] * V[2] - d[2] * V[0]) / (d[0] - d[2]);
                }
                else
                {
                    segment[0] = V[2];
                    segment[1] = (d[1] * V[0] - d[0] * V[1]) / (d[1] - d[0]);
                }
            }
            return true;
        }
        /// <summary>
        /// 两三角形相交核心:双向求交线段后投影到交线方向判断区间重叠
        /// </summary>
        template<typename T, bool bResult>
        inline bool triangleIntersect(const TTriangle3<T>& l, const TTriangle3<T>& r,
                                      tvec3<T>* v0, tvec3<T>* v1)
        {
            tvec3<T>        S0[2];
            tvec3<T>        S1[2];
            const tvec3<T>* U = l.data();
            const tvec3<T>* V = r.data();
            if (!(intersectPlane(V, U, S0) && intersectPlane(U, V, S1)))
                return false;

            const tvec3<T> uNormal = FE::cross(U[1] - U[0], U[2] - U[0]);
            const tvec3<T> vNormal = FE::cross(V[1] - V[0], V[2] - V[0]);
            tvec3<T>       D       = FE::cross(uNormal, vNormal);
            /// 平行(共面)情形交由调用方处理,这里只处理真正相交
            if (FE::dot(D, D) < T(1e-8))
                return false;
            D = FE::normalize(D);

            const tvec3<T> A = T(0.25) * (S0[0] + S0[1] + S1[0] + S1[1]);

            const T t00 = FE::dot(D, S0[0] - A);
            const T t01 = FE::dot(D, S0[1] - A);
            const T t10 = FE::dot(D, S1[0] - A);
            const T t11 = FE::dot(D, S1[1] - A);

            const T i0min = (std::min)(t00, t01);
            const T i0max = (std::max)(t00, t01);
            const T i1min = (std::min)(t10, t11);
            const T i1max = (std::max)(t10, t11);

            const bool result = (i0max > i1min && i0min < i1max);
            if constexpr (bResult)
            {
                if (result)
                {
                    *v0 = A + (std::min)(i0max, i1max) * D;
                    *v1 = A + (std::max)(i0min, i1min) * D;
                }
            }
            return result;
        }
        /// <summary>
        /// 三角形-三角形最近距离平方
        /// </summary>
        template<class T>
        inline T triangleDistance2(const std::array<tvec3<T>, 3>& p, const std::array<tvec3<T>, 3>& q, tvec3<T>& closedPt0, tvec3<T>& closedPt1)
        {
            std::array<tvec3<T>, 3> Sv;
            Sv[0] = p[1] - p[0];
            Sv[1] = p[2] - p[1];
            Sv[2] = p[0] - p[2];

            std::array<tvec3<T>, 3> Tv;
            Tv[0] = q[1] - q[0];
            Tv[1] = q[2] - q[1];
            Tv[2] = q[0] - q[2];

            bool     shownDisjoint = false;
            auto     minDD         = (std::numeric_limits<T>::max)();
            tvec3<T> result0;
            tvec3<T> result1;
            for (uint32 i = 0; i < 3; ++i)
            {
                for (uint32 j = 0; j < 3; ++j)
                {
                    /// 两条边分别作为线段求最近点对
                    const TSegment3<T> seg1(p[i], p[i] + Sv[i]);
                    const TSegment3<T> seg2(q[j], q[j] + Tv[j]);
                    const auto         result = seg1.closestPoints(seg2);
                    const tvec3<T>&    cp     = result.first;
                    const tvec3<T>&    cq     = result.second;
                    const tvec3<T>     V      = cq - cp;
                    const auto         dd     = FE::dot(V, V);

                    if (dd <= minDD)
                    {
                        minDD     = dd;
                        uint32 id = i + 2;
                        if (id >= 3)
                            id -= 3;
                        tvec3<T> Z = p[id] - cp;
                        auto     a = FE::dot(Z, V);
                        id         = j + 2;
                        if (id >= 3)
                            id -= 3;
                        Z      = q[id] - cq;
                        auto b = FE::dot(Z, V);

                        if ((a <= T(0)) && (b >= T(0)))
                        {
                            closedPt0 = cp;
                            closedPt1 = cq;
                            return FE::dot(V, V);
                        }
                        result0 = cp;
                        result1 = cq;

                        if (a <= T(0))
                            a = T(0);
                        else if (b > T(0))
                            b = T(0);
                        if ((minDD - a + b) > T(0))
                            shownDisjoint = true;
                    }
                }
            }

            const auto Sn  = FE::cross(Sv[0], Sv[1]);
            const auto Snl = FE::dot(Sn, Sn);
            if (Snl > T(1e-15))
            {
                const tvec3<T> Tp(FE::dot(p[0] - q[0], Sn), FE::dot(p[0] - q[1], Sn), FE::dot(p[0] - q[2], Sn));

                int index = -1;
                if ((Tp[0] > T(0)) && (Tp[1] > T(0)) && (Tp[2] > T(0)))
                {
                    index = Tp[0] < Tp[1] ? 0 : 1;
                    if (Tp[2] < Tp[index])
                        index = 2;
                }
                else if ((Tp[0] < T(0)) && (Tp[1] < T(0)) && (Tp[2] < T(0)))
                {
                    index = Tp[0] > Tp[1] ? 0 : 1;
                    if (Tp[2] > Tp[index])
                        index = 2;
                }

                if (index >= 0)
                {
                    shownDisjoint          = true;
                    const tvec3<T>& qIndex = q[index];

                    tvec3<T> V = qIndex - p[0];
                    tvec3<T> Z = FE::cross(Sn, Sv[0]);
                    if (FE::dot(V, Z) > T(0))
                    {
                        V = qIndex - p[1];
                        Z = FE::cross(Sn, Sv[1]);
                        if (FE::dot(V, Z) > T(0))
                        {
                            V = qIndex - p[2];
                            Z = FE::cross(Sn, Sv[2]);
                            if (FE::dot(V, Z) > T(0))
                            {
                                const auto cp   = qIndex + Sn * Tp[index] / Snl;
                                const auto cq   = qIndex;
                                const auto diff = cp - cq;
                                closedPt0       = cp;
                                closedPt1       = cq;
                                return FE::dot(diff, diff);
                            }
                        }
                    }
                }
            }

            const auto Tn  = FE::cross(Tv[0], Tv[1]);
            const auto Tnl = FE::dot(Tn, Tn);
            if (Tnl > T(1e-15))
            {
                const tvec3<T> Sp(FE::dot(q[0] - p[0], Tn), FE::dot(q[0] - p[1], Tn), FE::dot(q[0] - p[2], Tn));

                int index = -1;
                if ((Sp[0] > T(0)) && (Sp[1] > T(0)) && (Sp[2] > T(0)))
                {
                    index = Sp[0] < Sp[1] ? 0 : 1;
                    if (Sp[2] < Sp[index])
                        index = 2;
                }
                else if ((Sp[0] < T(0)) && (Sp[1] < T(0)) && (Sp[2] < T(0)))
                {
                    index = Sp[0] > Sp[1] ? 0 : 1;
                    if (Sp[2] > Sp[index])
                        index = 2;
                }

                if (index >= 0)
                {
                    shownDisjoint          = true;
                    const tvec3<T>& pIndex = p[index];

                    tvec3<T> V = pIndex - q[0];
                    tvec3<T> Z = FE::cross(Tn, Tv[0]);
                    if (FE::dot(V, Z) > T(0))
                    {
                        V = pIndex - q[1];
                        Z = FE::cross(Tn, Tv[1]);
                        if (FE::dot(V, Z) > T(0))
                        {
                            V = pIndex - q[2];
                            Z = FE::cross(Tn, Tv[2]);
                            if (FE::dot(V, Z) > T(0))
                            {
                                const auto cp   = pIndex;
                                const auto cq   = pIndex + Tn * Sp[index] / Tnl;
                                const auto diff = cp - cq;
                                closedPt0       = cp;
                                closedPt1       = cq;
                                return FE::dot(diff, diff);
                            }
                        }
                    }
                }
            }

            if (shownDisjoint)
            {
                closedPt0 = result0;
                closedPt1 = result1;
                return minDD;
            }
            return T(0);
        }
    }

    /// <summary>
    /// 点是否在三角形内
    /// </summary>
    template<typename T>
    inline bool pointInTriangle(const tvec3<T>& pt, const TTriangle3<T>& triangle)
    {
        return detail::insideTriangle<T>(triangle.points()[0], triangle.points()[1], triangle.points()[2], pt);
    }
    /// <summary>
    /// 两个三角形的最近距离平方,同时输出最近点对;返回 0 表示相交/接触
    /// </summary>
    template<typename T>
    inline T distance2(const TTriangle3<T>& tri0, const TTriangle3<T>& tri1,
                       tvec3<T>& pt0, tvec3<T>& pt1)
    {
        return detail::triangleDistance2<T>(tri0.points(), tri1.points(), pt0, pt1);
    }
    /// <summary>
    /// 两个三角形是否相交
    /// </summary>
    template<typename T>
    inline bool intersect(const TTriangle3<T>& l, const TTriangle3<T>& r)
    {
        return detail::triangleIntersect<T, false>(l, r, nullptr, nullptr);
    }
    /// <summary>
    /// 两个三角形是否相交,同时输出交线段端点
    /// </summary>
    template<typename T>
    inline bool intersect(const TTriangle3<T>& l, const TTriangle3<T>& r,
                          tvec3<T>* v0, tvec3<T>* v1)
    {
        return detail::triangleIntersect<T, true>(l, r, v0, v1);
    }
}
