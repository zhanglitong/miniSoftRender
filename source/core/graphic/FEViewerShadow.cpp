#include    "../../inc/graphic/FEViewerShadow.h"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/graphic/FEFrustumCull.h"
#include    "../../inc/graphic/FEGraphicEnums.h"

namespace   FE
{
    FEViewerShadow::FEViewerShadow(FEContext& ctx,ViewerUsages usages)
        :FEViewer(ctx,nullptr,nullptr,usages)
    {
        for (uint i = 0; i < CASCADE_COUNT; ++i)
            _mats[i]    =   mat4(1.0f);
        /// 阴影趟使用独立视口:主视口尺寸(如 1280x720)会把 2048x2048 的
        /// 深度附件裁成左下角一小块,导致阴影采样落空
        setViewSize(CASCADE_SIZE,CASCADE_SIZE);
        /// 各级级联的裁剪相机:只用于投影物剔除,矩阵由 fit() 逐帧重构
        for (uint c = 0; c < CASCADE_COUNT; ++c)
        {
            _lightCams[c]   =   new FECamera(ctx);
            _lightCams[c]->setViewSize(real(CASCADE_SIZE),real(CASCADE_SIZE));
        }
    }

    bool    FEViewerShadow::fit(Camera main,const real3& lightDir,float4& splits)
    {
        for (uint i = 0; i < CASCADE_COUNT; ++i)
            _mats[i]    =   mat4(1.0f);
        splits  =   float4(0,0,0,0);
        _main   =   main;
        if (main == nullptr)
            return  false;

        real    zNear   =   main->getNear();
        real    zFar    =   main->getFar();
        if (zFar <= zNear)
        {
            zNear   =   real(0.1);
            zFar    =   real(1000);
        }

        /// 对数划分三级级联(与 FECamera::logarithmicSplit 约定一致)
        real2s  cascade =   FECamera::logarithmicSplit(CASCADE_COUNT,zNear,zFar);
        while (cascade.size() < CASCADE_COUNT)
        {
            /// 极端 near/far 下补足到 3 级,避免数组越界
            real2   last    =   cascade.empty() ? real2(zNear,zFar) : cascade.back();
            cascade.push_back(real2(last.y,zFar));
        }

        const   mat4r   view    =   main->getView();
        const   real    fov     =   real(main->getFov());
        const   real2   vSize   =   main->getViewSize();
        const   real    aspect  =   (vSize.y > real(0)) ? (vSize.x / vSize.y) : real(1);
        for (uint c = 0; c < CASCADE_COUNT; ++c)
        {
            real3   center(real(0));
            real    radius  =   real(0);
            real3   up(real(0),real(1),real(0));
            _mats[c]    =   fitCascade(view,fov,aspect,cascade[c].x,cascade[c].y,lightDir,
                                       center,radius,up);
            /// 阴影裁剪相机:与级联光源矩阵同位置同朝向,横向放宽 2% 吸收
            /// 纹素对齐/包围球量化带来的边界差异,保证不会漏掉投影体
            Camera  cam =   _lightCams[c];
            if (cam == nullptr)
                continue;
            const   real    half    =   radius * real(1.02);
            cam->setEye(center + lightDir * (radius * real(2)));
            cam->setTarget(center);
            cam->setUp(up);
            cam->setOrtho(true);
            cam->setScaler(real(CASCADE_SIZE) / (half * real(2)));
            cam->setNear(real(0.001));
            cam->setFar(radius * real(4));
            cam->update();
        }

        splits  =   float4(float(cascade[0].y),
                           float(cascade[1].y),
                           float(cascade[2].y),
                           float(CASCADE_COUNT));
        return  true;
    }

    void    FEViewerShadow::cull()
    {
        onCull(0);
    }

    void    FEViewerShadow::onCull(uint32 requested)
    {
        if (_main == nullptr)
            return;
        auto    cull    =   _ctx.scene()->gpuFrustCull();
        if (cull == nullptr)
            return;

        /// LOD 选级沿用主相机位置:同一实例在主趟与阴影趟使用同一级几何,
        /// 避免两者轮廓不一致
        const   real3   eye =   _main->getEye();
        const   float4  lodPos(float(eye.x),float(eye.y),float(eye.z),0.0f);

        auto&   factorys    =   _ctx.scene()->factoryMgr().objects();
        RFactorys   targets;
        targets.reserve(factorys.size());
        for (auto& var : factorys)
        {
            if (!accepts(var->usages().data(),requested))
                continue;
            targets.push_back(var);
        }
        cull->computeShadow(_lightCams,CASCADE_COUNT,lodPos,targets);
    }

