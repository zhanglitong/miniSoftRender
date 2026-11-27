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
        taabb2()
        {
            _minimum    =   tvec2<T>(T(-0.5),T(-0.5));
            _maximum    =   tvec2<T>(T(0.5), T(0.5));
        }
        taabb2(const taabb2& right)
        {
            setExtents(right._minimum,right._maximum);
        }
        taabb2(const tvec2<T>& min,const tvec2<T>& max)
        {
            setExtents(min,max);
        }
        taabb2(T mx,T my,T Mx,T My)
        {
            setExtents(mx,my,Mx,My);
        }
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
        auto&   setExtents(const tvec2<T>& min,const tvec2<T>& max)
        {
            _minimum    =   tvec2<T>((std::min)(min.x,max.x),(std::min)(min.y,max.y));
            _maximum    =   tvec2<T>((std::max)(min.x,max.x),(std::max)(min.y,max.y));
            return  *this;
        }
        auto&   setExtents(T mx,T my,T Mx,T My)
        {
            return  setExtents(tvec2<T>(mx,my),tvec2<T>(Mx,My));
        }
        auto&   setMinimum(const tvec2<T>& min)
        {
            _minimum    =   min;
            return  *this;
        }
        auto&   setMaximum(const tvec2<T>& max)
        {
            _maximum    =   max;
            return  *this;
        }
        auto&   getMinimum()
        {
            return  _minimum;
        }
        const   auto&   getMinimum() const
        {
            return  _minimum;
        }
        auto&   getMaximum()
        {
            return  _maximum;
        }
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
        bool    contain(const tvec2<T>& pt) const
        {
            return  pt.x >= _minimum.x && pt.x <= _maximum.x
                 && pt.y >= _minimum.y && pt.y <= _maximum.y;
        }
    public:
        tvec2<T>    _minimum;
        tvec2<T>    _maximum;
    };

    using   aabb2dr    =   taabb2<real>;
    using   aabb2df    =   taabb2<float>;
    using   aabb2i     =   taabb2<int>;
}
