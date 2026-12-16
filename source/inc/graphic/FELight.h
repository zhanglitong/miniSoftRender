#pragma     once
#include    "../FEObject.h"
#include    "FEShaderDefine.h"

namespace   FE
{
    /// <summary>
    /// 光源基类,记录光源类型
    /// </summary>
    class   FE_API  FELight : public FEObject
    {
    public:
        /// <summary>
        /// 光源类型
        /// </summary>
        enum  LightType
        {
            LT_Dir      =   LightTypeDir,       ///< 平行光
            LT_Point    =   LightTypePoint,     ///< 点光源
            LT_Spot     =   LightTypeSpot,      ///< 聚光灯
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FELight(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源光源</param>
        FELight(const FELight& other)
            :FEObject(other)
        {}
        /// <summary>
        /// 获取光源类型
        /// </summary>
        /// <returns>光源类型</returns>
        LightType   type() const
        {
            return  _type;
        }
    protected:
        LightType   _type;      ///< 光源类型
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
