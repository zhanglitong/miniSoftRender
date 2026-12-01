#pragma     once

#include    "FEGeometryParam.hpp"
#include    "detail/FESweepImpl.hpp"
#include    "../mesh/FEMeshHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometrySweep,"{C5E9A234-8D1B-4F6C-A072-3B8D5E1C9F47}");
    /// <summary>
    /// 扫掠体: 沿一条 3D 路径曲线扫掠任意二维截面轮廓
    /// </summary>
    class   FE_API  FEGeometrySweep :public TFEGeometryParam<FEParamSweep>
    {
        IMPLEMENT_CLASS_REFLECT(FEGeometrySweep)
    public:
        /// <summary>
        /// 构造扫掠体几何
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometrySweep(FEContext& ctx)
            : TFEGeometryParam<FEParamSweep>(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometrySweep(const FEGeometrySweep& other)
            : TFEGeometryParam<FEParamSweep>(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometrySweep()
        {}
        /// <summary>
        /// 根据属性生成mesh, 按属性集是否包含法线/UV 选择对应分支
        /// </summary>
        /// <param name="inputs">顶点属性集</param>
        /// <returns>生成好的网格对象</returns>
        virtual Mesh    triangular(const Attrs& inputs) override
        {
            FESweepImpl     data;
            bool            attrNor =   false;
            bool            attrUV  =   false;
            /// 获取槽对应的实际属性对象
            for (auto& var : inputs)
            {
                if (var.slot() & (IS_VERTEX_NOR))          attrNor  =   true;
                if (var.slot() & (IS_VERTEX_TEXCOORD0))     attrUV   =   true;
            }
            if (attrNor && attrUV)
                FESweepImpl::build<true,    true >(_param,data);
            else if(attrNor)
                FESweepImpl::build<true,    false>(_param,data);
            else if(attrUV)
                FESweepImpl::build<false,   true >(_param,data);
            else
                FESweepImpl::build<false,   false>(_param,data);

            return  FEMeshBuilder::makeMesh(_ctx,inputs,data.vertices,data.normals,{},data.uvs,data.indices);
        }
    };
}
