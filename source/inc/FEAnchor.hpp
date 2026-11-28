#pragma     once
#include    "FEObject.h"
#include    "FENotify.hpp"
#include    "FEPickup.hpp"

namespace   FE
{
    /// <summary>
    /// 拾取锚点:保存一次拾取结果(命中点与命中对象),
    /// 作为可通知对象挂在场景中,供交互逻辑查询最近一次拾取
    /// </summary>
    class   FE_API  FEAnchor :public FENotify
    {
    public:
        /// <summary>
        /// 构造拾取锚点
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEAnchor(FEContext& ctx)
            :FENotify(ctx)
        {}
        /// <summary>
        /// 拷贝构造,复制拾取结果
        /// </summary>
        /// <param name="other">源锚点</param>
        FEAnchor(const FEAnchor& other)
            :FENotify(other)
        {
            _pickup =   other._pickup;
        }
        /// <summary>
        /// 获取拾取命中的世界空间坐标
        /// </summary>
        /// <returns>命中点坐标</returns>
        real3       point() const
        {
            return  _pickup.point;
        }
        /// <summary>
        /// 获取拾取命中的对象
        /// </summary>
        /// <returns>命中对象,未命中时为空</returns>
        Object      object() const
        {
            return  _pickup.object;
        }
        /// <summary>
        /// 设置拾取结果
        /// </summary>
        /// <param name="pick">新的拾取结果(命中点+命中对象)</param>
        void        setPickup(const FEPickup& pick)
        {
            _pickup =   pick;
        }
    protected:
        /// <summary>
        /// 当前保存的拾取结果(命中点与命中对象)
        /// </summary>
        FEPickup    _pickup;
    };

    using   Anchor  =   SharedPtr<FEAnchor>;
}