    void    FEViewerShadow::recordCascade(CMDPtr cmd,const GImgView& depth,uint size,
                                          const FERenderPassInfo& pass,uint cascade)
    {
        if (cmd == nullptr || depth == nullptr || cascade >= CASCADE_COUNT)
            return;
        /// 本级绘制只使用本级的裁剪结果
        FERenderPassInfo    stage   =   pass;
        stage._gpuCull              =   true;
        stage._cullCascade          =   int(cascade);

        FECmdBuffer::RenderInfo info =   {};
        info._depth         =   depth;
        info._colorCount    =   0;
        info._depthFormat   =   FMT_D32_UNORM;
        info._stencilFormat =   FMT_NONE;
        info._sampleCount   =   1;
        info._outputs       =   FEPipelineOutput::FE_PO_DEPTH;
        info._rect.set(0,0,size,size);
        cmd->beginRender(info);

        FEFramInfo  fram    =   FEFramInfo(0,cmd,stage);
        onMessage(MsgRender(fram));

        cmd->endRender(info);
    }

    mat4    FEViewerShadow::fitCascade(const mat4r& view,real fov,real aspect,
                                       real zNear,real zFar,const real3& lightDir,
                                       real3& center,real& radius,real3& up) const
    {
        /// 1. 直接在相机空间构造该级子视锥的 8 个角点(再变换到世界空间)
        const   real    tanY    =   std::tan(fov * real(0.5));
        const   real    tanX    =   tanY * aspect;
        const   mat4r   invView =   inverse(view);
        real3           corners[8];
        int             idx     =   0;
        for (int layer = 0; layer < 2; ++layer)
        {
            const   real    d   =   (layer == 0) ? zNear : zFar;
            for (int sy = -1; sy <= 1; sy += 2)
            {
                for (int sx = -1; sx <= 1; sx += 2)
                {
                    const   real4   p   =   invView * real4(real(sx) * d * tanX,
                                                            real(sy) * d * tanY,
                                                            -d, real(1));
                    corners[idx++]  =   real3(p) / p.w;
                }
            }
        }

        /// 2. 视锥包围球
        center  =   real3(real(0));
        for (int i = 0; i < 8; ++i)
            center  +=  corners[i];
        center  /=  real(8);

        radius  =   real(0);
        for (int i = 0; i < 8; ++i)
            radius  =   (std::max)(radius,length(corners[i] - center));
        if (radius < real(0.01))
            radius  =   real(0.01);
        /// 半径量化到 1/16,减少相机移动时的阴影抖动
        radius  =   std::ceil(radius * real(16)) / real(16);

        /// 3. 光源正交相机:位于光源一侧,朝包围球中心看
        up      =   (fabs(dot(lightDir,real3(real(0),real(1),real(0)))) > real(0.99))
                ?   real3(real(1),real(0),real(0))
                :   real3(real(0),real(1),real(0));
        const   real3   eye     =   center + lightDir * (radius * real(2));
        mat4r           lView   =   lookAt(eye,center,up);
        /// 4. 纹素对齐(阴影抗抖动):级联包围球中心随相机旋转连续移动,
        ///    若直接把光源视图平移量写入矩阵,同一世界点每帧会落到不同纹素,
        ///    阴影边缘(尤其 alpha 镂空叶片)就会滑动闪烁。
        ///    把平移吸附到阴影图纹素网格后,每帧只整体平移整数个纹素,图案保持稳定。
        const   real    texel   =   (radius * real(2)) / real(CASCADE_SIZE);
        lView[3][0] =   std::floor(lView[3][0] / texel) * texel;
        lView[3][1] =   std::floor(lView[3][1] / texel) * texel;
        const   mat4r   lProj   =   ortho(-radius,radius,-radius,radius,
                                          real(0.01),radius * real(4));
        return  mat4(lProj * lView);
    }
}
