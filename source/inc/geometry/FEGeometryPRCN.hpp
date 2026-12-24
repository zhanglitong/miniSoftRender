#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FEPRCNImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryPRCN,"{9891D8CB-01AB-41D2-829B-1534C734A882}");

    /// <summary>
    /// 圆台体 (Frustum with offset and tilt)
    /// bottomRadius / topRadius / height / xOffset / yOffset
    /// bottomTiltX / bottomTiltY / topTiltX / topTiltY
    /// </summary>
    class   FE_API  FEGeometryPRCN :public TFEGeometryParam<FEParamPRCN>
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEGeometryPRCN)
    public:
        /// <summary>
        /// 构造圆台体几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryPRCN(FEContext& ctx)
            : TFEGeometryParam<FEParamPRCN>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryPRCN(const FEGeometryPRCN& other)
            : TFEGeometryParam<FEParamPRCN>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryPRCN()
        {}

        /// <summary>
        /// 根据属性生成mesh
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FEPRCNImpl  data;
            bool        attrNor =   false;
            bool        attrUV  =   false;
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))    attrUV   =   true;
            }
            if (attrNor && attrUV)
                FEPRCNImpl::build<true,    true>(_param,data);
            else if(attrNor)
                FEPRCNImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FEPRCNImpl::build<false,   true>(_param,data);
            else
                FEPRCNImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
        /// <summary>
        /// 萃取圆台体的结构边线: 侧面每个圆周分段一条母线, 顶/底封口按圆周分段数连成圆环
        /// </summary>
        /// <returns>只含位置属性的线段网格, 生成失败返回 nullptr</returns>
        virtual Mesh    extractEdge() override
        {
            FEPRCNImpl  data;
            FEPRCNImpl::buildEdge(_param,data);
            return  FEMeshBuilder::makeEdgeMesh(_ctx,data.vertices,data.indices);
        }
    };
}
