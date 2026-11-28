#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../../../inc/graphic/FEFactoryRender.hpp"
#include "../../../inc/graphic/FEImGuiBackend.h"
#include "FEWebView.hpp"
#include "license_client.h"

namespace FE
{
    class FEContext;
    class FEScene;
    class FEMessage;

    /// <summary>
    /// 把 ImGui 的一帧画到屏幕上（与 FESceneEditor 的工厂相同做法），
    /// 放到 Overlay 层，保证授权遮罩永远盖在场景之上。
    /// </summary>
    class FEViewerImGuiFactory : public FEFactoryRender
    {
    public:
        FEViewerImGuiFactory(FEContext& ctx, FEImGuiBackend* backend);

        std::function<void()>   _buildUI;
        void    invalidateBackend()     {   _backend    =   nullptr;    }

        virtual void    update(CMDPtr cmd)  override;
        virtual void    render(CMDPtr cmd,const FERenderPassInfo& pass = FERenderPassInfo())  override;

    protected:
        void    extractDrawData();

    private:
        FEImGuiBackend*             _backend    =   nullptr;
        FEImGuiDrawData             _drawData;
        std::vector<char>           _vtx;
        std::vector<char>           _idx;
        std::vector<FEImGuiDrawCmd> _cmds;
    };

    /// <summary>
    /// FEViewer 启动授权门禁：
    ///   - 启动时校验 %ProgramData%\miniSoftRender\license.lic；
    ///   - 无效/过期时显示引擎内 ImGui 遮罩，点击按钮创建服务端会话并打开浏览器；
    ///   - 后台线程长轮询 /api/session/wait，拿到 license 后落盘、复验并自动解除遮罩。
    /// </summary>
    class   FELicenseGate
    {
    public:
        FELicenseGate()     =   default;
        ~FELicenseGate();

        /// <summary>挂接 ImGui 上下文/渲染后端/字体与遮罩工厂，并做一次本地校验。</summary>
        bool    attach(FEContext& ctx,FEScene* scene,void* nativeWindow);
        /// <summary>释放 ImGui 资源并等待后台线程退出；必须在场景(device)销毁前调用。</summary>
        void    detach();
        /// <summary>把窗口消息喂给 ImGui；遮罩显示时返回 true，宿主应跳过场景输入。</summary>
        bool    onMessage(const FEMessage& msg);

        bool    licensed()  const   {   return  _licensed.load();   }

    private:
        void    drawOverlay();
        void    pumpWebView();
        void    ensureWebView();
        void    showDialog();
        void    onWebViewMessage(const std::string& message);
        std::string buildDialogHtml() const;
        void    feedImGui(const FEMessage& msg);
        void    refreshLocal();
        void    beginFlow();
        void    workerMain();
        void    setMessage(const std::string& text);

    private:
        FEContext*                  _ctx        =   nullptr;
        FEScene*                    _scene      =   nullptr;
        FEImGuiBackend*             _backend    =   nullptr;
        FEViewerImGuiFactory*       _factory    =   nullptr;
        bool                        _attached   =   false;
        bool                        _hasContext =   false;

        /// <summary>WebView2 内嵌授权界面；初始化失败时回退到 ImGui 遮罩 + 外部浏览器</summary>
        FEWebView                   _webview;
        void*                       _nativeWindow   =   nullptr;
        bool                        _webviewTried   =   false;
        /// <summary>0 未显示 / 1 本地授权对话框 / 2 服务端授权页面</summary>
        int                         _pageMode       =   0;
        std::string                 _dialogKey;
        std::atomic<bool>           _urlReady       {   false   };
        bool                        _urlHandled     =   false;
        std::chrono::steady_clock::time_point   _urlReadyAt;

        std::wstring                _licensePath;
        std::wstring                _server;
        std::string                 _hwId;
        license::Status             _status;

        std::atomic<bool>           _licensed   {   false   };
        std::atomic<bool>           _visible    {   false   };
        std::atomic<bool>           _cancel     {   false   };
        /// <summary>0 待激活 / 1 等待浏览器 / 2 失败 / 3 成功</summary>
        std::atomic<int>            _state      {   0   };

        mutable std::mutex          _mutex;
        std::string                 _message;
        std::string                 _url;
        std::string                 _code;

        std::thread                 _worker;
    };
}
