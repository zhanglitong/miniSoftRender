#pragma     once

#include    "FEDefine.h"
#include    "FEMath.hpp"
namespace   FE
{
    /// <summary>
    /// 矩形模板:以左/上/右/下边界描述的轴对齐矩形,可实例化为整型或浮点型
    /// </summary>
    /// <typeparam name="T">边界分量类型(int/float/real 等)</typeparam>
    template<class T>
    class   TRect
    {
    protected:
        /// <summary>
        /// 左边界(x 最小值)
        /// </summary>
        T   _left;
        /// <summary>
        /// 上边界(y 最小值)
        /// </summary>
        T   _top;
        /// <summary>
        /// 右边界(x 最大值)
        /// </summary>
        T   _right;
        /// <summary>
        /// 下边界(y 最大值)
        /// </summary>
        T   _bottom;
    public:
        /// <summary>
        /// 按四条边界构造矩形,缺省全部为 0
        /// </summary>
        /// <param name="l">左边界</param>
        /// <param name="t">上边界</param>
        /// <param name="r">右边界</param>
        /// <param name="b">下边界</param>
        TRect(const T& l = 0,const T& t = 0,const T& r = 0,const T& b = 0)
        {
            _left       =   l;
            _top        =   t;
            _right      =   r;
            _bottom     =   b;
        }
        /// <summary>
        /// 计算矩形宽度(右 - 左)
        /// </summary>
        /// <returns>宽度</returns>
        inline  T       width() const
        {
            return  _right - _left;
        }
        /// <summary>
        /// 计算矩形高度(下 - 上)
        /// </summary>
        /// <returns>高度</returns>
        inline  T       height() const
        {
            return  _bottom - _top;
        }
        /// <summary>
        /// 大小
        /// </summary>
        /// <returns>由宽高组成的二维向量</returns>
        inline  auto    size() const
        {
            return  tvec2<T>(width(),height());
        }
        /// <summary>
        /// 计算半尺寸(宽高各除以 2)
        /// </summary>
        /// <returns>由半宽半高组成的二维向量</returns>
        inline  auto    halfSize() const
        {
            return  tvec2<T>(width()/T(2),height()/T(2));
        }
        /// <summary>
        /// 中心点
        /// </summary>
        /// <returns>矩形中心的二维坐标</returns>
        inline  auto    center() const
        {
            return  tvec2<T>((_right + _left)/T(2), (_bottom + _top)/T(2));
        }
    };

    using   RectI16     =   TRect<int16>;
    using   RectI32     =   TRect<int32>;
    using   RectU16     =   TRect<uint16>;
    using   RectU32     =   TRect<uint32>;

    using   RectF16     =   TRect<float16>;
    using   RectF32     =   TRect<float32>;

}

