/// <summary>
/// FEViewerUi 实现:ImGui 上下文与 Overlay 工厂挂接、只读模型树窗口、消息转发。
/// </summary>

#include    "FEViewerUi.hpp"

#include    "../../../inc/FEApp.hpp"
#include    "../../../inc/graphic/FEScene.h"
#include    "../FESceneEditor/FEIconGlyphs.hpp"
#include    "../FESceneEditor/FEUiMetrics.hpp"
#include    "../FESceneEditor/FEUiStrings.hpp"

#include    <algorithm>
#include    <imgui.h>
#include    <iostream>

namespace   FE
{
    /// Windows 虚拟键码(与引擎 MSG_KEYDOWN 的 _key 一致)
    enum    :int
    {
        kViewerVkTab        =   0x09,
        kViewerVkLeft       =   0x25,
        kViewerVkUp         =   0x26,
        kViewerVkRight      =   0x27,
        kViewerVkDown       =   0x28,
        kViewerVkBack       =   0x08,
        kViewerVkSpace      =   0x20,
        kViewerVkEnter      =   0x0D,
        kViewerVkEscape     =   0x1B,
        kViewerVkA          =   0x41,
        kViewerVkC          =   0x43,
        kViewerVkV          =   0x56,
        kViewerVkX          =   0x58,
        kViewerVkY          =   0x59,
        kViewerVkZ          =   0x5A,
        kViewerVkControl    =   0x11,
        kViewerVkLControl   =   0xA2,
        kViewerVkRControl   =   0xA3,
        kViewerVkShift      =   0x10,
        kViewerVkLShift     =   0xA0,
        kViewerVkRShift     =   0xA1,
        kViewerVkAlt        =   0x12,
        kViewerVkLAlt       =   0xA4,
        kViewerVkRAlt       =   0xA5,
    };

    FEViewerImGuiFactory::FEViewerImGuiFactory(FEContext& ctx,FEImGuiBackend* backend)
        :FEFactoryRender(ctx)
        ,_backend(backend)
    {
        /// <summary>
        /// Overlay 层最后绘制,保证模型树不被场景几何覆盖
        /// </summary>
        _usages =   ViewerUsage::USAGE_Overlay;
        priority(FEFactory::PT_Render).setPriority(EP_Last).setOrder(int16_t(32767));
        priority(FEFactory::PT_Update).setPriority(EP_Last).setOrder(int16_t(32767));
        setResident(true);
    }

    void    FEViewerImGuiFactory::update(CMDPtr cmd)
    {
        UNUSED(cmd);
        if (_backend == nullptr)
            return;
        ImGuiIO&    io  =   ImGui::GetIO();
        io.DisplaySize  =   ImVec2(float(_ctx.windowsWidth()),float(_ctx.windowsHeight()));
        io.DeltaTime    =   float(_ctx.deltaTime());
        ImGui::NewFrame();
        if (_buildUI)
            _buildUI();
        ImGui::Render();
        extractDrawData();
    }

    void    FEViewerImGuiFactory::render(CMDPtr cmd,const FERenderPassInfo& pass)
    {
        if (_backend == nullptr || cmd == nullptr)
            return;
        /// <summary>
        /// 非最终画面趟(OIT 收集/折射预趟)不叠 UI
        /// </summary>
        if (!pass._drawUi)
            return;
        _backend->render(_drawData,cmd.get());
    }

