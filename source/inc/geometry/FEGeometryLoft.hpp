#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FELoftImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometryLoft,"{D2F6B348-9E5C-4A7D-B183-4C9E6F2D0A58}");
    /// <summary>
    /// 放样体: 依次连接多个截面轮廓, 形成按截面渐变的曲面/体
    /// </summary>
    class   FE_API  FEGeometryLoft :public TFEGeometryParam<FEParamLoft>
    {
        IMPLEMENT_CLASS_REFLECT(FEGeometryLoft)
    public:
        /// <summary>
        /// 构造放样体几何
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryLoft(FEContext& ctx)
            : TFEGeometryParam<FEParamLoft>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryLoft(const FEGeometryLoft& other)
            : TFEGeometryParam<FEParamLoft>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryLoft()
        {}
        /// <summary>
        /// 根据属性生成mesh, 按属性集是否包含法线/UV 选择对应分支
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FELoftImpl      data;
            bool            attrNor =   false;
            bool            attrUV  =   false;
            /// 获取槽对应的实际属性对象
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))     attrUV   =   true;
            }
            if (attrNor && attrUV)
                FELoftImpl::build<true,    true >(_param,data);
            else if(attrNor)
                FELoftImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FELoftImpl::build<false,   true >(_param,data);
            else
                FELoftImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
    };
}
