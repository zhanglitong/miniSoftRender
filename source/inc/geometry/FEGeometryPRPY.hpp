#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FEPRPYImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryPRPY,"{1493C877-E0DE-4E4E-B453-67F1411C1290}");

    /// <summary>
    /// 棱台体 (Rectangular Frustum)
    /// bottomXlen / bottomYlen / topXlen / topYlen / xOffset / yOffset / height
    /// </summary>
    class   FE_API  FEGeometryPRPY :public TFEGeometryParam<FEParamPRPY>
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEGeometryPRPY)
    public:
        /// <summary>
        /// 构造棱台体几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryPRPY(FEContext& ctx)
            : TFEGeometryParam<FEParamPRPY>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryPRPY(const FEGeometryPRPY& other)
            : TFEGeometryParam<FEParamPRPY>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryPRPY()
        {}

        /// <summary>
        /// 根据属性生成mesh
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FEPRPYImpl  data;
            bool        attrNor =   false;
            bool        attrUV  =   false;
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))    attrUV   =   true;
            }
            if (attrNor && attrUV)
                FEPRPYImpl::build<true,    true>(_param,data);
            else if(attrNor)
                FEPRPYImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FEPRPYImpl::build<false,   true>(_param,data);
            else
                FEPRPYImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
        /// <summary>
        /// 萃取棱台体的结构边线: 8 个角点 + 12 条棱
        /// </summary>
        /// <returns>只含位置属性的线段网格, 生成失败返回 nullptr</returns>
        virtual Mesh    extractEdge() override
        {
            FEPRPYImpl  data;
            FEPRPYImpl::buildEdge(_param,data);
            return  FEMeshBuilder::makeEdgeMesh(_ctx,data.vertices,data.indices);
        }
    };
}