    void    FEViewerImGuiFactory::extractDrawData()
    {
        ImDrawData* dd  =   ImGui::GetDrawData();
        _cmds.clear();
        _vtx.clear();
        _idx.clear();
        if (dd == nullptr || dd->CmdListsCount == 0)
        {
            _drawData   =   FEImGuiDrawData();
            return;
        }

        _vtx.reserve(size_t(dd->TotalVtxCount) * 20);
        _idx.reserve(size_t(dd->TotalIdxCount) * sizeof(ImDrawIdx));
        _cmds.reserve(size_t(dd->CmdListsCount) * 4);

        uint32  vtxBase =   0;
        uint32  idxBase =   0;
        for (int n = 0; n < dd->CmdListsCount; ++n)
        {
            const ImDrawList*   list    =   dd->CmdLists[n];
            /// <summary>
            /// ImGui 1.65:同一 list 内各命令按 ElemCount 顺序消费索引,自行累加偏移
            /// </summary>
            uint32  runningIdx  =   0;
            for (int c = 0; c < list->CmdBuffer.Size; ++c)
            {
                const ImDrawCmd&    pcmd    =   list->CmdBuffer[c];
                if (pcmd.ElemCount == 0)
                    continue;
                FEImGuiDrawCmd  out;
                out._indexCount  =   pcmd.ElemCount;
                out._indexOffset =   idxBase + runningIdx;
                out._vertexOffset=   int32(vtxBase);
                out._clipX       =   pcmd.ClipRect.x;
                out._clipY       =   pcmd.ClipRect.y;
                out._clipW       =   pcmd.ClipRect.z;
                out._clipH       =   pcmd.ClipRect.w;
                _cmds.push_back(out);
                runningIdx  +=  pcmd.ElemCount;
            }
            const char* vData   =   (const char*)list->VtxBuffer.Data;
            _vtx.insert(_vtx.end(),vData,vData + size_t(list->VtxBuffer.Size) * 20);
            const char* iData   =   (const char*)list->IdxBuffer.Data;
            _idx.insert(_idx.end(),iData,iData + size_t(list->IdxBuffer.Size) * sizeof(ImDrawIdx));
            vtxBase +=  uint32(list->VtxBuffer.Size);
            idxBase +=  uint32(list->IdxBuffer.Size);
        }

        _drawData._vertexData   =   _vtx.empty()  ? nullptr : _vtx.data();
        _drawData._vertexCount  =   uint32(_vtx.size() / 20);
        _drawData._indexData    =   _idx.empty()  ? nullptr : _idx.data();
        _drawData._indexCount   =   uint32(_idx.size() / sizeof(ImDrawIdx));
        _drawData._cmds         =   _cmds.empty() ? nullptr : _cmds.data();
        _drawData._cmdCount     =   uint32(_cmds.size());
        _drawData._displayPosX  =   dd->DisplayPos.x;
        _drawData._displayPosY  =   dd->DisplayPos.y;
        _drawData._displaySizeX =   dd->DisplaySize.x;
        _drawData._displaySizeY =   dd->DisplaySize.y;
        _drawData._scaleX       =   1.0f;
        _drawData._scaleY       =   1.0f;
    }

    void    FEViewerUi::setupKeyMap(ImGuiIO& io)
    {
        io.KeyMap[ImGuiKey_Tab]         =   kViewerVkTab;
        io.KeyMap[ImGuiKey_LeftArrow]   =   kViewerVkLeft;
        io.KeyMap[ImGuiKey_RightArrow]  =   kViewerVkRight;
        io.KeyMap[ImGuiKey_UpArrow]     =   kViewerVkUp;
        io.KeyMap[ImGuiKey_DownArrow]   =   kViewerVkDown;
        io.KeyMap[ImGuiKey_Backspace]   =   kViewerVkBack;
        io.KeyMap[ImGuiKey_Space]       =   kViewerVkSpace;
        io.KeyMap[ImGuiKey_Enter]       =   kViewerVkEnter;
        io.KeyMap[ImGuiKey_Escape]      =   kViewerVkEscape;
        io.KeyMap[ImGuiKey_A]           =   kViewerVkA;
        io.KeyMap[ImGuiKey_C]           =   kViewerVkC;
        io.KeyMap[ImGuiKey_V]           =   kViewerVkV;
        io.KeyMap[ImGuiKey_X]           =   kViewerVkX;
        io.KeyMap[ImGuiKey_Y]           =   kViewerVkY;
        io.KeyMap[ImGuiKey_Z]           =   kViewerVkZ;
    }

