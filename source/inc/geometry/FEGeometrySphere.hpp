#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FESphereImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometrySphere,"{340A4ABF-EA24-41B4-AB8D-BBC916632585}");

    /// <summary>
    /// 球体
    /// </summary>
    class   FE_API  FEGeometrySphere :public TFEGeometryParam<FEParamSphere>
    {
        IMPLEMENT_CLASS_REFLECT(FEGeometrySphere)
    public:
        /// <summary>
        /// 构造球体几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometrySphere(FEContext& ctx)
            : TFEGeometryParam<FEParamSphere>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometrySphere(const FEGeometrySphere& other)
            : TFEGeometryParam<FEParamSphere>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometrySphere()
        {}
        /// <summary>
        /// 根据属性生成mesh
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FESphereImpl data;
            bool        attrPos =   false;
            bool        attrNor =   false;
            bool        attrUV  =   false;
            /// 获取槽对应的实际属性对象
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_POS))          attrPos  =   true;
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))    attrUV   =   true;
            }
            if (attrNor && attrUV)
                FESphereImpl::build<true,    true>(_param,data);
            else if(attrNor)
                FESphereImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FESphereImpl::build<false,   true>(_param,data);
            else
                FESphereImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
        /// <summary>
        /// 萃取球面的结构边线: 每个经度分段一条经线, 每个纬度分段一个纬圈
        /// </summary>
        /// <returns>只含位置属性的线段网格, 生成失败返回 nullptr</returns>
        virtual Mesh    extractEdge() override
        {
            FESphereImpl    data;
            FESphereImpl::buildEdge(_param,data);
            return  FEMeshBuilder::makeEdgeMesh(_ctx,data.vertices,data.indices);
        }
    };
}
