#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FEPRDHImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryPRDH,"{8A53C8D0-C51A-4324-8F88-617F4BFE72EC}");

    /// <summary>
    /// 椭球体 (Spheroid)
    /// radius / height
    /// </summary>
    class   FE_API  FEGeometryPRDH :public TFEGeometryParam<FEParamPRDH>
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEGeometryPRDH)
    public:
        /// <summary>
        /// 构造椭球体几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryPRDH(FEContext& ctx)
            : TFEGeometryParam<FEParamPRDH>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryPRDH(const FEGeometryPRDH& other)
            : TFEGeometryParam<FEParamPRDH>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryPRDH()
        {}

        /// <summary>
        /// 根据属性生成mesh
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FEPRDHImpl  data;
            bool        attrNor =   false;
            bool        attrUV  =   false;
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))    attrUV   =   true;
            }
            if (attrNor && attrUV)
                FEPRDHImpl::build<true,    true>(_param,data);
            else if(attrNor)
                FEPRDHImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FEPRDHImpl::build<false,   true>(_param,data);
            else
                FEPRDHImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
        /// <summary>
        /// 萃取椭球体的结构边线: 每个经度分段一条经线, 每个纬度分段一个纬圈
        /// </summary>
        /// <returns>只含位置属性的线段网格, 生成失败返回 nullptr</returns>
        virtual Mesh    extractEdge() override
        {
            FEPRDHImpl  data;
            FEPRDHImpl::buildEdge(_param,data);
            return  FEMeshBuilder::makeEdgeMesh(_ctx,data.vertices,data.indices);
        }
    };
}
