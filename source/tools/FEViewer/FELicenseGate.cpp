#include "FELicenseGate.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <imgui.h>

#include <licensecc/licensecc.h>

#include "../../../inc/FEContext.hpp"
#include "../../../inc/FEMessage.hpp"
#include "../../../inc/graphic/FEDevice.h"
#include "../../../inc/graphic/FEScene.h"

namespace FE
{
namespace
{
    constexpr float kCardWidth    = 560.0f;
    constexpr float kCardHeight   = 320.0f;
    constexpr float kFontSize     = 20.0f;

    void syncModifierKeys(ImGuiIO& io)
    {
        io.KeyCtrl  =   (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        io.KeyShift =   (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        io.KeyAlt   =   (GetKeyState(VK_MENU) & 0x8000) != 0;
    }

    const char* invalidReason(const license::Status& status)
    {
        switch (status.event)
        {
            case PRODUCT_EXPIRED:       return "授权已过期";
            case IDENTIFIERS_MISMATCH:  return "授权与当前设备不匹配";
            case LICENSE_CORRUPTED:     return "授权文件无效（签名校验失败）";
            case LICENSE_FILE_NOT_FOUND:return "未检测到授权";
            default:                    return "未检测到有效授权";
        }
    }

    std::wstring webViewDataDir()
    {
        wchar_t override[1024] = {};
        const DWORD overrideLength = GetEnvironmentVariableW(L"MINISOFTRENDER_WEBVIEW2_DATA",override,1024);
        if (overrideLength > 0 && overrideLength < 1024)
            return std::wstring(override,overrideLength);

        wchar_t base[1024] = {};
        const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA",base,1024);
        const std::wstring root = (length > 0 && length < 1024) ? std::wstring(base,length) : std::wstring(L".");
        return root + L"\\miniSoftRender\\WebView2";
    }

    /// <summary>把动态文本转义后拼进对话框 HTML，避免设备标识/错误信息破坏结构。</summary>
    std::string htmlEscape(const std::string& text)
    {
        std::string out;
        out.reserve(text.size() + 16);
        for (const char c : text)
        {
            switch (c)
            {
                case '&':   out += "&amp;";     break;
                case '<':   out += "&lt;";      break;
                case '>':   out += "&gt;";      break;
                case '"':   out += "&quot;";    break;
                case '\'':  out += "&#39;";     break;
                default:    out += c;           break;
            }
        }
        return out;
    }

    bool isInputMessage(int messageId)
    {
        switch (messageId)
        {
            case MSG_MOUSE_MOVE:
            case MSG_LBUTTON_DOWN:
            case MSG_LBUTTON_UP:
            case MSG_RBUTTON_DOWN:
            case MSG_RBUTTON_UP:
            case MSG_MBUTTON_DOWN:
            case MSG_MBUTTON_UP:
            case MSG_MOUSE_WHEEL:
            case MSG_KEYDOWN:
            case MSG_KEYUP:
            case MSG_CHAR:
                return  true;
            default:
                return  false;
        }
    }
}   // namespace

    FEViewerImGuiFactory::FEViewerImGuiFactory(FEContext& ctx,FEImGuiBackend* backend)
        :FEFactoryRender(ctx)
        ,_backend(backend)
    {
        _usages =   ViewerUsage::USAGE_Overlay;
        priority(FEFactory::PT_Render).setPriority(EP_Last).setOrder(int16_t(32767));
        priority(FEFactory::PT_Update).setPriority(EP_Last).setOrder(int16_t(32767));
        setResident(true);
    }

    void    FEViewerImGuiFactory::update(CMDPtr cmd)
    {
        (void)cmd;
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
        if (_backend == nullptr || cmd == nullptr || !pass._drawUi)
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
            uint32  runningIdx  =   0;
            for (int c = 0; c < list->CmdBuffer.Size; ++c)
            {
                const ImDrawCmd&    pcmd    =   list->CmdBuffer[c];
                if (pcmd.ElemCount == 0)
                    continue;
                FEImGuiDrawCmd  out;
                out._indexCount   =   pcmd.ElemCount;
                out._indexOffset  =   idxBase + runningIdx;
                out._vertexOffset =   int32(vtxBase);
                out._clipX        =   pcmd.ClipRect.x;
                out._clipY        =   pcmd.ClipRect.y;
                out._clipW        =   pcmd.ClipRect.z;
                out._clipH        =   pcmd.ClipRect.w;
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

    FELicenseGate::~FELicenseGate()
    {
        detach();
    }

    bool    FELicenseGate::attach(FEContext& ctx,FEScene* scene,void* nativeWindow)
    {
        detach();
#if defined(FEVIEWER_DISABLE_LICENSE)
        /// 临时关闭授权校验:不创建 ImGui/WebView,直接视为已授权
        (void)ctx;
        (void)scene;
        (void)nativeWindow;
        _licensed   =   true;
        _visible    =   false;
        _state      =   3;
        std::printf("license: 验证已临时禁用（FEVIEWER_DISABLE_LICENSE）\n");
        std::fflush(stdout);
        return  true;
#else
        if (scene == nullptr || scene->device() == nullptr)
            return  false;

        _ctx            =   &ctx;
        _scene          =   scene;
        _nativeWindow   =   nativeWindow;
        _webviewTried   =   false;
        _pageMode       =   0;
        _dialogKey.clear();
        _urlReady       =   false;
        _urlHandled     =   false;
        _licensePath    =   license::defaultLicensePath();
        _server         =   license::loadServerUrl();
        license::identify(_hwId);

        ImGui::CreateContext();
        _hasContext =   true;
        ImGui::StyleColorsDark();
        ImGuiIO&    io  =   ImGui::GetIO();
        io.IniFilename  =   nullptr;

        /// 宋体支持中文；加载失败时退回 ImGui 内置字体（英文可读）
        ImFont* cnFont  =   io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\simsun.ttc",kFontSize,nullptr,
                                                          io.Fonts->GetGlyphRangesChineseFull());
        if (cnFont != nullptr)
            io.FontDefault  =   cnFont;

        _backend    =   scene->device()->createImGuiBackend();
        if (_backend == nullptr || !_backend->init(scene->swapchainColorFormat(),scene->sampleCount()))
        {
            std::fprintf(stderr,"license gate: ImGui backend unavailable\n");
            detach();
            return  false;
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

        _factory    =   new FEViewerImGuiFactory(ctx,_backend);
        _factory->_buildUI  =   [this]()
        {
            pumpWebView();
            drawOverlay();
        };
        scene->factoryMgr().addObject(_factory);

        _status =   license::check(_licensePath);
        if (_status.valid)
        {
            _licensed   =   true;
            _visible    =   false;
            _state      =   3;
            std::printf("license: %s，到期日 %s，模块 %s\n",_status.eventText.c_str(),_status.expiry.c_str(),
                        _status.modules.empty() ? "（无）" : _status.modules.c_str());
            std::fflush(stdout);
        }
        else
        {
            _licensed   =   false;
            _visible    =   true;
            _state      =   0;
            setMessage(_status.eventText);
            /// 立即创建 WebView2：就绪后由 pumpWebView 用它显示本地授权对话框
            ensureWebView();
            std::printf("license: %s（%s），显示授权对话框，窗口 %ux%u\n",_status.eventText.c_str(),
                        _status.expiry.c_str(),ctx.windowsWidth(),ctx.windowsHeight());
            std::fflush(stdout);
        }

        _attached   =   true;
        return  true;
#endif
    }

    void    FELicenseGate::detach()
    {
        _cancel =   true;
        if (_worker.joinable())
            _worker.join();

        _webview.shutdown();
        _webviewTried   =   false;
        _pageMode       =   0;
        _dialogKey.clear();

        if (_factory != nullptr)
        {
            _factory->_buildUI  =   nullptr;
            _factory->invalidateBackend();
            _factory    =   nullptr;
        }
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

    bool    FELicenseGate::onMessage(const FEMessage& msg)
    {
        if (!_attached)
            return  false;

        // 网页接管时，鼠标/键盘消息由 WebView2 子窗口处理，场景不再响应
        if (_pageMode != 0)
            return  isInputMessage(msg.msgId());
        if (!_visible.load())
            return  false;

        feedImGui(msg);
        return  isInputMessage(msg.msgId());
    }

    void    FELicenseGate::feedImGui(const FEMessage& msg)
    {
        ImGuiIO&    io  =   ImGui::GetIO();
        switch (msg.msgId())
        {
            case MSG_MOUSE_MOVE:
            {
                const auto& m   =   static_cast<const MsgMouseMove&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                break;
            }
            case MSG_LBUTTON_DOWN:
            {
                const auto& m   =   static_cast<const MsgLButtonDown&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[0] =   true;
                break;
            }
            case MSG_LBUTTON_UP:
            {
                const auto& m   =   static_cast<const MsgLButtonUp&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[0] =   false;
                break;
            }
            case MSG_RBUTTON_DOWN:
            {
                const auto& m   =   static_cast<const MsgRButtonDown&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[1] =   true;
                break;
            }
            case MSG_RBUTTON_UP:
            {
                const auto& m   =   static_cast<const MsgRButtonUp&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[1] =   false;
                break;
            }
            case MSG_MBUTTON_DOWN:
            {
                const auto& m   =   static_cast<const MsgMButtonDown&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[2] =   true;
                break;
            }
            case MSG_MBUTTON_UP:
            {
                const auto& m   =   static_cast<const MsgMButtonUp&>(msg)._info;
                io.MousePos     =   ImVec2(float(m._mouse.x),float(m._mouse.y));
                io.MouseDown[2] =   false;
                break;
            }
            case MSG_MOUSE_WHEEL:
            {
                const auto& w   =   static_cast<const MsgMouseWheel&>(msg)._info;
                io.MouseWheel   =   float(w._zDelta) / 120.0f;
                break;
            }
            case MSG_KEYDOWN:
            {
                const auto& k   =   static_cast<const MsgKeyDown&>(msg)._info;
                if (k._key < 512)
                    io.KeysDown[k._key]  =   true;
                syncModifierKeys(io);
                break;
            }
            case MSG_KEYUP:
            {
                const auto& k   =   static_cast<const MsgKeyUp&>(msg)._info;
                if (k._key < 512)
                    io.KeysDown[k._key]  =   false;
                syncModifierKeys(io);
                break;
            }
            case MSG_CHAR:
            {
                const auto& c   =   static_cast<const MsgChar&>(msg)._info;
                if (c._char >= 32)
                    io.AddInputCharacter(ImWchar(c._char));
                break;
            }
            default:
                break;
        }
    }

    void    FELicenseGate::drawOverlay()
    {
        if (!_visible.load() || !_hasContext)
            return;

        ImGuiIO&    io  =   ImGui::GetIO();
        std::string message;
        std::string url;
        std::string code;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            message =   _message;
            url     =   _url;
            code    =   _code;
        }

        ImGui::SetNextWindowPos(ImVec2(0.0f,0.0f));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::PushStyleColor(ImGuiCol_WindowBg,ImVec4(0.03f,0.04f,0.06f,0.82f));
        const   ImGuiWindowFlags    flags   =   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                                                ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoCollapse |
                                                ImGuiWindowFlags_NoSavedSettings |
                                                ImGuiWindowFlags_NoBringToFrontOnFocus;
        ImGui::Begin("##license_gate",nullptr,flags);
        ImGui::PopStyleColor();

        ImGui::SetCursorPos(ImVec2((io.DisplaySize.x - kCardWidth) * 0.5f,
                                   (io.DisplaySize.y - kCardHeight) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(26.0f,20.0f));
        ImGui::BeginChild("##license_card",ImVec2(kCardWidth,kCardHeight),true,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar();

        ImGui::TextColored(ImVec4(0.98f,0.78f,0.28f,1.0f),"miniSoftRender");
        ImGui::TextColored(ImVec4(0.98f,0.78f,0.28f,1.0f),"%s",invalidReason(_status));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0.0f,4.0f));

        if (!_status.expiry.empty())
            ImGui::Text("到期日：%s",_status.expiry.c_str());
        if (!_status.hwId.empty())
            ImGui::Text("设备标识：%s",_status.hwId.c_str());
        ImGui::Dummy(ImVec2(0.0f,6.0f));

        if (message.empty())
            message =   "需要激活或续费后才能继续使用。";
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + kCardWidth - 60.0f);
        if (_state.load() == 2)
            ImGui::TextColored(ImVec4(0.95f,0.42f,0.38f,1.0f),"%s",message.c_str());
        else
            ImGui::TextWrapped("%s",message.c_str());
        ImGui::PopTextWrapPos();

        if (!code.empty() && _state.load() == 1)
        {
            ImGui::Dummy(ImVec2(0.0f,4.0f));
            ImGui::Text("会话码：%s",code.c_str());
            ImGui::TextWrapped("请在浏览器中完成激活或支付，成功后本窗口会自动关闭。");
        }

        ImGui::Dummy(ImVec2(0.0f,14.0f));
        if (_state.load() == 1)
        {
            if (!url.empty() && ImGui::Button("重新打开网页",ImVec2(180.0f,34.0f)))
                license::openUrl(url);
            ImGui::SameLine();
            if (ImGui::Button("刷新授权",ImVec2(140.0f,34.0f)))
                refreshLocal();
        }
        else
        {
            if (ImGui::Button("去激活 / 续费",ImVec2(180.0f,34.0f)))
                beginFlow();
            ImGui::SameLine();
            if (ImGui::Button("重新检测",ImVec2(140.0f,34.0f)))
                refreshLocal();
            if (_state.load() == 2)
            {
                ImGui::SameLine();
                if (ImGui::Button("重试",ImVec2(100.0f,34.0f)))
                    beginFlow();
            }
        }

        ImGui::EndChild();
        ImGui::End();
    }

    void    FELicenseGate::pumpWebView()
    {
        if (_licensed.load())
        {
            if (_pageMode != 0)
            {
                _webview.setVisible(false);
                _webview.shutdown();
                _webviewTried   =   false;
                _pageMode       =   0;
                _dialogKey.clear();
            }
            _visible    =   false;
            return;
        }

        const bool  usable  =   _webviewTried && _nativeWindow != nullptr && !_webview.failed();
        if (!usable || !_webview.ready())
        {
            /// WebView2 不可用/仍在初始化：保持 ImGui 遮罩；
            /// 会话就绪后仍无法承载网页时回退外部浏览器
            if (_urlReady.load() && !_urlHandled &&
                (!usable || std::chrono::steady_clock::now() - _urlReadyAt > std::chrono::seconds(8)))
            {
                std::string url;
                {
                    std::lock_guard<std::mutex> lock(_mutex);
                    url =   _url;
                }
                if (!url.empty())
                {
                    license::openUrl(url);
                    _urlHandled =   true;
                    setMessage("已打开浏览器，请在页面中完成激活或支付…");
                }
            }
            return;
        }

        RECT    client  =   {};
        GetClientRect(static_cast<HWND>(_nativeWindow),&client);
        _webview.setBounds(0,0,client.right - client.left,client.bottom - client.top);

        if (_state.load() == 1 && _urlReady.load() && !_urlHandled)
        {
            std::string url;
            {
                std::lock_guard<std::mutex> lock(_mutex);
                url =   _url;
            }
            if (!url.empty())
            {
                _webview.navigate(url);
                _pageMode   =   2;
                _dialogKey.clear();
                _urlHandled =   true;
                setMessage("请在授权页面中完成激活或支付…");
            }
        }

        if (_pageMode == 2 && _state.load() == 1)
        {
            _webview.setVisible(true);
            _visible    =   false;
            return;
        }

        /// 未激活 / 等待会话 / 失败：统一由本地 HTML 对话框承载
        showDialog();
    }

    void    FELicenseGate::ensureWebView()
    {
        if (_webviewTried)
            return;
        _webviewTried   =   true;
        if (_nativeWindow == nullptr)
            return;
        _webview.create(_nativeWindow,webViewDataDir());
        _webview.setMessageHandler([this](const std::string& message) { onWebViewMessage(message); });
    }

    void    FELicenseGate::showDialog()
    {
        std::string message;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            message =   _message;
        }
        const int           state   =   _state.load();
        const std::string   key     =   std::to_string(state) + "|" + message + "|" +
                                        _status.eventText + "|" + _status.expiry + "|" + _status.hwId;
        if (_pageMode != 1 || _dialogKey != key)
        {
            _webview.navigateToString(buildDialogHtml());
            _dialogKey  =   key;
            _pageMode   =   1;
        }
        _webview.setVisible(true);
        _visible    =   false;
    }

    void    FELicenseGate::onWebViewMessage(const std::string& message)
    {
        if (!_attached)
            return;
        if (message == "activate")
        {
            if (_state.load() != 1)
                beginFlow();
        }
        else if (message == "recheck")
        {
            refreshLocal();
        }
    }

    std::string FELicenseGate::buildDialogHtml() const
    {
        std::lock_guard<std::mutex> lock(_mutex);
        const int           state   =   _state.load();
        const std::string   code    =   _code;
        std::string         message =   _message;
        if (message.empty())
            message =   "需要激活或续费后才能继续使用。";

        const char* tone    =   "idle";
        if (state == 2)
            tone    =   "error";
        else if (state == 1)
            tone    =   "pending";

        std::string rows;
        if (!_status.expiry.empty())
            rows += "<div><span class=\"label\">到期日：</span>" + htmlEscape(_status.expiry) + "</div>";
        if (!_status.hwId.empty())
            rows += "<div><span class=\"label\">设备标识：</span>" + htmlEscape(_status.hwId) + "</div>";
        if (!code.empty() && state == 1)
            rows += "<div><span class=\"label\">会话码：</span>" + htmlEscape(code) + "</div>";

        std::string actions;
        if (state == 1)
        {
            actions = "<button class=\"ghost\" onclick=\"send('recheck')\">刷新授权</button>";
        }
        else
        {
            actions = std::string("<button class=\"primary\" onclick=\"send('activate')\">") +
                      (state == 2 ? "重试" : "去激活 / 续费") + "</button>" +
                      "<button class=\"ghost\" onclick=\"send('recheck')\">重新检测</button>";
        }

        std::string html;
        html.reserve(4096);
        html +=
            "<!DOCTYPE html><html lang=\"zh-CN\"><head><meta charset=\"utf-8\">"
            "<title>miniSoftRender 授权</title><style>"
            "html,body{height:100%;margin:0;}"
            "body{background:radial-gradient(circle at 50% 0%,#16233a 0%,#0a0f16 70%);color:#e6edf7;"
            "font-family:'Segoe UI','Microsoft YaHei',sans-serif;display:flex;align-items:center;"
            "justify-content:center;}"
            ".card{width:560px;max-width:calc(100% - 72px);background:#101a26;border:1px solid #24344a;"
            "border-radius:14px;padding:32px 36px;box-shadow:0 24px 60px rgba(0,0,0,.55);}"
            ".brand{font-size:13px;letter-spacing:.22em;color:#f7c74c;text-transform:uppercase;}"
            "h1{font-size:26px;margin:14px 0 8px;color:#ffd166;font-weight:600;}"
            ".hint{color:#8fa2ba;font-size:14px;line-height:1.7;}"
            ".rows{margin-top:18px;font-size:14px;color:#c7d3e3;}"
            ".rows div{margin:6px 0;}"
            ".label{color:#7d8ea6;}"
            ".message{margin-top:20px;padding:12px 14px;border-radius:10px;font-size:14px;line-height:1.6;"
            "background:#152030;border:1px solid #24344a;color:#c7d3e3;white-space:pre-wrap;}"
            ".message.error{background:#2a1719;border-color:#5d2a2a;color:#ff9a8d;}"
            ".message.pending{background:#15242e;border-color:#2b4a5d;color:#8fd3ff;}"
            ".actions{margin-top:26px;display:flex;gap:12px;}"
            "button{font:inherit;font-size:15px;padding:11px 22px;border-radius:9px;cursor:pointer;"
            "border:1px solid transparent;transition:background .15s,border-color .15s;}"
            "button.primary{background:#f7c74c;color:#1a1206;font-weight:600;border:none;}"
            "button.primary:hover{background:#ffd76a;}"
            "button.ghost{background:transparent;color:#c7d3e3;border-color:#31455e;}"
            "button.ghost:hover{border-color:#4b688c;}"
            "</style></head><body><div class=\"card\">"
            "<div class=\"brand\">miniSoftRender</div>"
            "<h1>" + htmlEscape(invalidReason(_status)) + "</h1>"
            "<div class=\"hint\">需要激活或续费后才能继续使用。</div>"
            "<div class=\"rows\">" + rows + "</div>"
            "<div class=\"message " + tone + "\">" + htmlEscape(message) + "</div>"
            "<div class=\"actions\">" + actions + "</div>"
            "</div><script>"
            "function send(action){"
            "if(window.chrome&&window.chrome.webview){window.chrome.webview.postMessage(action);}"
            "}"
            "</script></body></html>";
        return html;
    }


    void    FELicenseGate::refreshLocal()
    {
        _status =   license::check(_licensePath);
        if (_status.valid)
        {
            _licensed   =   true;
            _visible    =   false;
            _state      =   3;
            std::printf("license: %s，到期日 %s，模块 %s\n",_status.eventText.c_str(),_status.expiry.c_str(),
                        _status.modules.empty() ? "（无）" : _status.modules.c_str());
            std::fflush(stdout);
        }
        else
        {
            setMessage(_status.eventText);
        }
    }

    void    FELicenseGate::setMessage(const std::string& text)
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _message    =   text;
    }

