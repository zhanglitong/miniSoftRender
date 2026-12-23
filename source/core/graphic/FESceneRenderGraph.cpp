#include    "../../inc/graphic/FESceneRenderGraph.hpp"
#include    "../../inc/graphic/FEScene.h"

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

        /// 选中描边:作为图内 pass 放在 Scene 之后、UI 之前。
        /// 遮罩独立单采样目标,合成趟写回主颜色目标,避免描边盖住 UI,
        /// 也避免 UI 之后再次 beginRender 造成的重复解析
        const   auto    addSelectionPasses  =   [&]()
        {
            /// 基础 PBR 模式/多趟冻结时屏蔽选中描边两趟
            if (!scene.multiPassEnabled())
                return;
            FESelectionOutline& outline =   scene._selectionOutline;
            if (!outline.anySelected() || !outline.hasTargets())
                return;

            const   FERDGResourceId maskColor   =   _graph.importImage(imageDesc(outline.colorView())
                                                                    ,   outline.colorView()
                                                                    ,   "selection.color");
            const   FERDGResourceId maskDepth   =   _graph.importImage(imageDesc(outline.depthView())
                                                                    ,   outline.depthView()
                                                                    ,   "selection.depth");
            if (!maskColor.isValid() || !maskDepth.isValid())
                return;

            RectU32     rect;
            rect.set(0,0,targets._width,targets._height);

            /// 遮罩趟:清空遮罩后把选中对象写进去
            const   FERDGPassId maskPass    =   _graph.addPass("SelectionMask",RDG_PASS_GRAPHIC);
            FERDGColorAttachmentDesc    maskColorDesc;
            maskColorDesc._resource =   maskColor;
            maskColorDesc._load     =   RDG_LOAD_CLEAR;
            maskColorDesc._clear    =   float4(0.0f,0.0f,0.0f,0.0f);
            _graph.color(maskPass,maskColorDesc);

            FERDGDepthAttachmentDesc    maskDepthDesc;
            maskDepthDesc._resource =   maskDepth;
            maskDepthDesc._load     =   RDG_LOAD_CLEAR;
            _graph.depth(maskPass,maskDepthDesc);
            _graph.setRect(maskPass,rect);
            _layers.push_back({maskPass,0,[this](CMDPtr c,const FECmdBuffer::RenderInfo&)
            {
                if (_scene != nullptr)
                    _scene->_selectionOutline.recordMask(c);
            }});

            /// 合成趟:采样遮罩,把描边色写回主颜色目标(LOAD 保留场景内容)
            const   FERDGPassId compPass    =   _graph.addPass("SelectionComposite",RDG_PASS_GRAPHIC);
            FERDGColorAttachmentDesc    compColorDesc;
            compColorDesc._resource =   color;
            compColorDesc._load     =   RDG_LOAD_LOAD;
            _graph.color(compPass,compColorDesc);
            if (depth.isValid())
            {
                FERDGDepthAttachmentDesc    compDepthDesc;
                compDepthDesc._resource =   depth;
                compDepthDesc._load     =   RDG_LOAD_LOAD;
                _graph.depth(compPass,compDepthDesc);
            }
            _graph.setRect(compPass,rect);
            _layers.push_back({compPass,0,[this](CMDPtr c,const FECmdBuffer::RenderInfo& info)
            {
                if (_scene != nullptr)
                    _scene->_selectionOutline.recordComposite(c,info);
            }});
        };

        /// 主视图:pass 顺序、层掩码、清屏/解析策略由 Viewer 的渲染配方决定
        Viewer  mainViewer  =   scene.viewerMgr().activeViewer();
        if (mainViewer != nullptr && mainViewer->hasPasses())
        {
            FEViewer*   viewerPtr   =   mainViewer.get();
            for (const auto& desc : mainViewer->passes())
            {
                const   FERDGPassId pass    =   _graph.addPass(desc._name.c_str(),RDG_PASS_GRAPHIC);
                if (!pass.isValid())
                    return;

                FERDGColorAttachmentDesc    colorDesc;
                colorDesc._resource =   color;
                colorDesc._resolve  =   desc._resolve ? resolve : FERDGResourceId();
                colorDesc._load     =   desc._clearColor ? RDG_LOAD_CLEAR : RDG_LOAD_LOAD;
                colorDesc._store    =   RDG_STORE_STORE;
                colorDesc._clear    =   targets._clearColor;
                _graph.color(pass,colorDesc);

                if (depth.isValid())
                {
                    FERDGDepthAttachmentDesc    depthDesc;
                    depthDesc._resource =   depth;
                    depthDesc._load     =   desc._clearDepth ? RDG_LOAD_CLEAR : RDG_LOAD_LOAD;
                    depthDesc._store    =   RDG_STORE_DONT_CARE;
                    _graph.depth(pass,depthDesc);
                }

                RectU32 rect;
                rect.set(0,0,targets._width,targets._height);
                _graph.setRect(pass,rect);

                const   uint32  usages  =   desc._usages;
                _layers.push_back({pass,usages,[this,viewerPtr,usages](CMDPtr c,const FECmdBuffer::RenderInfo&)
                {
                    FEFramInfo  info    =   {ViewerUsages(usages), c};
                    viewerPtr->onMessage(MsgRender(info));
                    /// 主查看器之外的查看器(GIS/小地图等)共享同一趟的附件与命令缓冲,
                    /// 各自按本趟 usage 决定是否绘制
                    if (_scene != nullptr)
                    {
                        for (auto viewer : _scene->viewerMgr().objects())
                        {
                            if (viewer.get() != viewerPtr)
                                viewer->onMessage(MsgRender(info));
                        }
                    }
                }});

                /// 选中描边固定插在 Scene 与 UI 之间
                if (desc._name == "Scene")
                    addSelectionPasses();
            }
            return;
        }

        /// 兼容路径:Viewer 未配置配方时,按旧的固定四层广播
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

        if (!addLayer("Background", ViewerUsage::USAGE_Background,true,false))
            return;
        if (!addLayer("Scene",      ViewerUsage::USAGE_Scene,false,false))
            return;
        addSelectionPasses();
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

        return  _graph.execute(*cmd,[this,cmd](FERDGPassId pass,const FECmdBuffer::RenderInfo& info)
        {
            for (size_t i = 0; i < _layers.size(); ++i)
            {
                if (_layers[i]._pass != pass)
                    continue;
                if (_layers[i]._body)
                    _layers[i]._body(cmd,info);
                else
                    broadcastLayer(cmd,_layers[i]._usages);
                break;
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
