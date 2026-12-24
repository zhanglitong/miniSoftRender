#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FEPRRTImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryPRRT,"{F1ABD843-4ABC-4364-BF5F-3CEDBA24C567}");

    /// <summary>
    /// 方环体 (Rectangular Ring Torus)
    /// innerRadius / outerRadius / height / arcAngle
    /// </summary>
    class   FE_API  FEGeometryPRRT :public TFEGeometryParam<FEParamPRRT>
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEGeometryPRRT)
    public:
        /// <summary>
        /// 构造方环体几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryPRRT(FEContext& ctx)
            : TFEGeometryParam<FEParamPRRT>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryPRRT(const FEGeometryPRRT& other)
            : TFEGeometryParam<FEParamPRRT>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryPRRT()
        {}

        /// <summary>
        /// 根据属性生成mesh
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FEPRRTImpl  data;
            bool        attrNor =   false;
            bool        attrUV  =   false;
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))    attrUV   =   true;
            }
            if (attrNor && attrUV)
                FEPRRTImpl::build<true,    true>(_param,data);
            else if(attrNor)
                FEPRRTImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FEPRRTImpl::build<false,   true>(_param,data);
            else
                FEPRRTImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
        /// <summary>
        /// 萃取方环体的结构边线: 每个角度位置一个矩形截面的四条棱, 四条环向棱按分段数连成折线
        /// </summary>
        /// <returns>只含位置属性的线段网格, 生成失败返回 nullptr</returns>
        virtual Mesh    extractEdge() override
        {
            FEPRRTImpl  data;
            FEPRRTImpl::buildEdge(_param,data);
            return  FEMeshBuilder::makeEdgeMesh(_ctx,data.vertices,data.indices);
        }
    };
}
