#pragma     once

#include    "FEObject.h"

namespace   FE
{
    /// <summary>
    /// 射线拾取结果: 记录命中类型、被拾取对象、命中距离与世界坐标点
    /// </summary>
    struct  FEPickup
    {
        /// <summary>
        /// 拾取命中类型: 0 未命中, 1 点/线, 2 三角形(实体面)
        /// </summary>
        enum  Result :uint32
        {
            /// <summary>
            /// 未拾取到任何对象
            /// </summary>
            PR_None         =   0,
            /// <summary>
            /// 拾取到点
            /// </summary>
            PR_Point        =   1,
            /// <summary>
            /// 拾取到线
            /// </summary>
            PR_Line         =   1,
            /// <summary>
            /// 拾取到三角形面
            /// </summary>
            PR_Triangle     =   2,
        };
        /// <summary>
        /// 是否是拾取到了box,其他的是点线面
        /// 1: 包围盒,2,实体
        /// </summary>
        Result      pickup      =   PR_None;
        /// <summary>
        /// 被拾取对象,如果== null 没有拾取到
        /// </summary>
        Object      object;
        /// <summary>
        /// 从射线起点到拾取点的距离
        /// </summary>
        real        distance    =   FLT_MAX;
        /// <summary>
        /// 拾取到的世界坐标点
        /// </summary>
        real3       point;
        /// <summary>
        /// 射线的时间T
        /// </summary>
        real        time        =   FLT_MAX;
        /// <summary>
        /// 拾取半径(世界单位),用于点/线拾取容差;
        /// 由调用方按屏幕像素换算,<=0 时使用引擎默认常量
        /// </summary>
        real        radius      =   0;

    };
    /// <summary>
    /// 拾取结果列表类型
    /// </summary>
    using   Pickups     =   std::vector<FEPickup>;
}


