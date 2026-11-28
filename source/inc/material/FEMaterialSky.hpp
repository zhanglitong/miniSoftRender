#pragma     once
#include    "../graphic/FEConstUuid.h"
#include    "../graphic/FEDevice.h"
#include    "FEMaterial.hpp"


namespace   FE
{
    DEFINE_CLASS_UUID(FEMaterialSky,"{A1C7E5D9-3B42-4F86-9C10-7D2E4A6B8F31}");
    /// <summary>
    /// 天空盒材质:大气散射(Preetham)程序化天空管线(sky/*),
    /// 相机 UBO 绑定到 SB_Camera,引擎全局 UBO(含天空参数)绑定到 SB_Global,
    /// 参数由 FESkyComponent 写入并经本材质上传
    /// </summary>
    class   FE_API  FEMaterialSky:public FEMaterial
    {
    public:
        IMPLEMENT_CLASS_REFLECT_MINI(FEMaterialSky)
    public:
        /// <summary>
        /// 天空盒材质;pipeline 默认 "sky"(天空盒:色调映射 + sRGB 编码输出),
        /// 环境烘焙时为 "skyenv"(输出线性 HDR,供 FESkyEnvironment 烘进 cubemap)
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="pipeline">天空管线名称</param>
        FEMaterialSky(FEContext& ctx,const String& pipeline = "sky")
            :FEMaterial(ctx)
        {
            setup(pipeline);
            /// <summary>
            /// 自动关联内置 UBO(camera/全局 UBO 等)
            /// </summary>
            autoAttach();

            auto    cameraUBO   =   ctx.device().queryCache(FEConstUuid::CameraUBOId);
            /// <summary>
            /// 天空参数位于全局 UBO 的 _sky 段(块名 SkyBlock),这里显式绑定
            /// (统一走材质基类的天空环境绑定)
            /// </summary>
            bind(0,SB_Camera,   {cameraUBO});
            bindSkyEnvironment();

            /// <summary>
            /// 同步数据到显卡
            /// </summary>
            update();
        }
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源材质</param>
        FEMaterialSky(const FEMaterialSky& other)
            :FEMaterial(other)
        {}
        /// <summary>
        /// 析构
        /// </summary>
        virtual ~FEMaterialSky()
        {}
        /// <summary>
        /// 相机位于天空盒壳内部:基类对三角形图元默认设置背面剔除(CM_BACK),
        /// 盒体内表面朝向相机、在光栅化阶段全部被裁掉,导致天空不可见。
        /// 这里追加关闭剔除(CM_NULL),双面绘制整个天空壳。
        /// (cullMode 是动态状态,会覆盖管线 XML 中的静态设置,故必须在此覆盖)
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="pri">当前绘制的图元类型</param>
        virtual void    appDynamicState(CMDPtr cmd,EPrimitive pri) override
        {
            FEMaterial::appDynamicState(cmd,pri);
            cmd->setCullMode(CullMode::CM_NULL);
        }
    };
}
