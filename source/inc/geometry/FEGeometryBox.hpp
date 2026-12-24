#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FEBoxImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryBox,"{B4917A28-437D-4396-A534-3F300CF2DCE1}");

    /// <summary>
    /// 立方体(可指定各轴分段数)
    /// </summary>
    class   FE_API  FEGeometryBox :public TFEGeometryParam<FEParamBox>
    {
        IMPLEMENT_CLASS_REFLECT(FEGeometryBox)
    public:
        /// <summary>
        /// 构建立方体几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryBox(FEContext& ctx)
            : TFEGeometryParam<FEParamBox>(ctx)
        {}

        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryBox(const FEGeometryBox& other)
            : TFEGeometryParam<FEParamBox>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryBox()
        {}
        /// <summary>
        /// 根据属性生成mesh, 按属性集是否包含法线/UV 选择对应分支
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FEBoxImpl   data;
            bool        attrPos =   false;
            bool        attrNor =   false;
            bool        attrUV  =   false;
            /// 获取槽对应的实际属性对象
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_POS))           attrPos     =   true;
                if (var.slot() & (IS_VERTEX_NOR))           attrNor     =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))     attrUV      =   true;
            }
            if (attrNor && attrUV)
                FEBoxImpl::build<true,    true>(_param,data);
            else if(attrNor)
                FEBoxImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FEBoxImpl::build<false,   true>(_param,data);
            else
                FEBoxImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
        /// <summary>
        /// 萃取立方体的结构边线: 8 个角点 + 12 条棱
        /// </summary>
        /// <returns>只含位置属性的线段网格, 生成失败返回 nullptr</returns>
        virtual Mesh    extractEdge() override
        {
            FEBoxImpl    data;
            FEBoxImpl::buildEdge(_param,data);
            return  FEMeshBuilder::makeEdgeMesh(_ctx,data.vertices,data.indices);
        }
    };
}

