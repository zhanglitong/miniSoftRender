#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FELatheImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryLathe,"{B8D4F126-7C3A-4B5E-9D81-2E6A4C7F0B93}");
    /// <summary>
    /// 旋转体: 把 XY 平面上的轮廓绕 Y 轴旋转成回转体(车削体)
    /// </summary>
    class   FE_API  FEGeometryLathe :public TFEGeometryParam<FEParamLathe>
    {
        IMPLEMENT_CLASS_REFLECT(FEGeometryLathe)
    public:
        /// <summary>
        /// 构造旋转体几何
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryLathe(FEContext& ctx)
            : TFEGeometryParam<FEParamLathe>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryLathe(const FEGeometryLathe& other)
            : TFEGeometryParam<FEParamLathe>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryLathe()
        {}
        /// <summary>
        /// 根据属性生成mesh, 按属性集是否包含法线/UV 选择对应分支
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FELatheImpl     data;
            bool            attrNor =   false;
            bool            attrUV  =   false;
            /// 获取槽对应的实际属性对象
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))     attrUV   =   true;
            }
            if (attrNor && attrUV)
                FELatheImpl::build<true,    true >(_param,data);
            else if(attrNor)
                FELatheImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FELatheImpl::build<false,   true >(_param,data);
            else
                FELatheImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
    };
}
