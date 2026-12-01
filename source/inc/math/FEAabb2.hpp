#pragma     once

#include    "../FEDefine.h"
#include    "FEVec2.hpp"


namespace   FE
{
    /// <summary>
    /// 二维轴对齐包围盒
    /// 与 taabb3 保持一致的成员命名(_minimum/_maximum/setExtents),
    /// 方便与 FastEarth 的 aabb2dr 代码直接对接
    /// </summary>
    template<typename T>
    class   taabb2
    {
    public:
        /// <summary>
        /// 构造单位包围盒,范围 [-0.5,0.5]
        /// </summary>
        taabb2()
        {
            _minimum    =   tvec2<T>(T(-0.5),T(-0.5));
            _maximum    =   tvec2<T>(T(0.5), T(0.5));
        }
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="right">源包围盒</param>
        taabb2(const taabb2& right)
        {
            setExtents(right._minimum,right._maximum);
        }
        /// <summary>
        /// 以最小/最大点构造
        /// </summary>
        /// <param name="min">最小值</param>
        /// <param name="max">最大值</param>
        taabb2(const tvec2<T>& min,const tvec2<T>& max)
        {
            setExtents(min,max);
        }
        /// <summary>
        /// 以四个分量构造
        /// </summary>
        /// <param name="mx">最小 x</param>
        /// <param name="my">最小 y</param>
        /// <param name="Mx">最大 x</param>
        /// <param name="My">最大 y</param>
        taabb2(T mx,T my,T Mx,T My)
        {
            setExtents(mx,my,Mx,My);
        }
        /// <summary>
        /// 赋值运算
        /// </summary>
        /// <param name="right">源包围盒</param>
        /// <returns>自身引用</returns>
        taabb2& operator = (const taabb2& right)
        {
            setExtents(right._minimum,right._maximum);
            return  *this;
        }
        /// <summary>
        /// 设置包围盒范围,自动纠正大小顺序
        /// </summary>
        /// <param name="min">最小值</param>
        /// <param name="max">最大值</param>
        /// <returns>自身引用</returns>
        auto&   setExtents(const tvec2<T>& min,const tvec2<T>& max)
        {
            _minimum    =   tvec2<T>((std::min)(min.x,max.x),(std::min)(min.y,max.y));
            _maximum    =   tvec2<T>((std::max)(min.x,max.x),(std::max)(min.y,max.y));
            return  *this;
        }
        /// <summary>
        /// 以四个分量设置包围盒范围
        /// </summary>
        /// <param name="mx">最小 x</param>
        /// <param name="my">最小 y</param>
        /// <param name="Mx">最大 x</param>
        /// <param name="My">最大 y</param>
        /// <returns>自身引用</returns>
        auto&   setExtents(T mx,T my,T Mx,T My)
        {
            return  setExtents(tvec2<T>(mx,my),tvec2<T>(Mx,My));
        }
        /// <summary>
        /// 设置最小值
        /// </summary>
        /// <param name="min">最小值</param>
        /// <returns>自身引用</returns>
        auto&   setMinimum(const tvec2<T>& min)
        {
            _minimum    =   min;
            return  *this;
        }
        /// <summary>
        /// 设置最大值
        /// </summary>
        /// <param name="max">最大值</param>
        /// <returns>自身引用</returns>
        auto&   setMaximum(const tvec2<T>& max)
        {
            _maximum    =   max;
            return  *this;
        }
        /// <summary>
        /// 获取最小值(可写)
        /// </summary>
        /// <returns>最小值引用</returns>
        auto&   getMinimum()
        {
            return  _minimum;
        }
        /// <summary>
        /// 获取最小值(只读)
        /// </summary>
        /// <returns>最小值引用</returns>
        const   auto&   getMinimum() const
        {
            return  _minimum;
        }
        /// <summary>
        /// 获取最大值(可写)
        /// </summary>
        /// <returns>最大值引用</returns>
        auto&   getMaximum()
        {
            return  _maximum;
        }
        /// <summary>
        /// 获取最大值(只读)
        /// </summary>
        /// <returns>最大值引用</returns>
        const   auto&   getMaximum() const
        {
            return  _maximum;
        }
        /// <summary>
        /// 宽度
        /// </summary>
        T       width() const
        {
            return  _maximum.x - _minimum.x;
        }
        /// <summary>
        /// 高度
        /// </summary>
        T       height() const
        {
            return  _maximum.y - _minimum.y;
        }
        /// <summary>
        /// 中心点
        /// </summary>
        tvec2<T>    center() const
        {
            return  (_minimum + _maximum) * T(0.5);
        }
        /// <summary>
        /// 点是否在包围盒内
        /// </summary>
        /// <param name="pt">待检测点</param>
        /// <returns>true 表示点在盒内(含边界)</returns>
        bool    contain(const tvec2<T>& pt) const
        {
            return  pt.x >= _minimum.x && pt.x <= _maximum.x
                 && pt.y >= _minimum.y && pt.y <= _maximum.y;
        }
    public:
        /// <summary>
        /// 最小角点
        /// </summary>
        tvec2<T>    _minimum;
        /// <summary>
        /// 最大角点
        /// </summary>
        tvec2<T>    _maximum;
    };

    /// <summary>
    /// real 精度二维包围盒
    /// </summary>
    using   aabb2dr    =   taabb2<real>;
    /// <summary>
    /// float 精度二维包围盒
    /// </summary>
    using   aabb2df    =   taabb2<float>;
    /// <summary>
    /// int 精度二维包围盒
    /// </summary>
    using   aabb2i     =   taabb2<int>;
}
