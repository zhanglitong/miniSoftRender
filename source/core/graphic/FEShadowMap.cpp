#include    "../../inc/graphic/FEShadowMap.h"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/graphic/FELightMgr.h"
#include    "../../inc/graphic/FEShaderDefine.h"
#include    "../../inc/FEMessage.hpp"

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
        static_assert(sizeof(ShadowCsmGlobal) == 304,"ShadowCsmGlobal 必须与 FEGlobalUBO 阴影区段一致");
    }

    FEShadowMap::FEShadowMap(FEContext& ctx)
        :FEObject(ctx)
        ,_ctx(ctx)
    {
        _splits =   float4(0,0,0,0);
        /// 阴影趟使用独立视口:主视口尺寸(1280x720)会把 2048x2048 的
        /// 深度附件裁成左下角一小块,导致阴影采样落空
        _viewer =   new FEViewerShadow(_ctx,FEViewer::ViewerUsages(uint32_t(USAGE_Scene)));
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
        uint    target  =   CASCADE_SIZE;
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

    void    FEShadowMap::update(FEScene& scene)
    {
        _splits =   float4(0,0,0,0);
        if (_viewer == nullptr || !enabled())
            return;

        Camera  camera  =   scene.camera();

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
        /// 无主相机或无方向光:清空级联,阴影关闭
        if (camera == nullptr || light == nullptr)
        {
            _viewer->fit(nullptr,real3(real(0),real(0),real(1)),_splits);
            return;
        }

        real3   dir(float(light->_dir.x),float(light->_dir.y),float(light->_dir.z));
        if (length(dir) < real(1.0e-5))
            dir =   real3(real(0),real(0),real(1));
        dir =   normalize(dir);

        /// 级联划分、光源视锥拟合与各级裁剪相机均由阴影渲染器完成
        _viewer->fit(camera,dir,_splits);
    }

    bool    FEShadowMap::record(CMDPtr cmd,FEScene& scene)
    {
        UNUSED(scene);
        if (cmd == nullptr || !enabled() || _viewer == nullptr)
            return  false;

        auto        cached  =   _ctx.device().queryCache(FEConstUuid::GlobalUBOId);
        GPUBuffer   gpu     =   (cached != nullptr) ? cached->as<FEGPUBuffer>() : nullptr;
        if (gpu == nullptr)
            return  false;

        const   mat4*   mats    =   _viewer->matrices();
        ShadowCsmGlobal data;
        for (uint c = 0; c < CASCADE_COUNT; ++c)
            data._vp[c] =   mats[c];
        data._vpNow   =   mats[0];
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
        /// 阴影使用光源相机:每级级联单独裁剪,工厂按 _cullCascade 取本级结果
        pass._gpuCull           =   true;

        /// 逐级对投影物做 GPU 视锥裁剪:每级 52 万条命令全量提交会让 GPU
        /// 前端派发成为瓶颈,裁剪后只提交与本级级联相交的投影物。
        /// 裁剪由阴影渲染器用各级光源相机完成,须先于任何一级的录制
        _viewer->cull();

        for (uint c = 0; c < CASCADE_COUNT; ++c)
        {
            /// 阴影 VS 从 _shadowVPNow 读取当前级联矩阵:逐级整块重写,
            /// 保证每个级联录制时的矩阵与随后绘制一致
            ShadowCsmGlobal stage   =   data;
            stage._vpNow            =   mats[c];
            cmd->updateBuffer(gpu,&stage,sizeof(stage),offsetof(FEGlobalUBO,_shadowVP));
            /// updateBuffer 是 TRANSFER 写,绘制前需插入屏障让顶点阶段看到新矩阵
            constexpr uint32_t  STAGE_TRANSFER          =   0x1000; /// VK_PIPELINE_STAGE_TRANSFER_BIT
            constexpr uint32_t  STAGE_VERTEX_SHADER     =   0x0008; /// VK_PIPELINE_STAGE_VERTEX_SHADER_BIT
            constexpr uint32_t  ACCESS_TRANSFER_WRITE   =   0x1000; /// VK_ACCESS_TRANSFER_WRITE_BIT
            constexpr uint32_t  ACCESS_UNIFORM_READ     =   0x0008; /// VK_ACCESS_UNIFORM_READ_BIT
            cmd->pipelineBarrier(STAGE_TRANSFER,STAGE_VERTEX_SHADER,
                                 ACCESS_TRANSFER_WRITE,ACCESS_UNIFORM_READ);

            /// 录制本级:深度附件与矩阵已就绪,渲染器按本级裁剪结果绘制
            _viewer->recordCascade(cmd,_layerViews[c],_size,pass,c);
        }
        return  true;
    }
}
