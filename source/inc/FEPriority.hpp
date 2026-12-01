#pragma     once

#include    <stdint.h>

namespace   FE
{
    /// <summary>
    /// 优先级分类: 决定同组任务的执行先后, 同优先级再按 order 排序
    /// </summary>
    enum    EPriority : uint16_t
    {
        /// <summary>
        /// 最先执行
        /// </summary>
        EP_Fist,
        /// <summary>
        /// 其次执行
        /// </summary>
        EP_Second,
        /// <summary>
        /// 最后执行
        /// </summary>
        EP_Last,
    };
    /// <summary>
    /// EPriority 同一个优先级有很多个，则依赖order进行排序
    /// 即先按照 EPriority排序，在按照order排序
    /// </summary>
    class   FEPriority
    {
    public:
        /// <summary>
        /// 构造优先级
        /// </summary>
        /// <param name="pri">优先级分类, 默认 EP_Fist</param>
        /// <param name="order">同优先级内的排序号, 默认 0</param>
        FEPriority(EPriority pri = EP_Fist,int16_t order = 0)
        {
            _priority   =   pri;
            _order      =   order;
        }
        /// <summary>
        /// 获取优先级分类
        /// </summary>
        /// <returns>当前优先级分类</returns>
        auto    priority() const
        {
            return  _priority;
        }
        /// <summary>
        /// 设置优先级
        /// </summary>
        /// <param name="pri">新的优先级分类</param>
        /// <returns>this, 支持链式调用</returns>
        auto&   setPriority(const EPriority& pri)
        {
            _priority   =   pri;
            return  *this;
        }
        /// <summary>
        /// 获取顺序号
        /// </summary>
        /// <returns>当前顺序号</returns>
        auto    order() const
        {
            return  _order;
        }
        /// <summary>
        /// 设置顺序号
        /// </summary>
        /// <param name="order">新的顺序号</param>
        /// <returns>this, 支持链式调用</returns>
        auto&   setOrder(int16_t order)
        {
            _order  =   order;
            return  *this;
        }
    protected:
        /// <summary>
        /// 优先级类别
        /// </summary>
        EPriority   _priority   =   EP_Fist;
        /// <summary>
        /// 级别 SHORT_MIN ~ SHORT_MAX
        /// </summary>
        int16_t     _order      =   0;
    };
}


