#pragma     once
#include    "FEGeometryCylinder.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryCone,"{80CD6245-3FC9-4FBC-A390-F8E1507B22E5}");
    /// <summary>
    /// 圆锥: 由圆柱派生, 将顶部半径置 0, 其余参数复用圆柱
    /// 目标形状	radiusTop	radiusBottom	radialSegments
    /// 标准圆锥	0	1	32 (或更高)
    /// 三棱锥	    0	1	3
    /// 四棱锥     (金字塔)	0	1	4
    /// 五棱锥	    0	1	5
    /// 六棱锥	    0	1	6
    /// </summary>
    class   FE_API  FEGeometryCone :public FEGeometryCylinder
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEGeometryCone)

    public:
        /// <summary>
        /// 构造圆锥几何体, 顶部半径固定为 0
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryCone(FEContext& ctx)
            : FEGeometryCylinder(ctx)
        {
            _param.radiusTop    =   0.0f;
        }
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryCone(const FEGeometryCone& other)
            : FEGeometryCylinder(other)
        {
            _param.radiusTop    =   other._param.radiusTop;
        }
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryCone()
        {}
    };
}
