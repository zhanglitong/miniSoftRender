#pragma     once
#include    "FEGeometryParam.hpp"
#include    "detail/FEGridImpl.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryGrid,"{7FBAF090-6D30-4E94-83AD-C9C3A5BACDFB}");

    /// <summary>
    /// 网格线: 生成 XY 或 XZ 平面上的正交网格线段
    /// </summary>
    class   FE_API  FEGeometryGrid :public TFEGeometryParam<FEParamGrid>
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEGeometryGrid)
    public:
        /// <summary>
        /// 构造网格线几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryGrid(FEContext& ctx)
            : TFEGeometryParam<FEParamGrid>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryGrid(const FEGeometryGrid& other)
            : TFEGeometryParam<FEParamGrid>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryGrid()
        {}
        /// <summary>
        /// 根据属性生成mesh(线段)
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的线段网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FEGridImpl      data;
            bool            attrPos     =   false;
            bool            attrColor   =   false;
            /// 获取槽对应的实际属性对象
            for (auto& var : inputs)
            {
                if (var.slot() && (IS_VERTEX_POS) )   attrPos     =   true;
                if (var.slot() && (IS_VERTEX_COLOR0)) attrColor   =   true;
            }
            if (attrColor)
                FEGridImpl::build<true>(_param,data);
            else
                FEGridImpl::build<false>(_param,data);
            return  FEMeshBuilder::makeMeshLine(_ctx,inputs,data.vertices,data.colors);
        }
    };
}
