#pragma     once

#include    "FETexture.h"
#include    "../FENotify.hpp"

namespace   FE
{
    /// <summary>
    /// 全局内建环境(IBL)资源:镜面预滤波 cubemap + 漫反射辐照度 cubemap + BRDF LUT,
    /// 由 FEContext 持有唯一一份,与场景/节点树无关。
    /// PBR 材质默认直接引用这里的贴图,替换环境时通过 notify 广播,
    /// 材质收到通知自行重绑,调用方无需遍历节点树逐材质注入
    /// </summary>
    class   FE_API  FEEnvironment :public FENotify
    {
    public:
        /// <summary>
        /// 构造内建环境(初始未就绪)
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEEnvironment(FEContext& ctx)
            :FENotify(ctx)
        {}
        /// <summary>
        /// 环境是否就绪:镜面与辐照度贴图均已提供
        /// </summary>
        /// <returns>true 表示可以下发给材质</returns>
        inline  bool    ready() const
        {
            return  _environment != nullptr && _irradiance != nullptr;
        }
        /// <summary>
        /// 设置/替换环境贴图,完成后广播通知(材质据此重绑描述符)。
        /// 贴图对象本身可沿用同一 FETexture(修改 create 参数会触发纹理级通知),
        /// 也可以直接换成新对象,由材质按本通知切换
        /// </summary>
        /// <param name="environment">镜面预滤波 cubemap(带 mip 链)</param>
        /// <param name="irradiance">漫反射辐照度 cubemap,为空时复用 environment</param>
        /// <param name="brdfLUT">BRDF 积分 LUT,为空时保留原有 LUT</param>
        inline  void    set(TexPtr environment,TexPtr irradiance,TexPtr brdfLUT = nullptr)
        {
            _environment    =   environment;
            _irradiance     =   (irradiance != nullptr) ? irradiance : environment;
            if  (brdfLUT != nullptr)
                _brdfLUT    =   brdfLUT;
            /// 广播:订阅的 PBR 材质按新贴图重绑
            fireNotify();
        }
        /// <summary>
        /// 清空并广播(设备销毁前释放 GPU 贴图)
        /// </summary>
        inline  void    clear()
        {
            _environment    =   nullptr;
            _irradiance     =   nullptr;
            _brdfLUT        =   nullptr;
            fireNotify();
        }
        /// <summary>
        /// 获取镜面预滤波 cubemap
        /// </summary>
        /// <returns>环境贴图,未设置时为空</returns>
        inline  TexPtr  environment() const
        {
            return  _environment;
        }
        /// <summary>
        /// 获取漫反射辐照度 cubemap
        /// </summary>
        /// <returns>辐照度贴图,未设置时为空</returns>
        inline  TexPtr  irradiance() const
        {
            return  _irradiance;
        }
        /// <summary>
        /// 获取 BRDF 积分 LUT
        /// </summary>
        /// <returns>LUT 贴图,未创建时为空</returns>
        inline  TexPtr  brdfLUT() const
        {
            return  _brdfLUT;
        }
    protected:
        /// <summary>
        /// 镜面预滤波 cubemap(按 roughness 采样 mip 链)
        /// </summary>
        TexPtr  _environment;
        /// <summary>
        /// 漫反射辐照度 cubemap(球谐预卷积结果)
        /// </summary>
        TexPtr  _irradiance;
        /// <summary>
        /// BRDF 积分 LUT(split-sum 第二项,全局一份)
        /// </summary>
        TexPtr  _brdfLUT;
    };
}
