#pragma     once

#include    "../FECamera.hpp"
#include    "FEFactoryRender.hpp"

namespace   FE
{
    /// <summary>
    /// 视锥剔除器,按相机视锥裁剪渲染工厂中的可见对象
    /// </summary>
    class   FE_API  FEFrustumCull:public FEObject
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFrustumCull(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源视锥剔除器</param>
        FEFrustumCull(const FEFrustumCull& other)
            :FEObject(other)
        {}
    public:
        /// <summary>
        /// 执行测试函数
        /// </summary>
        /// <param name="camer">用于剔除的相机</param>
        /// <param name="factorys">待剔除的渲染工厂列表</param>
        void    compute(Camera camer,const RFactorys& factorys);
    };
    /// <summary>
    /// 视锥剔除器智能指针别名
    /// </summary>
    using   FrustumCull =   SharedPtr<FEFrustumCull>;
}