    bool    FEViewerUi::attach(FEContext& ctx,FEScene* scene)
    {
        detach();
        if (scene == nullptr)
            return  false;
        /// <summary>
        /// 设备不支持 ImGui 后端时直接放弃,不影响模型浏览
        /// </summary>
        FEImGuiBackend* backend =   scene->device()->createImGuiBackend();
        if (backend == nullptr || !backend->init(scene->swapchainColorFormat(),scene->sampleCount()))
        {
            std::cerr << "create ImGui backend failed, model tree disabled\n";
            if (backend != nullptr)
            {
                backend->destroy();
                delete  backend;
            }
            return  false;
        }
        _backend    =   backend;
        ImGui::CreateContext();
        _hasContext =   true;
        ImGui::StyleColorsDark();
        ImGuiIO&    io  =   ImGui::GetIO();
        io.IniFilename  =   nullptr;
        setupKeyMap(io);
        if (FEWindow* window = ctx.window())
        {
            if (FEApp* app = window->as<FEApp>())
                io.ImeWindowHandle  =   app->cInfo()._window;
        }

        /// <summary>
        /// 默认字体支持中文搜索栏,缺失时回退 ImGui 内置字体;
        /// 图标字体只加载模型树用到的码位
        /// </summary>
        ImFont* cnFont  =   io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\simsun.ttc",16.0f,
                                                         nullptr,io.Fonts->GetGlyphRangesChineseFull());
        if (cnFont != nullptr)
            io.FontDefault  =   cnFont;
        {
            static  const   ImWchar kIconRanges[]   =
            {
                0xF031,0xF031,  0xF1B2,0xF1B2,  0xF52C,0xF52C,  0
            };
            ImFontConfig    iconCfg =   {};
            iconCfg.PixelSnapH      =   true;
            const   String  iconPath=   ctx.resourcePath() + "/data/fonts/fa-solid-900.ttf";
            _iconFont   =   io.Fonts->AddFontFromFileTTF(iconPath.c_str(),16.0f,&iconCfg,kIconRanges);
        }
        unsigned char*  pixels  =   nullptr;
        int             texW    =   0;
        int             texH    =   0;
        io.Fonts->GetTexDataAsRGBA32(&pixels,&texW,&texH);
        FEImGuiFontData font;
        font._pixels    =   pixels;
        font._width     =   uint32(texW);
        font._height    =   uint32(texH);
        _backend->uploadFont(font);
        io.Fonts->TexID =   (void*)1;

