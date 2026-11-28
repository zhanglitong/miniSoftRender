#pragma     once
#include    "FEMaterial.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEMaterialV3N3,"{10A254C4-1C3C-444A-9ED8-F32C972761A6}");
    /// <summary>
    /// 带法线的顶点材质:v3n3 管线,适用于有法线但无顶点色的几何
    /// </summary>
    class   FE_API  FEMaterialV3N3:public FEMaterial
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEMaterialV3N3)
    public:
        /// <summary>
        /// 以渲染上下文构造 v3n3 材质并完成管线初始化
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEMaterialV3N3(FEContext& ctx)
            :FEMaterial(ctx)
        {
            setup("v3c4");
        }

        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源材质</param>
        FEMaterialV3N3(const FEMaterialV3N3& other)
            :FEMaterial(other)
        {}
        /// <summary>
        /// 析构
        /// </summary>
        virtual ~FEMaterialV3N3()
        {}
    };
}
