#pragma     once

#include    "FECurve.hpp"

namespace   FE
{
    /// <summary>
    /// 3D 二次贝塞尔曲线模板, 移植自 three.js r160 extras/curves/QuadraticBezierCurve3.js
    /// B(t) = (1-t)^2 v0 + 2(1-t)t v1 + t^2 v2
    /// 模板参数 T: 浮点类型(float/double)
    /// </summary>
    template<typename T>
    class   FEQuadraticBezierCurve3T :public FECurveT<T>
    {
    public:
        using   Point   =   tvec3<T>;

        /// <summary>
        /// 起点
        /// </summary>
        Point   v0  =   Point(T(0), T(0), T(0));
        /// <summary>
        /// 控制点
        /// </summary>
        Point   v1  =   Point(T(0), T(0), T(0));
        /// <summary>
        /// 终点
        /// </summary>
        Point   v2  =   Point(T(0), T(0), T(0));

        /// <summary>
        /// 默认构造, 三个点均为原点
        /// </summary>
        FEQuadraticBezierCurve3T() =   default;
        /// <summary>
        /// 以起点/控制点/终点构造二次贝塞尔曲线
        /// </summary>
        /// <param name="p0">起点</param>
        /// <param name="p1">控制点</param>
        /// <param name="p2">终点</param>
        FEQuadraticBezierCurve3T(const Point& p0, const Point& p1, const Point& p2)
            : v0(p0), v1(p1), v2(p2)
        {}

        /// <summary>
        /// 取参数 t 处的点, 按二次贝塞尔公式求值
        /// </summary>
        /// <param name="t">曲线参数, 0 为起点, 1 为终点</param>
        /// <returns>该参数处的点</returns>
        virtual Point   getPoint(T t) const override
        {
            T   it  =   T(1) - t;
            return  it * it * v0 + T(2) * it * t * v1 + t * t * v2;
        }
    };

    /// <summary>
    /// 单精度别名 (向后兼容)
    /// </summary>
    using   FEQuadraticBezierCurve3   =   FEQuadraticBezierCurve3T<float>;
    /// <summary>
    /// 双精度别名
    /// </summary>
    using   FEQuadraticBezierCurve3D  =   FEQuadraticBezierCurve3T<double>;
}
