#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FEExtrudeImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryExtrude,"{A3C7E812-5B4D-4E9F-8C26-1D7B5A903E14}");
    /// <summary>
    /// 拉伸体: 把 XY 平面上的二维轮廓沿 +Z 方向拉伸, 可选生成上下端盖
    /// </summary>
    class   FE_API  FEGeometryExtrude :public TFEGeometryParam<FEParamExtrude>
    {
        IMPLEMENT_CLASS_REFLECT(FEGeometryExtrude)
    public:
        /// <summary>
        /// 构造拉伸体几何
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryExtrude(FEContext& ctx)
            : TFEGeometryParam<FEParamExtrude>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryExtrude(const FEGeometryExtrude& other)
            : TFEGeometryParam<FEParamExtrude>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryExtrude()
        {}
        /// <summary>
        /// 根据属性生成mesh, 按属性集是否包含法线/UV 选择对应分支
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FEExtrudeImpl   data;
            bool            attrNor =   false;
            bool            attrUV  =   false;
            /// 获取槽对应的实际属性对象
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))     attrUV   =   true;
            }
            if (attrNor && attrUV)
                FEExtrudeImpl::build<true,    true >(_param,data);
            else if(attrNor)
                FEExtrudeImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FEExtrudeImpl::build<false,   true >(_param,data);
            else
                FEExtrudeImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
    };
}