        _ctx        =   &ctx;
        _scene      =   scene;
        _guiDrag[0] =   _guiDrag[1] = _guiDrag[2] = false;
        _modelTree.setReadOnly(true);
        _modelTree.onLocate =   nullptr;
        _factory    =   new FEViewerImGuiFactory(ctx,_backend);
        _factory->_buildUI  =   [this]() {   this->draw();   };
        scene->factoryMgr().addObject(_factory);
        _attached   =   true;
        return  true;
    }

    void    FEViewerUi::detach()
    {
        _modelTree.onLocate =   nullptr;
        _onTreeSelection    =   nullptr;
        _modelTree.unbind();
        _modelTree.setScene(nullptr);
        if (_factory != nullptr)
        {
            _factory->_buildUI  =   nullptr;
            _factory->invalidateBackend();
        }
        _factory    =   nullptr;
        _scene      =   nullptr;
        _ctx        =   nullptr;
        _iconFont   =   nullptr;
        if (_backend != nullptr)
        {
            _backend->destroy();
            delete  _backend;
            _backend    =   nullptr;
        }
        if (_hasContext)
        {
            ImGui::DestroyContext();
            _hasContext =   false;
        }
        _attached   =   false;
    }

    void    FEViewerUi::draw()
    {
        if (_ctx == nullptr || _scene == nullptr)
            return;
        if (_dockVisible)
            drawModelTreeDock();
        else
            drawDockHandle();
        if (_onTreeSelection)
        {
            Object  selected =   _modelTree.selected();
            Node    node     =   selected ? const_cast<FEObject*>(selected.get())->cast<FENode>() : Node();
            _onTreeSelection(node);
        }
    }

    void    FEViewerUi::drawModelTreeDock()
    {
        /// <summary>
        /// 左侧停靠面板:贴边、垂直占满视口高度,标题栏右端「«」收起,
        /// 右边缘可拖拽调整宽度,鼠标移入边界时高亮
        /// </summary>
        /// <summary>
        /// 统一以 ImGui 的 DisplaySize 为准,与后端实际显示坐标一致
        /// </summary>
        const   float   winH    =   std::max(160.0f,ImGui::GetIO().DisplaySize.y);
        const   float   resizeW =   4.0f;
        const   float   hitW    =   8.0f;
        const   float   headerH =   ImGui::GetFrameHeight() + 8.0f;
        const   ImGuiWindowFlags    flags   =   ImGuiWindowFlags_NoTitleBar
                                            |   ImGuiWindowFlags_NoMove
                                            |   ImGuiWindowFlags_NoResize
                                            |   ImGuiWindowFlags_NoCollapse
                                            |   ImGuiWindowFlags_NoSavedSettings;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0.0f,0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,0.0f);
        ImGui::SetNextWindowPos(ImVec2(0.0f,0.0f),ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(_dockWidth,winH),ImGuiCond_Always);
        if (ImGui::Begin("##model_tree_dock",nullptr,flags))
        {
            const   float   btnH    =   ImGui::GetFrameHeight();
            const   ImVec2  winPos  =   ImGui::GetWindowPos();
            ImGui::SetCursorPos(ImVec2(8.0f,(headerH - btnH) * 0.5f));
            ImGui::Text("模型树");

            ImGui::SetCursorPos(ImVec2(_dockWidth - resizeW - btnH - 8.0f,(headerH - btnH) * 0.5f));
            if (ImGui::Button("«##hide_model_tree",ImVec2(btnH,btnH)))
                setDockVisible(false);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("隐藏模型树 (M)");

            ImGui::GetWindowDrawList()->AddLine(
                ImVec2(winPos.x,winPos.y + headerH),
                ImVec2(winPos.x + _dockWidth - resizeW,winPos.y + headerH),
                IM_COL32(255,255,255,28),1.0f);

            ImGui::SetCursorPos(ImVec2(8.0f,headerH + 2.0f));
            ImGui::BeginChild("##model_tree_body",
                              ImVec2(_dockWidth - resizeW - 16.0f,
                                     std::max(1.0f,winH - headerH - 4.0f)),
                              false);
            _modelTree.draw(&_scene->nodeTree(),_iconFont);
            ImGui::EndChild();

            ImGui::SetCursorPos(ImVec2(_dockWidth - hitW,headerH));
            ImGui::InvisibleButton("##dock_resize",ImVec2(hitW,std::max(1.0f,winH - headerH)));
            const   bool    edgeHot =   ImGui::IsItemHovered() || ImGui::IsItemActive();
            if (edgeHot)
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            ImDrawList* dl  =   ImGui::GetWindowDrawList();
            if (edgeHot)
            {
                /// <summary>
                /// 命中带淡蓝底 + 边缘亮蓝竖线,提示当前可拖拽改宽
                /// </summary>
                dl->AddRectFilled(
                    ImVec2(winPos.x + _dockWidth - hitW,winPos.y),
                    ImVec2(winPos.x + _dockWidth,winPos.y + winH),
                    IM_COL32(88,166,255,32));
                dl->AddRectFilled(
                    ImVec2(winPos.x + _dockWidth - resizeW,winPos.y),
                    ImVec2(winPos.x + _dockWidth,winPos.y + winH),
                    IM_COL32(88,166,255,235));
            }
            else
            {
                dl->AddLine(
                    ImVec2(winPos.x + _dockWidth - 1.0f,winPos.y),
                    ImVec2(winPos.x + _dockWidth - 1.0f,winPos.y + winH),
                    IM_COL32(255,255,255,28),1.0f);
            }
            if (ImGui::IsItemActive())
            {
                _dockWidth  +=  ImGui::GetIO().MouseDelta.x;
                _dockWidth  =   std::max(180.0f,(std::min)(520.0f,_dockWidth));
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    void    FEViewerUi::drawDockHandle()
    {
        /// <summary>
        /// 隐藏后仅保留左上角标题栏,» 按钮与展开态收起按钮同位;也可按 M 展开
        /// </summary>
        const   float   headerH =   ImGui::GetFrameHeight() + 8.0f;
        const   float   btnH    =   ImGui::GetFrameHeight();
        const   float   handleW =   96.0f;
        const   ImGuiWindowFlags    flags   =   ImGuiWindowFlags_NoTitleBar
                                            |   ImGuiWindowFlags_NoMove
                                            |   ImGuiWindowFlags_NoResize
                                            |   ImGuiWindowFlags_NoCollapse
                                            |   ImGuiWindowFlags_NoSavedSettings;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0.0f,0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,0.0f);
        ImGui::SetNextWindowPos(ImVec2(0.0f,0.0f),ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(handleW,headerH),ImGuiCond_Always);
        if (ImGui::Begin("##model_tree_handle",nullptr,flags))
        {
            ImGui::SetCursorPos(ImVec2(0.0f,(headerH - btnH) * 0.5f));
            if (ImGui::Button("»##show_model_tree",ImVec2(btnH,btnH)))
                setDockVisible(true);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("显示模型树 (M)");

            ImGui::SetCursorPos(ImVec2(btnH + 6.0f,(headerH - btnH) * 0.5f));
            ImGui::Text("模型树");
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    bool    FEViewerUi::onMessage(const FEMessage& msg)
    {
        if (!_attached || !_hasContext)
            return  false;
        ImGuiIO&        io      =   ImGui::GetIO();
        const   auto    msgId   =   msg.msgId();
        const   bool    captured=   io.WantCaptureMouse;
        bool            block   =   false;
        switch (msgId)
        {
        case MSG_MOUSE_MOVE:
            {
                const auto& m   =   static_cast<const MsgMouseMove&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
            }
            break;
        case MSG_LBUTTON_DOWN:
            {
                const auto& m   =   static_cast<const MsgLButtonDown&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[0] =   true;
                _guiDrag[0]     =   captured;
            }
            break;
        case MSG_LBUTTON_UP:
            {
                const auto& m   =   static_cast<const MsgLButtonUp&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[0] =   false;
            }
            break;
        case MSG_RBUTTON_DOWN:
            {
                const auto& m   =   static_cast<const MsgRButtonDown&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[1] =   true;
                _guiDrag[1]     =   captured;
            }
            break;
        case MSG_RBUTTON_UP:
            {
                const auto& m   =   static_cast<const MsgRButtonUp&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[1] =   false;
            }
            break;
        case MSG_MBUTTON_DOWN:
            {
                const auto& m   =   static_cast<const MsgMButtonDown&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[2] =   true;
                _guiDrag[2]     =   captured;
            }
            break;
        case MSG_MBUTTON_UP:
            {
                const auto& m   =   static_cast<const MsgMButtonUp&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[2] =   false;
            }
            break;
        case MSG_MOUSE_WHEEL:
            {
                /// <summary>
                /// 滚轮消息坐标是屏幕坐标,沿用最近一次 MOUSE_MOVE 的客户区位置
                /// </summary>
                const auto& w   =   static_cast<const MsgMouseWheel&>(msg)._info;
                io.MouseWheel   =   float(w._zDelta) / 120.0f;
            }
            break;
        case MSG_KEYDOWN:
            {
                const auto& k   =   static_cast<const MsgKeyDown&>(msg)._info;
                if (k._key >= 0 && k._key < 512)
                    io.KeysDown[k._key] =   true;
                io.KeyCtrl  =   io.KeysDown[kViewerVkControl]  || io.KeysDown[kViewerVkLControl] || io.KeysDown[kViewerVkRControl];
                io.KeyShift =   io.KeysDown[kViewerVkShift]    || io.KeysDown[kViewerVkLShift]   || io.KeysDown[kViewerVkRShift];
                io.KeyAlt   =   io.KeysDown[kViewerVkAlt]      || io.KeysDown[kViewerVkLAlt]     || io.KeysDown[kViewerVkRAlt];
                block       =   io.WantCaptureKeyboard;
            }
            break;
        case MSG_KEYUP:
            {
                const auto& k   =   static_cast<const MsgKeyUp&>(msg)._info;
                if (k._key >= 0 && k._key < 512)
                    io.KeysDown[k._key] =   false;
                io.KeyCtrl  =   io.KeysDown[kViewerVkControl]  || io.KeysDown[kViewerVkLControl] || io.KeysDown[kViewerVkRControl];
                io.KeyShift =   io.KeysDown[kViewerVkShift]    || io.KeysDown[kViewerVkLShift]   || io.KeysDown[kViewerVkRShift];
                io.KeyAlt   =   io.KeysDown[kViewerVkAlt]      || io.KeysDown[kViewerVkLAlt]     || io.KeysDown[kViewerVkRAlt];
                block       =   io.WantCaptureKeyboard;
            }
            break;
        case MSG_CHAR:
            {
                const auto& c   =   static_cast<const MsgChar&>(msg)._info;
                if (c._char >= 32)
                    io.AddInputCharacter(ImWchar(c._char));
                block   =   io.WantCaptureKeyboard;
            }
            break;
        default:
            break;
        }
        /// <summary>
        /// 在 GUI 上按下的拖拽整段归 GUI,避免场景同时旋转相机或按键卡死
        /// </summary>
        switch (msgId)
        {
        case MSG_LBUTTON_DOWN:
            block   =   _guiDrag[0];
            break;
        case MSG_LBUTTON_UP:
            block   =   _guiDrag[0];
            _guiDrag[0] =   false;
            break;
        case MSG_RBUTTON_DOWN:
            block   =   _guiDrag[1];
            break;
        case MSG_RBUTTON_UP:
            block   =   _guiDrag[1];
            _guiDrag[1] =   false;
            break;
        case MSG_MBUTTON_DOWN:
            block   =   _guiDrag[2];
            break;
        case MSG_MBUTTON_UP:
            block   =   _guiDrag[2];
            _guiDrag[2] =   false;
            break;
        case MSG_MOUSE_MOVE:
        case MSG_MOUSE_WHEEL:
            block   =   captured || _guiDrag[0] || _guiDrag[1] || _guiDrag[2];
            break;
        default:
            break;
        }
        return  block;
    }
}
