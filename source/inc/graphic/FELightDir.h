#pragma     once
#include    "FELight.h"

namespace   FE
{
    /// <summary>
    /// 平行光
    /// </summary>
    class   FELightDir : public FELight
    {
    public:
        /// <summary>
        /// 构造函数,类型固定为平行光
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FELightDir(FEContext& ctx)
            :FELight(ctx)
        {
            _type   =   LT_Dir;
        }
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源平行光</param>
        FELightDir(const FELightDir& other)
            :FELight(other)
        {}
    public:
        float3  _color      =   float3(1,1,1);  ///< 光颜色
        float3  _dir        =   float3(0,0,1);  ///< 光照方向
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
