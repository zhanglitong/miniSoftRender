#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FEPlaneImpl.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryPlane,"{623FBD2A-3EB4-4C5A-AED8-94EB37006EDC}");

    struct  FE_API  FEParamPlane
    {
        /// <summary>
        /// 宽度(X 方向尺寸)
        /// </summary>
        float   _width  =   1.0f;
        /// <summary>
        /// 高度(Y 方向尺寸)
        /// </summary>
        float   _height =   1.0f;
        /// <summary>
        /// 宽度方向分段数量
        /// </summary>
        uint    _wSegs  =   1;
        /// <summary>
        /// 高度方向分段数量
        /// </summary>
        uint    _hSegs  =   1;
    };

    /// <summary>
    /// 描述的是xoy平面
    /// </summary>
    class   FE_API  FEGeometryPlane :public TFEGeometryParam<FEParamPlane>
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEGeometryPlane)
    public:
        /// <summary>
        /// 构造平面几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryPlane(FEContext& ctx)
            : TFEGeometryParam<FEParamPlane>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryPlane(const FEGeometryPlane& other)
            : TFEGeometryParam<FEParamPlane>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryPlane()
        {}
        /// <summary>
        /// 根据属性生成mesh
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FEPlaneImpl     data;
            bool            attrPos =   false;
            bool            attrNor =   false;
            bool            attrUV  =   false;
            /// 获取槽对应的实际属性对象
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_POS) )         attrPos =    true;
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))    attrUV   =   true;
            }
            if (attrNor && attrUV)
                FEPlaneImpl::build<true,    true>(_param._width,_param._height,_param._wSegs,_param._hSegs,data);
            else if(attrNor)
                FEPlaneImpl::build<true,    false>(_param._width,_param._height,_param._wSegs,_param._hSegs,data);
            else if(attrUV)
                FEPlaneImpl::build<false,   true>(_param._width,_param._height,_param._wSegs,_param._hSegs,data);
            else
                FEPlaneImpl::build<false,   false>(_param._width,_param._height,_param._wSegs,_param._hSegs,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
        /// <summary>
        /// 萃取平面的结构边线: 四个角点与四条外轮廓边
        /// </summary>
        /// <returns>只含位置属性的线段网格, 生成失败返回 nullptr</returns>
        virtual Mesh    extractEdge() override
        {
            FEPlaneImpl     data;
            FEPlaneImpl::buildEdge(_param._width,_param._height,data);
            return  FEMeshBuilder::makeEdgeMesh(_ctx,data.vertices,data.indices);
        }
    };
}
