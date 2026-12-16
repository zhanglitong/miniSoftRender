#include    "../../inc/graphic/FESelectionOutline.h"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/graphic/FEPassDefine.h"
#include    "../../inc/graphic/FEViewerMgr.hpp"

namespace   FE
{
    namespace
    {
        /// <summary>描边合成参数:与 outline/shader.frag 的 std140 布局一致</summary>
        struct  OutlineParams
        {
            float4  _color;     ///< 描边颜色(线性 RGBA)
            float4  _params;    ///< x/y=1/宽高,z=像素宽度,w=保留
        };
        static_assert(sizeof(OutlineParams) == 32,"OutlineParams 必须与 std140 布局一致");

        /// <summary>递归查找节点树中的选中节点(FLAG_SELECTED)</summary>
        /// <param name="nodes">待检查的节点列表</param>
        /// <returns>true 表示存在选中节点</returns>
        bool    hasSelectedNode(const Nodes& nodes)
        {
            for (auto& node : nodes)
            {
                if (node == nullptr)
                    continue;
                if (node->flags().hasFlag(FLAG_SELECTED))
                    return  true;
                if (hasSelectedNode(node->children()))
                    return  true;
            }
            return  false;
        }
    }

    FESelectionOutline::FESelectionOutline(FEScene& scene)
        :FEObject(scene.ctx())
        ,_scene(&scene)
    {
    }

    void    FESelectionOutline::setWidth(float width)
    {
        if (width < 1.0f)
            width   =   1.0f;
        if (width > 8.0f)
            width   =   8.0f;
        _width  =   width;
    }

    bool    FESelectionOutline::anySelected() const
    {
        if (_scene == nullptr)
            return  false;
        /// 大场景(几十万节点)每帧递归扫描代价极高,只在缓存失效时重扫:
        /// 选中标记变化由 FEScene::onNodePropChanged 调用 invalidateSelection 通知
        if (!_selectionDirty)
            return  _anySelected;
        _anySelected    =   hasSelectedNode(_scene->nodeTree().topLevelNodes());
        _selectionDirty =   false;
        return  _anySelected;
    }

    void    FESelectionOutline::resize(uint width,uint height)
    {
        _maskTex    =   nullptr;
        _sampleView =   nullptr;
        _colorView  =   nullptr;
        _depth      =   nullptr;
        _depthView  =   nullptr;
        _size       =   uint2(width,height);

        Device  device  =   _scene != nullptr ? _scene->device() : nullptr;
        if (device == nullptr || width == 0 || height == 0)
            return;

        /// 颜色:与交换链同格式,既作描边遮罩颜色附件又作采样源
        auto    maskTex =   device->createTexture();
        FETexture::CreateInfo   tci;
        tci._width          =   width;
        tci._height         =   height;
        tci._format         =   _scene->swapchainColorFormat();
        tci._magFilter      =   FILTER_NEAREST;
        tci._minFilter      =   FILTER_NEAREST;
        tci._addressMode    =   ADDRESS_CLAMP_TO_EDGE;
        tci._renderTarget   =   true;
        if (maskTex && maskTex->create(tci) && maskTex->imageView())
        {
            _maskTex    =   maskTex;
            _sampleView =   maskTex->imageView();
            _colorView  =   maskTex->image()->createView(0,1);
        }

        /// 深度:独立单采样目标,只服务于遮罩趟内部的遮挡测试
        auto    depth   =   device->createGImage();
        FEGImage::CreateInfo    info;
        info._width     =   width;
        info._height    =   height;
        info._depth     =   1;
        info._usage     =   USAGE_DEPTH_STENCIL_ATTACHMENT;
        info._type      =   IT_2D;
        info._format    =   FMT_D32_S8_UNORM;
        info._aspect    =   ASPECT_DEPTH_BIT;
        info._layout    =   IL_UNDEFINED;
        info._samples   =   1;
        if (depth && depth->create(info))
        {
            _depth      =   depth;
            _depthView  =   depth->createView();
        }

        bindResources();
    }

    void    FESelectionOutline::createComposite()
    {
        _pipeline   =   nullptr;
        _dsets.clear();
        _ubo        =   nullptr;

        Device  device  =   _scene != nullptr ? _scene->device() : nullptr;
        if (device == nullptr)
            return;

        /// 管线由 loadPipelines 按 using_defult 生成:名字为 前缀/图元名
        Pipeline    pl;
        if (!device->pipelines().query("outline/" + String(nameOfEnum(PRI_TRIANGLES)),pl) || pl == nullptr)
        {
            LOG_ERR("FESelectionOutline: outline pipeline not found, selection outline disabled");
            return;
        }
        _pipeline   =   pl;
        _dsets      =   pl->createDSets();
        if (_dsets.empty())
        {
            LOG_ERR("FESelectionOutline: outline pipeline createDSets failed, selection outline disabled");
            return;
        }

        _ubo    =   device->createUBO();
        if (_ubo == nullptr || !_ubo->create({sizeof(OutlineParams),HOST_COHERENT_BIT}))
        {
            _ubo    =   nullptr;
            LOG_ERR("FESelectionOutline: outline params UBO create failed, selection outline disabled");
            return;
        }
        bindResources();
    }