    void    FELicenseGate::beginFlow()
    {
        if (_hwId.empty())
        {
            setMessage("无法读取本机硬件标识，请联系技术支持。");
            _state  =   2;
            return;
        }
        if (_worker.joinable())
        {
            if (_state.load() == 1)
                return;         // 已在等待
            _worker.join();     // 上一轮已结束
        }

        _cancel =   false;
        _state  =   1;
        _urlReady   =   false;
        _urlHandled =   false;
        ensureWebView();
        setMessage("正在创建授权会话…");
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _url.clear();
            _code.clear();
        }
        _worker =   std::thread([this]() {   workerMain();  });
    }

    void    FELicenseGate::workerMain()
    {
        license::Session    session;
        std::string         error;
        if (!license::startSession(_server,_hwId,license::machineName(),"Windows","activate",session,error))
        {
            std::printf("license startSession failed: %s\n",error.c_str());
            std::fflush(stdout);
            setMessage("创建授权会话失败：" + error);
            _state  =   2;
            return;
        }

        {
            std::lock_guard<std::mutex> lock(_mutex);
            _url    =   session.url;
            _code   =   session.code;
        }
        std::printf("license session: %s\n  %s\n",session.code.c_str(),session.url.c_str());
        std::fflush(stdout);
        _urlReadyAt =   std::chrono::steady_clock::now();
        _urlReady   =   true;
        setMessage("正在打开授权页面…");

        const   auto    deadline    =   std::chrono::steady_clock::now() + std::chrono::minutes(30);
        while (!_cancel.load())
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                setMessage("等待激活超时，请重试。");
                _state  =   2;
                return;
            }

