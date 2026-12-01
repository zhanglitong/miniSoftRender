#pragma     once

#include    "FECurve.hpp"

namespace   FE
{
    /// <summary>
    /// 3D 直线段模板, 移植自 three.js r160 extras/curves/LineCurve3.js
    /// 模板参数 T: 浮点类型(float/double)
    /// </summary>
    template<typename T>
    class   FELineCurve3T :public FECurveT<T>
    {
    public:
        using   Point   =   tvec3<T>;

        /// <summary>
        /// 线段起点
        /// </summary>
        Point   v1  =   Point(T(0), T(0), T(0));
        /// <summary>
        /// 线段终点
        /// </summary>
        Point   v2  =   Point(T(0), T(0), T(0));

        /// <summary>
        /// 默认构造, 起终点均为原点
        /// </summary>
        FELineCurve3T()  =   default;
        /// <summary>
        /// 以起终点构造线段
        /// </summary>
        /// <param name="p1">起点</param>
        /// <param name="p2">终点</param>
        FELineCurve3T(const Point& p1, const Point& p2)
            : v1(p1), v2(p2)
        {}

        /// <summary>
        /// 取参数 t 处的点, 沿起终点线性插值
        /// </summary>
        /// <param name="t">曲线参数, 0 为起点, 1 为终点</param>
        /// <returns>该参数处的点</returns>
        virtual Point   getPoint(T t) const override
        {
            if (t == T(1))
                return  v2;
            return  v1 + (v2 - v1) * t;
        }

        /// <summary>
        /// 直线的弧长参数与 t 一致
        /// </summary>
        /// <returns>沿起点到终点的单位方向向量</returns>
        virtual Point   getTangent(T /*t*/) const override
        {
            return  FE::normalize(v2 - v1);
        }
    };

    /// <summary>
    /// 单精度别名 (向后兼容)
    /// </summary>
    using   FELineCurve3   =   FELineCurve3T<float>;
    /// <summary>
    /// 双精度别名
    /// </summary>
    using   FELineCurve3D  =   FELineCurve3T<double>;
}
