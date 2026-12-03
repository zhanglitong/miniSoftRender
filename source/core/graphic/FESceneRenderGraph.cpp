#include    "graphic/FESceneRenderGraph.hpp"
#include    "graphic/FEScene.h"

namespace   FE
{
    void    FESceneRenderGraph::reset()
    {
        _graph.beginFrame(0);
        _layers.clear();
        _scene      =   nullptr;
        _targets    =   FrameTargets{};
    }

    void    FESceneRenderGraph::build(FEScene& scene,const FrameTargets& targets)
    {
        _scene      =   &scene;
        _targets    =   targets;

        _graph.beginFrame(_frameIndex++);
        _layers.clear();

        const   FERDGResourceId color    =   _graph.importImage(imageDesc(targets._color)
                                                                , targets._color
                                                                , "scene.color");
        const   FERDGResourceId resolve  =   targets._resolve ? _graph.importImage(   imageDesc(targets._resolve)
                                                                                    , targets._resolve
                                                                                    , "scene.resolve")
                                           : FERDGResourceId();
        const   FERDGResourceId depth    =   targets._depth ? _graph.importImage( imageDesc(targets._depth)
                                                                                , targets._depth
                                                                                , "scene.depth")
                                           : FERDGResourceId();

        const   auto    addLayer    =   [&](const char* name,ViewerUsage usage, bool clear,bool resolveMsaa) -> bool
        {
            const   FERDGPassId pass    =   _graph.addPass(name,RDG_PASS_GRAPHIC);
            if (!pass.isValid())
                return  false;

            FERDGColorAttachmentDesc    colorDesc;
            colorDesc._resource =   color;
            colorDesc._resolve  =   resolveMsaa ? resolve : FERDGResourceId();
            colorDesc._load     =   clear ? RDG_LOAD_CLEAR : RDG_LOAD_LOAD;
            colorDesc._store    =   RDG_STORE_STORE;
            colorDesc._clear    =   targets._clearColor;
            _graph.color(pass,colorDesc);

            if (depth.isValid())
            {
                FERDGDepthAttachmentDesc    depthDesc;
                depthDesc._resource =   depth;
                depthDesc._load     =   clear ? RDG_LOAD_CLEAR : RDG_LOAD_LOAD;
                depthDesc._store    =   RDG_STORE_DONT_CARE;
                _graph.depth(pass,depthDesc);
            }

            RectU32 rect;
            rect.set(0,0,targets._width,targets._height);
            _graph.setRect(pass,rect);

            _layers.push_back({pass,uint32(usage)});
            return  true;
        };

        /// 背景先清屏；场景/UI/Overlay 逐层加载；MSAA 解析放在最后一层
        if (!addLayer("Background", ViewerUsage::USAGE_Background,true,false))
            return;
        if (!addLayer("Scene",      ViewerUsage::USAGE_Scene,false,false))
            return;
        if (!addLayer("UI",         ViewerUsage::USAGE_GUI,false,false))
            return;
        addLayer("Overlay",         ViewerUsage::USAGE_Overlay,false,true);
    }

    bool    FESceneRenderGraph::compile()
    {
        return  _graph.compile();
    }

    bool    FESceneRenderGraph::execute(CMDPtr cmd)
    {
        if (cmd == nullptr)
            return  false;

        return  _graph.execute(*cmd,[this,cmd](FERDGPassId pass)
        {
            for (size_t i = 0; i < _layers.size(); ++i)
            {
                if (_layers[i]._pass == pass)
                {
                    broadcastLayer(cmd,_layers[i]._usages);
                    break;
                }
            }
        });
    }

    void    FESceneRenderGraph::broadcastLayer(CMDPtr cmd,uint32 usages)
    {
        if (_scene == nullptr)
            return;

        for (auto viewer : _scene->viewerMgr().objects())
        {
            FEFramInfo  info    =   {ViewerUsages(usages), cmd};
            viewer->onMessage(MsgRender(info));
        }
    }

    FERDGImageDesc  FESceneRenderGraph::imageDesc(GImgView view)
    {
        FERDGImageDesc  desc;
        if (view == nullptr || view->cInfo()._image == nullptr)
            return  desc;

        const   auto&   ci  =   view->cInfo()._image->cInfo();
        desc._format    =   ci._format;
        desc._width     =   ci._width;
        desc._height    =   ci._height;
        desc._depth     =   ci._depth;
        desc._mips      =   ci._mips;
        desc._layers    =   ci._layer;
        desc._samples   =   ci._samples;
        return  desc;
    }
}