            std::string status;
            std::string licenseText;
            if (!license::waitSession(_server,session.code,5,status,licenseText,error))
            {
                std::printf("license wait failed: %s\n",error.c_str());
                std::fflush(stdout);
                std::this_thread::sleep_for(std::chrono::seconds(1));
                continue;
            }

            if (status == "approved")
            {
                if (licenseText.empty())
                {
                    setMessage("会话已通过，但没有取到 license 内容。");
                    _state  =   2;
                    return;
                }
                std::string installError;
                if (!license::installLicense(_licensePath,licenseText,installError))
                {
                    std::printf("license install failed: %s\n",installError.c_str());
                    std::fflush(stdout);
                    setMessage(installError);
                    _state  =   2;
                    return;
                }

                const   license::Status checked =   license::check(_licensePath);
                if (!checked.valid)
                {
                    std::printf("license verify failed: %s\n",checked.eventText.c_str());
                    std::fflush(stdout);
                    setMessage("license 校验失败：" + checked.eventText);
                    _state  =   2;
                    return;
                }

                _licensed   =   true;
                _state      =   3;
                _visible    =   false;
                std::printf("license: %s，到期日 %s，模块 %s\n",checked.eventText.c_str(),checked.expiry.c_str(),
                            checked.modules.empty() ? "（无）" : checked.modules.c_str());
                std::fflush(stdout);
                return;
            }

            if (status == "expired" || status == "failed")
            {
                setMessage("会话已失效，请重新激活。");
                _state  =   2;
                return;
            }
        }
    }
}
