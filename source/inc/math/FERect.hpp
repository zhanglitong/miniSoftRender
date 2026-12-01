#pragma     once

#include    "../FEDefine.h"
#include    "FEVec2.hpp"

namespace   FE
{
    /// <summary>
    /// 矩形:以 left/top/right/bottom 边界表示,
    /// 提供尺寸、位置调整、包含与相交测试等操作
    /// </summary>
    template<typename T>
    class   TRect
    {
    public:
        /// <summary>
        /// 构造
        /// </summary>
        /// <param name="l">左</param>
        /// <param name="t">上</param>
        /// <param name="r">右</param>
        /// <param name="b">下</param>
        TRect(T left = 0, T top = 0, T right = 0, T bottom = 0)
        {
            _left   =   left;
            _top    =   top;
            _right  =   right;
            _bottom =   bottom;
        }

        /// <summary>
        /// 构造
        /// </summary>
        /// <param name="l">左</param>
        /// <param name="t">上</param>
        /// <param name="r">右</param>
        /// <param name="b">下</param>
        template<class U>
        TRect(U left, U top , U right , U bottom )
        {
            _left       =   T(left);
            _top        =   T(top);
            _right      =   T(right);
            _bottom     =   T(bottom);
        }
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="right">源矩形</param>
        TRect(const TRect& right )
        {
            _left       =   T(right._left);
            _top        =   T(right._top);
            _right      =   T(right._right);
            _bottom     =   T(right._bottom);
        }
        /// <summary>
        /// 由其他数值类型的矩形显式构造
        /// </summary>
        /// <param name="right">源矩形</param>
        template<class U>
        explicit TRect(const TRect<U>& right )
        {
            _left       =   T(right._left);
            _top        =   T(right._top);
            _right      =   T(right._right);
            _bottom     =   T(right._bottom);
        }
        /// <summary>
        /// 通过tvec2<T> 构造
        /// </summary>
        /// <param name="points">点列表,按所有点计算包围范围</param>
        TRect(std::initializer_list<tvec2<T>> points)
        {
            if (points.size() == 0)
            {
                _left   =   0;
                _top    =   0;
                _right  =   0;
                _bottom =   0;
            }
            else
            {
                auto it    =   points.begin();
                /// 用第一个点初始化边界
                _left   =   it->x;
                _top    =   it->x;
                _right  =   it->y;
                _bottom =   it->y;
                for (++it; it != points.end(); ++it)
                {
                    if (it->x < _left)  _left       =   it->x;
                    if (it->x > _right) _right      =   it->x;
                    if (it->y < _top)   _top        =   it->y;
                    if (it->y > _bottom) _bottom    =   it->y;
                }
            }
        }
        /// <summary>
        /// null
        /// </summary>
        /// <returns>true 表示四个边界均为 0</returns>
        bool    isNull() const
        {
            return  _left   == 0
                && _top    == 0
                && _right  == 0
                && _bottom == 0;
        }
        /// <summary>
        /// 是否有效
        /// </summary>
        /// <returns>true 表示 left&lt;=right 且 top&lt;=bottom</returns>
        bool    isValid() const
        {
            return  _left <=  _right && _top <= _bottom;
        }
        /// <summary>
        /// 获取左边界
        /// </summary>
        auto    minX() const
        {
            return  _left;
        }
        /// <summary>
        /// 获取右边界
        /// </summary>
        auto    maxX() const
        {
            return  _right;
        }
        /// <summary>
        /// 获取上边界
        /// </summary>
        auto    minY() const
        {
            return  _top;
        }
        /// <summary>
        /// 获取下边界
        /// </summary>
        auto    maxY() const
        {
            return  _bottom;
        }
        /// <summary>
        /// 获取左上角点
        /// </summary>
        auto    minPoint() const
        {
            return  tvec2<T>(_left,_top);
        }
        /// <summary>
        /// 获取右下角点
        /// </summary>
        auto    maxPoint() const
        {
            return  tvec2<T>(_right,_bottom);
        }
        /// <summary>
        /// 获取左边界
        /// </summary>
        auto    left() const
        {
            return  _left;
        }
        /// <summary>
        /// 获取上边界
        /// </summary>
        auto    top() const
        {
            return  _top;
        }
        /// <summary>
        /// 获取右边界
        /// </summary>
        auto    right() const
        {
            return  _right;
        }
        /// <summary>
        /// 获取下边界
        /// </summary>
        auto    bottom() const
        {
            return  _bottom;
        }
        /// <summary>
        /// 获取左上角点
        /// </summary>
        auto    leftTop() const
        {
            return  tvec2<T>(_left,_top);
        }
        /// <summary>
        /// 获取右下角点
        /// </summary>
        auto    rightBottom() const
        {
            return  tvec2<T>(_right,_bottom);
        }
        /// <summary>
        /// 设置左边界
        /// </summary>
        /// <param name="val">新值</param>
        void    setLeft(T val)
        {
            _left   =   val;
        }
        /// <summary>
        /// 设置上边界
        /// </summary>
        /// <param name="val">新值</param>
        void    setTop(T val)
        {
            _top    =   val;
        }
        /// <summary>
        /// 设置右边界
        /// </summary>
        /// <param name="val">新值</param>
        void    setRight(T val)
        {
            _right  =   val;
        }
        /// <summary>
        /// 设置下边界
        /// </summary>
        /// <param name="val">新值</param>
        void    setBottom(T val)
        {
            _bottom =   val;
        }
        /// <summary>
        /// 左边界增量偏移
        /// </summary>
        /// <param name="val">偏移量</param>
        void    plusLeft(T val)
        {
            _left   +=  val;
        }
        /// <summary>
        /// 上边界增量偏移
        /// </summary>
        /// <param name="val">偏移量</param>
        void    plusTop(T val)
        {
            _top    +=  val;
        }
        /// <summary>
        /// 右边界增量偏移
        /// </summary>
        /// <param name="val">偏移量</param>
        void    plusRight(T val)
        {
            _right  +=  val;
        }
        /// <summary>
        /// 下边界增量偏移
        /// </summary>
        /// <param name="val">偏移量</param>
        void    plusBottom(T val)
        {
            _bottom +=  val;
        }
        /// <summary>
        /// 宽度
        /// </summary>
        /// <returns>right - left</returns>
        T       width() const
        {
            return  _right - _left;
        }
        /// <summary>
        /// 高度
        /// </summary>
        /// <returns>bottom - top</returns>
        T       height() const
        {
            return  _bottom - _top;
        }
        /// <summary>
        /// 设置函数
        /// </summary>
        /// <param name="l">左</param>
        /// <param name="t">上</param>
        /// <param name="r">右</param>
        /// <param name="b">下</param>
        /// <returns>自身引用</returns>
        auto&   set(T l,T t,T r,T b)
        {
            _left   =   l;
            _top    =   t;
            _right  =   r;
            _bottom =   b;

            assert(_left <= _right);
            assert(_top  <= _bottom);
            return  *this;
        }
        /// <summary>
        /// 设置左上角
        /// </summary>
        /// <param name="l">左</param>
        /// <param name="t">上</param>
        /// <returns>自身引用</returns>
        auto&   setLeftTop(T l,T t)
        {
            _left   =   T(l);
            _top    =   T(t);
            return  *this;
        }
        /// <summary>
        /// 设置右下角
        /// </summary>
        /// <param name="r">右</param>
        /// <param name="b">下</param>
        /// <returns>自身引用</returns>
        auto&   setRightBottom(T r,T b)
        {
            _right  =   T(r);
            _bottom =   T(b);
            return  *this;
        }
        /// <summary>
        /// 设置大小函数,影响right,bottom
        /// </summary>
        /// <param name="w">宽度</param>
        /// <param name="h">高度</param>
        /// <returns>自身引用</returns>
        auto&   setSize(T w,T h)
        {
            _right  =   _left + w;
            _bottom =   _top  + h;
            return  *this;
        }
        /// <summary>
        /// 获取尺寸
        /// </summary>
        /// <returns>(宽度,高度)</returns>
        auto    size() const
        {
            return  tvec2<T>(_right - _left,_bottom - _top);
        }
        /// <summary>
        /// 设置leftTop，不修改大小
        /// </summary>
        /// <param name="l">新的左边界</param>
        /// <param name="t">新的上边界</param>
        /// <returns>自身引用</returns>
        auto&   setPosition(T l,T t)
        {
            const auto w = _right  - _left;
            const auto h = _bottom - _top;
            _left       =   l;
            _top        =   t;
            _right      =   _left + w;
            _bottom     =   _top  + h;
            return  *this;
        }
        /// <summary>
        /// 整体平移
        /// </summary>
        /// <param name="xOff">x 方向偏移</param>
        /// <param name="yOff">y 方向偏移</param>
        /// <returns>自身引用</returns>
        auto&   moveOffset(T xOff,T yOff)
        {
            _left       +=  xOff;
            _top        +=  yOff;
            _right      +=  xOff;
            _bottom     +=  yOff;
            return  *this;
        }
        /// <summary>
        /// 修改中心点,整体移动
        /// </summary>
        /// <param name="x">新中心 x</param>
        /// <param name="y">新中心 y</param>
        /// <returns>自身引用</returns>
        auto&   setCenter(T x,T y)
        {
            const auto vCenter  =   center();
            const auto offsetX  =   x - vCenter.x;
            const auto offsetY  =   y - vCenter.y;

            _left   +=  offsetX;
            _right  +=  offsetX;
            _top    +=  offsetY;
            _bottom +=  offsetY;
            return  *this;
        }
        /// <summary>
        /// 获取中心点
        /// </summary>
        /// <returns>中心点坐标</returns>
        auto    center() const
        {
            /// 1. 使用 x1 + (delta / 2) 防止 (x1 + x2) 超过 int 最大值导致溢出
            /// 2. 编译器会自动将 / 2 优化为位移指令，无需手动写 >> 1
            if constexpr(std::is_integral_v<T>)
                return  tvec2<T>(_left + (_right - _left)/2, _top + (_bottom - _top)/2);
            else
                return  tvec2<T>((_left + _right) * 0.5f, (_top + _bottom) * 0.5f);
        }
        /// <summary>
        /// 中心点加半径模式,正方形
        /// </summary>
        /// <param name="x">中心 x</param>
        /// <param name="y">中心 y</param>
        /// <param name="size">边长</param>
        /// <returns>自身引用</returns>
        auto&   fromCenter(T x, T y, T size)
        {
            if constexpr(std::is_integral_v<T>)
            {
                const auto nHalf    =   size/2;
                _left   =   T(x - nHalf);
                _top    =   T(y - nHalf);
                _right  =   T(x + nHalf);
                _bottom =   T(y + nHalf);
            }
            else
            {
                const auto fHalf    =   T(size * 0.5f);
                _left   =   T(x - fHalf);
                _top    =   T(y - fHalf);
                _right  =   T(x + fHalf);
                _bottom =   T(y + fHalf);
            }

            return  *this;
        }
        /// <summary>
        /// 中心点加双半径模式,长方形
        /// </summary>
        /// <param name="x">中心 x</param>
        /// <param name="y">中心 y</param>
        /// <param name="sizeX">宽度</param>
        /// <param name="sizeY">高度</param>
        /// <returns>自身引用</returns>
        auto&   fromCenter(T x, T y, T sizeX, T sizeY)
        {
            if constexpr(std::is_integral_v<T>)
            {
                const auto wHalf    =   sizeX/2;
                const auto hHalf    =   sizeY/2;

                _left   =   (x - wHalf);
                _top    =   (y - hHalf);
                _right  =   (x + wHalf);
                _bottom =   (y + hHalf);
            }
            else
            {
                const auto wHalf    =   T(sizeX * 0.5f);
                const auto hHalf    =   T(sizeY * 0.5f);

                _left   =   T(x - wHalf);
                _top    =   T(y - hHalf);
                _right  =   T(x + wHalf);
                _bottom =   T(y + hHalf);
            }

            return  *this;
        }
        /// <summary>
        /// 点在矩形内 x->[left,right],y->[top,bottom]
        /// </summary>
        /// <param name="x">点 x</param>
        /// <param name="y">点 y</param>
        /// <returns>true 表示点在矩形内(含边界)</returns>
        bool    ptInRect(T x, T y)
        {
            return  x >= _left && x <= _right && y >= _top && y <= _bottom;
        }
        /// <summary>
        /// 严格不重叠（用于渲染裁剪，边缘接触不算）
        /// </summary>
        /// <param name="other">另一矩形</param>
        /// <returns>true 表示存在重叠区域</returns>
        bool    overlaps(const TRect<T>& other) const
        {
            return !( _right  <= other._left || _left >= other._right ||
                _bottom <= other._top  || _top  >= other._bottom );
        }
        /// <summary>
        /// 接触即相交(用于碰撞检测，边缘接触算相交)
        /// </summary>
        /// <param name="other">另一矩形</param>
        /// <returns>true 表示接触或重叠</returns>
        bool    touches(const TRect<T>& other) const
        {
            return !( _right  < other._left || _left > other._right ||
                _bottom < other._top  || _top  > other._bottom );
        }
        /// <summary>
        /// 返回交集
        /// </summary>
        /// <param name="other">另一矩形</param>
        /// <returns>交集矩形,无重叠时返回空矩形</returns>
        auto    intersection(const TRect<T>& other) const
        {
            T   ix1 =   (std::max)(_left,     other._left);
            T   iy1 =   (std::max)(_top,      other._top);
            T   ix2 =   (std::min)(_right,    other._right);
            T   iy2 =   (std::min)(_bottom,   other._bottom);

            // 判断是否有重叠区域
            // 不相交返回“空矩形”
            if (ix1 < ix2 && iy1 < iy2)
                return TRect<T>{ix1, iy1, ix2, iy2};
            else
                return TRect<T>{0, 0, 0, 0};
        }
    public:
        /// <summary>
        /// 左边界
        /// </summary>
        T    _left;
        /// <summary>
        /// 上边界
        /// </summary>
        T    _top;
        /// <summary>
        /// 右边界
        /// </summary>
        T    _right;
        /// <summary>
        /// 下边界
        /// </summary>
        T    _bottom;
    };

    /// <summary>
    /// int16 矩形
    /// </summary>
    using   RectI16     =   TRect<int16>;
    /// <summary>
    /// int32 矩形
    /// </summary>
    using   RectI32     =   TRect<int32>;
    /// <summary>
    /// uint16 矩形
    /// </summary>
    using   RectU16     =   TRect<uint16>;
    /// <summary>
    /// uint32 矩形
    /// </summary>
    using   RectU32     =   TRect<uint32>;

    /// <summary>
    /// float16 矩形
    /// </summary>
    using   RectF16     =   TRect<float16>;
    /// <summary>
    /// float32 矩形
    /// </summary>
    using   RectF32     =   TRect<float32>;

    template class TRect<float>;
    template class TRect<real>;

}

