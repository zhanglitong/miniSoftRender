#include    "../../inc/graphic/FEPlanarReflection.h"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/graphic/FEShaderDefine.h"
#include    "../../inc/graphic/FEGPUBuffer.h"
#include    "../../inc/FEMessage.hpp"
#include    "../../inc/FELog.hpp"

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 写入全局 UBO 的平面反射数据块(偏移 416,长度 80)
        /// </summary>
        struct  ReflectGlobal
        {
            mat4        _vp;
            float4      _params;    ///< enabled / 水面高度 / uvYSign / 保留
        };
        static_assert(sizeof(ReflectGlobal) == 80,
                      "ReflectGlobal 必须与 FEGlobalUBO 反射区段一致");
    }

    FEPlanarReflection::FEPlanarReflection(FEContext& ctx)
        :FEObject(ctx)
        ,_ctx(ctx)
    {
        _camera =   new FECamera(_ctx);
    }

    FEPlanarReflection::~FEPlanarReflection()
    {
        destroy();
    }

    void    FEPlanarReflection::destroy()
    {
        _viewer     =   nullptr;
        _camera     =   nullptr;
        _depthView  =   nullptr;
        _depthImage =   nullptr;
        _color      =   nullptr;
        _width      =   0;
        _height     =   0;
    }

    bool    FEPlanarReflection::setup(uint width,uint height,FEFormat format)
    {
        // 半分辨率:反射本身经过水面菲涅尔/波浪扰动,无需全分辨率
        const   uint    w   =   (std::max)(uint(16),width  / 2);
        const   uint    h   =   (std::max)(uint(16),height / 2);
        if (_color != nullptr && _width == w && _height == h
            &&  _color->format() == format && isValid())
            return  true;

        // 颜色纹理对象跨 resize 复用:create() 参数变化时原地重建,
        // 并通过纹理重建通知让已绑定的水面材质自动重绑,避免悬空指针
        if (_color == nullptr)
        {
            _color  =   _ctx.device().createTexture();
            if (_color == nullptr)
                return  false;
            _color->setObjectId(FEConstUuid::PlanarReflectTexId);
            _ctx.device().cacheObject(_color.get());
        }
        {
            FETexture::CreateInfo   ci;
            ci._width       =   w;
            ci._height      =   h;
            ci._format      =   format;
            ci._magFilter   =   FILTER_LINEAR;
            ci._minFilter   =   FILTER_LINEAR;
            ci._addressMode =   ADDRESS_CLAMP_TO_EDGE;
            ci._renderTarget=   true;
            if (!_color->create(ci) || _color->imageView() == nullptr)
            {
                LOG_ERR("FEPlanarReflection.setup: create color target failed");
                destroy();
                return  false;
            }
        }

        // 2. 深度目标(单采样),尺寸随颜色目标变化重建
        _depthView  =   nullptr;
        _depthImage =   _ctx.device().createGImage();
        {
            FEGImage::CreateInfo    info    =   {};
            info._width     =   w;
            info._height    =   h;
            info._depth     =   1;
            info._usage     =   USAGE_DEPTH_STENCIL_ATTACHMENT;
            info._type      =   IT_2D;
            info._format    =   FMT_D32_S8_UNORM;
            info._aspect    =   ASPECT_DEPTH_BIT;
            info._layout    =   IL_UNDEFINED;
            info._samples   =   1;
            if (!_depthImage->create(info))
            {
                LOG_ERR("FEPlanarReflection.setup: create depth target failed");
                destroy();
                return  false;
            }
            _depthView  =   _depthImage->createView();
        }

        // 3. 反射专用查看器:只渲染背景(天空)与场景,尺寸覆盖为半分辨率
        if (_viewer == nullptr)
        {
            _viewer =   new FEViewer(_ctx,nullptr,nullptr
                                    ,FEViewer::ViewerUsages(uint32_t(USAGE_Background) | uint32_t(USAGE_Scene)));
        }
        _viewer->setViewSize(w,h);
        if (_camera == nullptr)
            _camera =   new FECamera(_ctx);
        _camera->setViewSize(real2(real(w),real(h)));
        _width  =   w;
        _height =   h;
        return  true;
    }

    void    FEPlanarReflection::update(FEScene& scene)
    {
        Camera  main    =   scene.camera();
        if (main == nullptr || !isValid())
            return;

        /// 关于 y=_planeHeight 平面镜像眼睛/目标/上方向
        const   real    h       =   _planeHeight;
        const   real3   eye     =   main->getEye();
        const   real3   target  =   main->getTarget();
        const   real3   up      =   main->getUp();

        _camera->setEye   (real3(eye.x,    h * real(2) - eye.y,    eye.z));
        _camera->setTarget(real3(target.x, h * real(2) - target.y, target.z));
        _camera->setUp    (real3(up.x,    -up.y,                   up.z));

        _camera->setViewSize(real2(real(_width),real(_height)));
        _camera->setFov(main->getFov());
        _camera->setNearFar(main->getNearFar());
        _camera->updatePerspective();

        _reflectVP  =   mat4(_camera->getProject() * _camera->getView());
    }

    bool    FEPlanarReflection::record(CMDPtr cmd,FEScene& scene)
    {
        if (cmd == nullptr || !isValid())
            return  false;

        auto        cached  =   _ctx.device().queryCache(FEConstUuid::GlobalUBOId);
        GPUBuffer   gpu     =   (cached != nullptr) ? cached->as<FEGPUBuffer>() : nullptr;
        if (gpu == nullptr)
            return  false;

        ReflectGlobal   data;
        data._vp    =   _reflectVP;
#ifdef INVERT_VIEWPORT
        data._params=   float4(1.0f,float(_planeHeight),1.0f,0.0f);
#else
        data._params=   float4(1.0f,float(_planeHeight),0.0f,0.0f);
#endif
        cmd->updateBuffer(gpu,&data,sizeof(data),offsetof(FEGlobalUBO,_reflectVP));

        /// 反射相机与主相机视锥不同,临时关闭主相机 GPU 裁剪后的间接命令
        RFactorys   factories   =   scene.factoryMgr().objects();
        std::vector<std::pair<RFactory,bool>>   cullRestore;
        for (auto& var : factories)
        {
            const bool  oldCull =   var->supportGPUCull();
            if (oldCull)
            {
                var->setGPUCull(false);
                cullRestore.push_back({var,oldCull});
            }
        }

        scene.writeCameraData(cmd,_camera);

        FECmdBuffer::RenderInfo info =   {};
        info._depth         =   _depthView;
        info._colors        =   {_color->imageView()};
        info._colorCount    =   1;
        info._sampleCount   =   1;
        info._colorFormats[0]   =   _color->format();
        info._depthFormat   =   FMT_D32_S8_UNORM;
        info._stencilFormat =   FMT_D32_S8_UNORM;
        info._outputs       =   FEPipelineOutput::FE_PO_COLOR | FEPipelineOutput::FE_PO_DEPTH;
        info._clearColor    =   float4(0,0,0,1);
        info._rect.set(0,0,_width,_height);
        cmd->beginRender(info);

        FERenderPassInfo    pass;
        /// 仅不透明区间:水面自身在混合队列,天然不会自我反射
        pass._queueMin      =   RenderQueue::RQ_OPAQUE_BEGIN;
        pass._queueMax      =   RenderQueue::RQ_OPAQUE_END;
        pass._drawUi        =   false;
        pass._gpuCull       =   false;

        /// 用反射专用查看器渲染:其视口尺寸为半分辨率目标,
        /// 且内部仍遍历场景工厂,只受队列区间(不透明)筛选
        FEFramInfo  fram    =   FEFramInfo(0,cmd,pass);
        _viewer->onMessage(MsgRender(fram));

        cmd->endRender(info);

        for (auto& item : cullRestore)
            item.first->setGPUCull(item.second);

        return  true;
    }
}
