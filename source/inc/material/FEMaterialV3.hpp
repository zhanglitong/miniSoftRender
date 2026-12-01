#pragma     once
#include    "FEMaterial.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEMaterialV3,"{924598F0-6271-4008-AAC1-D46BC4CE7B1F}");
    /// <summary>
    /// 纯顶点色材质:v3 管线,适用于仅含位置/颜色的简单几何
    /// </summary>
    class   FE_API  FEMaterialV3:public FEMaterial
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEMaterialV3)
    public:
        /// <summary>
        /// 以渲染上下文构造 v3 材质并完成管线初始化
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEMaterialV3(FEContext& ctx)
            :FEMaterial(ctx)
        {
            _pushConst._point   =   0;
            setup("v3");
            /// <summary>
            /// 自动将系统数据与材质所需数据关联起来
            /// </summary>
            autoAttach();
            /// 天空环境(昼夜门控):与其他非 UI 材质共用同一份 SkyUBO
            bindSkyEnvironment();
            /// <summary>
            /// 更新数据
            /// </summary>
            update();
        }
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源材质</param>
        FEMaterialV3(const FEMaterialV3& other)
            :FEMaterial(other)
        {}
        /// <summary>
        /// 析构
        /// </summary>
        virtual ~FEMaterialV3()
        {}

        /// <summary>
        /// 子类重写，基类使用，返回0,则不写入
        /// </summary>
        /// <returns>push constant 字节数</returns>
        virtual uint        pushConstantSize() const override
        {
            return  sizeof(_pushConst);
        }
        /// <summary>
        /// 返回点材质 push constant 数据指针
        /// </summary>
        /// <returns>PointData 数据地址</returns>
        virtual PCVOID      pushConstantData() const override
        {
            return  &_pushConst;
        }

    protected:
        /// <summary>
        /// 点材质 push constant 数据(尺寸系数与常量色)
        /// </summary>
        PointData   _pushConst;
    };

    using   MaterialV3  =   SharedPtr<FEMaterialV3>;
}
