#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FENurbsSurfaceImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryNurbsSurface,"{E7A1C456-2F8D-4B9E-8C35-5DA07B3E1F62}");
    /// <summary>
    /// NURBS 曲面几何: 由控制点网格与双方向节点向量定义曲面, 在规则网格上采样成三角网格
    /// </summary>
    class   FE_API  FEGeometryNurbsSurface :public TFEGeometryParam<FEParamNurbsSurface>
    {
        IMPLEMENT_CLASS_REFLECT(FEGeometryNurbsSurface)
    public:
        /// <summary>
        /// 构造 NURBS 曲面几何
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryNurbsSurface(FEContext& ctx)
            : TFEGeometryParam<FEParamNurbsSurface>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryNurbsSurface(const FEGeometryNurbsSurface& other)
            : TFEGeometryParam<FEParamNurbsSurface>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryNurbsSurface()
        {}
        /// <summary>
        /// 根据属性生成mesh, 按属性集是否包含法线/UV 选择对应分支
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FENurbsSurfaceImpl  data;
            bool                attrNor =   false;
            bool                attrUV  =   false;
            /// 获取槽对应的实际属性对象
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))     attrUV   =   true;
            }
            if (attrNor && attrUV)
                FENurbsSurfaceImpl::build<true,    true >(_param,data);
            else if(attrNor)
                FENurbsSurfaceImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FENurbsSurfaceImpl::build<false,   true >(_param,data);
            else
                FENurbsSurfaceImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
    };
}