    void    FESelectionOutline::bindResources()
    {
        if (_dsets.empty() || _ubo == nullptr)
            return;

        Object  uboObj  =   Object(static_cast<FEObject*>(_ubo.get()));
        for (auto& dset : _dsets)
        {
            if (dset == nullptr || dset->cInfo()._set != 0)
                continue;
            dset->setBinding(0,{uboObj},{sizeof(OutlineParams)},{0});
            if (_maskTex != nullptr)
            {
                Object  texObj  =   Object(static_cast<FEObject*>(_maskTex.get()));
                dset->setBinding(1,{texObj});
            }
            dset->update();
        }
    }

    void    FESelectionOutline::destroy()
    {
        _maskTex    =   nullptr;
        _sampleView =   nullptr;
        _colorView  =   nullptr;
        _depth      =   nullptr;
        _depthView  =   nullptr;
        _dsets.clear();
        _pipeline   =   nullptr;
        _ubo        =   nullptr;
    }

    void    FESelectionOutline::recordMask(CMDPtr cmd)
    {
        if (cmd == nullptr || _scene == nullptr)
            return;

        FEPassDesc  desc;
        desc._id                            =   FE_PASS_ID("selection");
        desc._state._depthTest              =   true;
        desc._state._depthWrite             =   true;
        desc._state._blend                  =   false;
        desc._state._shaderPass             =   "selection";
        /// 遮罩目标固定为单采样颜色 + 深度,与主场景的 MSAA 配置无关
        desc._state._colorAttachmentCount   =   1;
        desc._state._sampleCount            =   1;

        FERenderPassInfo    pass;
        /// 遮罩包含不透明与透明对象(玻璃等选中后同样需要描边)
        pass._queueMin          =   RenderQueue::RQ_OPAQUE_BEGIN;
        pass._queueMax          =   RenderQueue::RQ_BLEND_END;
        pass._materialDesc      =   &desc;
        pass._drawUi            =   false;

        for (auto viewer : _scene->viewerMgr().objects())
        {
            FEFramInfo  fram    =   FEFramInfo(0,cmd,pass);
            viewer->onMessage(MsgRender(fram));
        }
    }

    void    FESelectionOutline::recordComposite(CMDPtr cmd,const FECmdBuffer::RenderInfo& info)
    {
        if (cmd == nullptr || _pipeline == nullptr || _dsets.empty())
            return;
        if (_maskTex == nullptr || _ubo == nullptr)
            return;

        OutlineParams   params;
        params._color   =   _color;
        params._params  =   float4(_size.x > 0 ? 1.0f / float(_size.x) : 0.0f,
                                   _size.y > 0 ? 1.0f / float(_size.y) : 0.0f,
                                   _width,
                                  0.0f);
        _ubo->update(&params,sizeof(params),0);

        cmd->bindPipeline(_pipeline);
        cmd->setCullMode(CullMode::CM_NULL);
        cmd->setDepthTest(false);

        /// 管线启用 VIEWPORT/SCISSOR 动态状态:新渲染趟必须显式设置
        FECmdBuffer::Viewport   viewPort    =
        {
            0.0f,0.0f,(float)_size.x,(float)_size.y,0.0f,1.0f
        };
        RectU32 rect    =   info.rect();
        cmd->setViewport(0,1,&viewPort);
        cmd->setScissor(0,1,&rect);

        FECmdBuffer::DSetBind   bind    =   {};
        bind.plBindPoint    =   PL_GRAPIC;
        bind.plLayout       =   _pipeline->nativeLayout();
        bind.firstSet       =   0;
        bind.dSets          =   _dsets;
        cmd->bindDescriptors(bind);
        cmd->draw(0,3,0,1);     // 全屏三角形(顶点在 VS 里展开)
    }

    bool    FESelectionOutline::renderMask(CMDPtr cmd)
    {
        if (cmd == nullptr || _colorView == nullptr || _depthView == nullptr)
            return  false;

        FECmdBuffer::RenderInfo info    =   {};
        info._colors            =   {_colorView};
        info._colorCount        =   1;
        info._colorFormats[0]   =   _scene != nullptr ? _scene->swapchainColorFormat()
                                                      : FMT_R8G8B8A8_UNORM;
        info._depth             =   _depthView;
        info._depthFormat       =   FMT_D32_S8_UNORM;
        info._stencilFormat     =   FMT_D32_S8_UNORM;
        info._sampleCount       =   1;
        info._outputs           =   FEPipelineOutput::FE_PO_COLOR | FEPipelineOutput::FE_PO_DEPTH;
        info._clearColor        =   float4(0,0,0,0);
        info._rect.set(0,0,_size.x,_size.y);
        cmd->beginRender(info);

        recordMask(cmd);

        cmd->endRender(info);
        return  true;
    }

    void    FESelectionOutline::composite(CMDPtr cmd,const FECmdBuffer::RenderInfo& rsInfo)
    {
        if (cmd == nullptr || _pipeline == nullptr || _dsets.empty())
            return;
        if (_maskTex == nullptr || _ubo == nullptr)
            return;

        FECmdBuffer::RenderInfo info    =   rsInfo;
        info._loadColor =   true;
        info._loadDepth =   true;
        cmd->beginRender(info);

        recordComposite(cmd,info);

        cmd->endRender(info);
    }
}
