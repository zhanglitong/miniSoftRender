#pragma     once
#include    "FELight.h"

namespace   FE
{
    /// <summary>
    /// 点光源
    /// </summary>
    class   FE_API  FELightPoint : public FELight
    {
    public:
        /// <summary>
        /// 构造函数,类型固定为点光源
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FELightPoint(FEContext& ctx)
            :FELight(ctx)
        {
            _type   =   LT_Point;
        }
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源点光源</param>
        FELightPoint(const FELightPoint& other)
            :FELight(other)
        {}
    public:
        float3  _color      =   float3(1,1,1);  ///< 光颜色
        float3  _pos        =   float3(0,0,0);  ///< 光源位置
        float   _radius     =   5;              ///< 影响半径
    };

    /// <summary>
    /// 光源智能指针别名
    /// </summary>
    using   Light       =   SharedPtr<FELight>;
    /// <summary>
    /// 光源指针列表
    /// </summary>
    using   Lights      =   std::vector<Light>;
}
