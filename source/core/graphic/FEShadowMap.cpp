#include    "../inc/graphic/FEShadowMap.h"
#include    "../inc/graphic/FEScene.h"
#include    "../inc/graphic/FELightMgr.h"
#include    "../inc/graphic/FEShaderDefine.h"
#include    "../inc/FEMessage.hpp"

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 写入全局 UBO 的 CSM 数据块(偏移 112,长度 304)
        /// </summary>
        struct  ShadowCsmGlobal
        {
            mat4        _vp[3];
            mat4        _vpNow;
            float4      _splits;    ///< x/y/z=各级远平面, w=级联数
            float4      _params;    ///< enabled / texelSize / normalBias / depthBias
            float4      _params2;   ///< uvYSign / strength / 保留
        };
        static_assert(sizeof(ShadowCsmGlobal) == 304,
                      "ShadowCsmGlobal 必须与 FEGlobalUBO 阴影区段一致");
    }

    FEShadowMap::FEShadowMap(FEContext& ctx)
        :FEObject(ctx)
        ,_ctx(ctx)
    {
        for (uint i = 0; i < CASCADE_COUNT; ++i)
            _mats[i]    =   mat4(1.0f);
        _splits =   float4(0,0,0,0);
        /// 阴影趟使用独立视口:主视口尺寸(1280x720)会把 2048x2048 的
        /// 深度附件裁成左下角一小块,导致阴影采样落空
        _viewer =   new FEViewer(_ctx,nullptr,nullptr,
                                 FEViewer::ViewerUsages(uint32_t(USAGE_Scene)));
        _viewer->setViewSize(CASCADE_SIZE,CASCADE_SIZE);
    }

    FEShadowMap::~FEShadowMap()
    {
        destroy();
    }

    void    FEShadowMap::destroy()
    {
        _layerViews.clear();
        _texture    =   nullptr;
        _size       =   0;
    }

    void    FEShadowMap::resize(uint size)
    {
        /// 用户约定:3 级 × 2048,统一按固定分辨率创建
        UNUSED(size);
        const   uint    target  =   CASCADE_SIZE;
        if (_texture != nullptr && _size == target && enabled())
            return;

        _size       =   target;
        _texture    =   _ctx.device().createTexture();
        FETexture::CreateInfo   info;
        info._width         =   _size;
        info._height        =   _size;
        info._format        =   FMT_D32_UNORM;
        info._depth         =   true;
        info._renderTarget  =   true;
        /// 2D 数组:3 级级联各占一层
        info._layers        =   CASCADE_COUNT;
        info._array         =   true;
        /// 深度图用手动 3x3 PCF(最近邻采样),同时避免部分设备
        /// 不支持深度格式的线性过滤
        info._magFilter     =   FILTER_NEAREST;
        info._minFilter     =   FILTER_NEAREST;
        info._addressMode   =   ADDRESS_CLAMP_TO_EDGE;
        if (_texture == nullptr || !_texture->create(info) || _texture->image() == nullptr)
        {
            LOG_ERR("FEShadowMap: create shadow array texture failed");
            _texture    =   nullptr;
            return;
        }

        /// 每一层单独创建 2D 视图,作为该级级联的深度附件
        _layerViews.clear();
        for (uint c = 0; c < CASCADE_COUNT; ++c)
        {
            GImgView    view    =   _texture->image()->createView(0,1,c,1);
            if (view == nullptr)
            {
                LOG_ERR("FEShadowMap: create cascade view %u failed",c);
                destroy();
                return;
            }
            _layerViews.push_back(view);
        }

        _texture->setObjectId(FEConstUuid::ShadowTexId);
        _ctx.device().cacheObject(_texture.get());
    }

    mat4    FEShadowMap::fitCascade(const mat4r& view,real fov,real aspect,
                                    real zNear,real zFar,const real3& lightDir) const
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
        real3   center(real(0));
        for (int i = 0; i < 8; ++i)
            center  +=  corners[i];
        center  /=  real(8);

        real    radius  =   real(0);
        for (int i = 0; i < 8; ++i)
            radius  =   (std::max)(radius,length(corners[i] - center));
        if (radius < real(0.01))
            radius  =   real(0.01);
        /// 半径量化到 1/16,减少相机移动时的阴影抖动
        radius  =   std::ceil(radius * real(16)) / real(16);

        /// 3. 光源正交相机:位于光源一侧,朝包围球中心看
        const   real3   up      =   (fabs(dot(lightDir,real3(real(0),real(1),real(0)))) > real(0.99))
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

    void    FEShadowMap::update(FEScene& scene)
    {
        _splits =   float4(0,0,0,0);
        for (uint i = 0; i < CASCADE_COUNT; ++i)
            _mats[i]    =   mat4(1.0f);

        Camera  camera  =   scene.camera();
        if (camera == nullptr || !enabled())
            return;

        real    zNear   =   camera->getNear();
        real    zFar    =   camera->getFar();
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

        /// 主方向光:_dir 指向光源
        FELightDir* light   =   nullptr;
        for (auto& var : _ctx.device().lights().data())
        {
            if (var.second == nullptr)
                continue;
            light   =   var.second->as<FELightDir>();
            if (light != nullptr)
                break;
        }
        if (light == nullptr)
            return;

        real3   dir(float(light->_dir.x),float(light->_dir.y),float(light->_dir.z));
        if (length(dir) < real(1.0e-5))
            dir =   real3(real(0),real(0),real(1));
        dir =   normalize(dir);

        const   mat4r   view    =   camera->getView();
        const   real    fov     =   real(camera->getFov());
        const   real2   vSize   =   camera->getViewSize();
        const   real    aspect  =   (vSize.y > real(0)) ? (vSize.x / vSize.y) : real(1);
        for (uint c = 0; c < CASCADE_COUNT; ++c)
        {
            _mats[c]    =   fitCascade(view,fov,aspect,cascade[c].x,cascade[c].y,dir);
        }

        _splits =   float4(float(cascade[0].y),
                           float(cascade[1].y),
                           float(cascade[2].y),
                           float(CASCADE_COUNT));
    }

    bool    FEShadowMap::record(CMDPtr cmd,FEScene& scene)
    {
        UNUSED(scene);
        if (cmd == nullptr || !enabled())
            return  false;

        auto        cached  =   _ctx.device().queryCache(FEConstUuid::GlobalUBOId);
        GPUBuffer   gpu     =   (cached != nullptr) ? cached->as<FEGPUBuffer>() : nullptr;
        if (gpu == nullptr)
            return  false;

        ShadowCsmGlobal data;
        for (uint c = 0; c < CASCADE_COUNT; ++c)
            data._vp[c] =   _mats[c];
        data._vpNow   =   _mats[0];
        data._splits  =   _splits;
        /// 无有效相机时只关闭阴影,不录制
        if (_splits.w < 0.5f)
        {
            data._params    =   float4(0,0,0,0);
            data._params2   =   float4(0,0,0,0);
            cmd->updateBuffer(gpu,&data,sizeof(data),offsetof(FEGlobalUBO,_shadowVP));
            return  false;
        }

        data._params    =   float4(1.0f,
                                   1.0f / float(_size),
                                   0.02f,
                                   0.0005f);
        /// 阴影图以正高度视口渲染(不翻转),而主相机投影已按 Vulkan NDC 做了
        /// Y 翻转,因此采样时需把 NDC 的 Y 再翻一次才能与光源矩阵对应
        data._params2   =   float4(1.0f,1.0f,0,0);
        cmd->updateBuffer(gpu,&data,sizeof(data),offsetof(FEGlobalUBO,_shadowVP));

        FEPassDesc  desc;
        desc._id                                =   FE_PASS_ID("shadow");
        desc._state._depthTest                  =   true;
        desc._state._depthWrite                 =   true;
        desc._state._blend                      =   false;
        desc._state._shaderPass                 =   "shadow";
        desc._state._colorAttachmentCount       =   0;
        desc._state._sampleCount                =   1;
        desc._state._cullMode                   =   2;
        desc._state._depthCompare               =   FEDC_LESS_EQUAL;
        /// 阴影图使用深度-only(N32)格式:管线深度附件格式必须同步覆盖
        desc._state._depthFormat                =   FMT_D32_UNORM;
        desc._state._depthBias                  =   true;
        desc._state._depthBiasConstant          =   1.5f;
        desc._state._depthBiasSlope             =   2.0f;

        FERenderPassInfo    pass;
        pass._queueMin          =   RenderQueue::RQ_OPAQUE_BEGIN;
        pass._queueMax          =   RenderQueue::RQ_OPAQUE_END;
        pass._materialDesc      =   &desc;
        pass._drawUi            =   false;
        /// 阴影使用光源相机,不能复用主相机视锥裁剪后的间接命令
        pass._gpuCull           =   false;

        for (uint c = 0; c < CASCADE_COUNT; ++c)
        {
            /// 阴影 VS 从 _shadowVPNow 读取当前级联矩阵:逐级整块重写,
            /// 保证每个级联录制时的矩阵与随后绘制一致
            ShadowCsmGlobal stage   =   data;
            stage._vpNow            =   _mats[c];
            cmd->updateBuffer(gpu,&stage,sizeof(stage),offsetof(FEGlobalUBO,_shadowVP));
            /// updateBuffer 是 TRANSFER 写,绘制前需插入屏障让顶点阶段看到新矩阵
            constexpr uint32_t  STAGE_TRANSFER          =   0x1000; /// VK_PIPELINE_STAGE_TRANSFER_BIT
            constexpr uint32_t  STAGE_VERTEX_SHADER     =   0x0008; /// VK_PIPELINE_STAGE_VERTEX_SHADER_BIT
            constexpr uint32_t  ACCESS_TRANSFER_WRITE   =   0x1000; /// VK_ACCESS_TRANSFER_WRITE_BIT
            constexpr uint32_t  ACCESS_UNIFORM_READ     =   0x0008; /// VK_ACCESS_UNIFORM_READ_BIT
            cmd->pipelineBarrier(STAGE_TRANSFER,STAGE_VERTEX_SHADER,
                                 ACCESS_TRANSFER_WRITE,ACCESS_UNIFORM_READ);

            FECmdBuffer::RenderInfo info =   {};
            info._depth         =   _layerViews[c];
            info._colorCount    =   0;
            info._depthFormat   =   FMT_D32_UNORM;
            info._stencilFormat =   FMT_NONE;
            info._sampleCount   =   1;
            info._outputs       =   FEPipelineOutput::FE_PO_DEPTH;
            info._rect.set(0,0,_size,_size);
            cmd->beginRender(info);

            if (_viewer != nullptr)
            {
                FEFramInfo  fram    =   FEFramInfo(0,cmd,pass);
                _viewer->onMessage(MsgRender(fram));
            }

            cmd->endRender(info);
        }
        return  true;
    }
}
