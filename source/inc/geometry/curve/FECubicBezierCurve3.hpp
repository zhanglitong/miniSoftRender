#pragma     once

#include    "FECurve.hpp"

namespace   FE
{
    /// <summary>
    /// 3D 三次贝塞尔曲线模板, 移植自 three.js r160 extras/curves/CubicBezierCurve3.js
    /// B(t) = (1-t)^3 v0 + 3(1-t)^2 t v1 + 3(1-t)t^2 v2 + t^3 v3
    /// 模板参数 T: 浮点类型(float/double)
    /// </summary>
    template<typename T>
    class   FECubicBezierCurve3T :public FECurveT<T>
    {
    public:
        using   Point   =   tvec3<T>;

        /// <summary>
        /// 起点
        /// </summary>
        Point   v0  =   Point(T(0), T(0), T(0));
        /// <summary>
        /// 第一个控制点
        /// </summary>
        Point   v1  =   Point(T(0), T(0), T(0));
        /// <summary>
        /// 第二个控制点
        /// </summary>
        Point   v2  =   Point(T(0), T(0), T(0));
        /// <summary>
        /// 终点
        /// </summary>
        Point   v3  =   Point(T(0), T(0), T(0));

        /// <summary>
        /// 默认构造, 四个点均为原点
        /// </summary>
        FECubicBezierCurve3T() =   default;
        /// <summary>
        /// 以起点/两个控制点/终点构造三次贝塞尔曲线
        /// </summary>
        /// <param name="p0">起点</param>
        /// <param name="p1">第一个控制点</param>
        /// <param name="p2">第二个控制点</param>
        /// <param name="p3">终点</param>
        FECubicBezierCurve3T(const Point& p0, const Point& p1, const Point& p2, const Point& p3)
            : v0(p0), v1(p1), v2(p2), v3(p3)
        {}

        /// <summary>
        /// 取参数 t 处的点, 按三次贝塞尔公式求值
        /// </summary>
        /// <param name="t">曲线参数, 0 为起点, 1 为终点</param>
        /// <returns>该参数处的点</returns>
        virtual Point   getPoint(T t) const override
        {
            T   it  =   T(1) - t;
            return  it * it * it * v0
                 + T(3) * it * it * t * v1
                 + T(3) * it * t * t * v2
                 + t * t * t * v3;
        }
    };

    /// <summary>
    /// 单精度别名 (向后兼容)
    /// </summary>
    using   FECubicBezierCurve3   =   FECubicBezierCurve3T<float>;
    /// <summary>
    /// 双精度别名
    /// </summary>
    using   FECubicBezierCurve3D  =   FECubicBezierCurve3T<double>;
}
