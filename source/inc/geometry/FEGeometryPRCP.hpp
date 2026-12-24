#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FEPRCPImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryPRCP,"{6F21332F-4836-449F-AB12-36AC9CC685AA}");

    /// <summary>
    /// 球冠体 (Spherical Cap)
    /// radius / height
    /// </summary>
    class   FE_API  FEGeometryPRCP :public TFEGeometryParam<FEParamPRCP>
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEGeometryPRCP)
    public:
        /// <summary>
        /// 构造球冠体几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryPRCP(FEContext& ctx)
            : TFEGeometryParam<FEParamPRCP>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryPRCP(const FEGeometryPRCP& other)
            : TFEGeometryParam<FEParamPRCP>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryPRCP()
        {}

        /// <summary>
        /// 根据属性生成mesh
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FEPRCPImpl  data;
            bool        attrNor =   false;
            bool        attrUV  =   false;
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))    attrUV   =   true;
            }
            if (attrNor && attrUV)
                FEPRCPImpl::build<true,    true>(_param,data);
            else if(attrNor)
                FEPRCPImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FEPRCPImpl::build<false,   true>(_param,data);
            else
                FEPRCPImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
        /// <summary>
        /// 萃取球冠体的结构边线: 每个圆周分段一条经线, 每个高度分段一个纬圈, 最外圈即球冠底缘
        /// </summary>
        /// <returns>只含位置属性的线段网格, 生成失败返回 nullptr</returns>
        virtual Mesh    extractEdge() override
        {
            FEPRCPImpl  data;
            FEPRCPImpl::buildEdge(_param,data);
            return  FEMeshBuilder::makeEdgeMesh(_ctx,data.vertices,data.indices);
        }
    };
}
