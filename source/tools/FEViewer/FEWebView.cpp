#include "FEWebView.hpp"

#include <windows.h>
#include <wrl.h>
#include <WebView2.h>

#include <atomic>
#include <filesystem>

#include "../../../inc/FEStringHelper.hpp"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

struct FE::FEWebView::Impl
{
    enum Status
    {
        Initializing = 0,
        Ready        = 1,
        Failed       = 2,
        Shutdown     = 3,
    };

    HWND                            parent      =   nullptr;
    std::atomic<int>                status      {   Initializing    };
    std::atomic<bool>               canceled    {   false   };
    bool                            visible     =   false;
    bool                            hasBounds   =   false;
    RECT                            bounds      {   };
    std::wstring                    pendingUrl;
    std::wstring                    pendingHtml;
    std::function<void(const std::string&)> onMessage;
    ComPtr<ICoreWebView2Environment> environment;
    ComPtr<ICoreWebView2Controller>  controller;
    ComPtr<ICoreWebView2>            webview;
    ComPtr<ICoreWebView2WebMessageReceivedEventHandler> messageHandler;
    EventRegistrationToken          messageToken {   };

    void    startController(const std::shared_ptr<Impl>& self)
    {
        if (canceled.load() || environment == nullptr)
            return;
        const HRESULT hr = environment->CreateCoreWebView2Controller(
            parent,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [self](HRESULT result,ICoreWebView2Controller* created) -> HRESULT
                {
                    self->onController(self,result,created);
                    return  S_OK;
                }).Get());
        if (FAILED(hr))
            status  =   Failed;
    }

    void    onController(const std::shared_ptr<Impl>& self,HRESULT hr,ICoreWebView2Controller* created)
    {
        if (canceled.load())
        {
            if (created != nullptr)
                created->Close();
            return;
        }
        if (FAILED(hr) || created == nullptr)
        {
            status  =   Failed;
            return;
        }

        controller  =   created;
        controller->get_CoreWebView2(&webview);

        // 白底，避免 Vulkan 窗口上出现黑色/透明闪烁
        ComPtr<ICoreWebView2Controller2> controller2;
        if (SUCCEEDED(controller.As(&controller2)))
        {
            const COREWEBVIEW2_COLOR background = {255,255,255,255};
            controller2->put_DefaultBackgroundColor(background);
        }

        if (hasBounds)
            controller->put_Bounds(bounds);
        controller->put_IsVisible(visible ? TRUE : FALSE);

        if (webview != nullptr)
        {
            messageHandler    =   Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                [self](ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT
                {
                    LPWSTR raw = nullptr;
                    if (SUCCEEDED(args->TryGetWebMessageAsString(&raw)) && raw != nullptr)
                    {
                        if (self->onMessage)
                            self->onMessage(FE::FEStringHelper::wideToUTF8(raw));
                        CoTaskMemFree(raw);
                    }
                    return  S_OK;
                });
            webview->add_WebMessageReceived(messageHandler.Get(),&messageToken);
        }

        if (webview != nullptr && !pendingHtml.empty())
        {
            webview->NavigateToString(pendingHtml.c_str());
            pendingHtml.clear();
        }
        else if (webview != nullptr && !pendingUrl.empty())
        {
            webview->Navigate(pendingUrl.c_str());
            pendingUrl.clear();
        }
        status  =   Ready;
    }
};

namespace FE
{
    FEWebView::FEWebView()  =   default;

    FEWebView::~FEWebView()
    {
        shutdown();
    }

    void    FEWebView::create(void* parent,const std::wstring& userDataDir)
    {
        if (_impl != nullptr)
            return;

        auto impl   =   std::make_shared<Impl>();
        impl->parent    =   static_cast<HWND>(parent);
        _impl   =   impl;

        // WebView2 需要 COM；如果线程已初始化成其它模式则沿用
        CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);

        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(userDataDir),ec);

        const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
            nullptr,userDataDir.c_str(),nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [impl](HRESULT result,ICoreWebView2Environment* created) -> HRESULT
                {
                    if (impl->canceled.load())
                        return  S_OK;
                    if (FAILED(result) || created == nullptr)
                    {
                        impl->status    =   Impl::Failed;
                        return  S_OK;
                    }
                    impl->environment   =   created;
                    impl->startController(impl);
                    return  S_OK;
                }).Get());

        if (FAILED(hr))
            impl->status    =   Impl::Failed;
    }

    bool    FEWebView::ready() const
    {
        return  _impl != nullptr && _impl->status.load() == Impl::Ready && _impl->controller != nullptr;
    }

    bool    FEWebView::failed() const
    {
        return  _impl != nullptr && _impl->status.load() == Impl::Failed;
    }

    void    FEWebView::navigate(const std::string& utf8Url)
    {
        if (_impl == nullptr || _impl->canceled.load())
            return;
        const std::wstring url = FEStringHelper::utf8ToWide(utf8Url);
        if (_impl->webview != nullptr && _impl->status.load() == Impl::Ready)
            _impl->webview->Navigate(url.c_str());
        else
        {
            _impl->pendingHtml.clear();
            _impl->pendingUrl  =   url;
        }
    }

    void    FEWebView::navigateToString(const std::string& html)
    {
        if (_impl == nullptr || _impl->canceled.load())
            return;
        const std::wstring content = FEStringHelper::utf8ToWide(html);
        if (_impl->webview != nullptr && _impl->status.load() == Impl::Ready)
            _impl->webview->NavigateToString(content.c_str());
        else
        {
            _impl->pendingUrl.clear();
            _impl->pendingHtml  =   content;
        }
    }

    void    FEWebView::setMessageHandler(std::function<void(const std::string&)> handler)
    {
        if (_impl != nullptr)
            _impl->onMessage    =   std::move(handler);
    }

    void    FEWebView::setVisible(bool visible)
    {
        if (_impl == nullptr)
            return;
        _impl->visible  =   visible;
        if (_impl->controller != nullptr)
            _impl->controller->put_IsVisible(visible ? TRUE : FALSE);
    }

    void    FEWebView::setBounds(int x,int y,int width,int height)
    {
        if (_impl == nullptr)
            return;
        RECT rect = {x,y,x + width,y + height};
        _impl->bounds     =   rect;
        _impl->hasBounds  =   true;
        if (_impl->controller != nullptr)
            _impl->controller->put_Bounds(rect);
    }

    void    FEWebView::shutdown()
    {
        if (_impl == nullptr)
            return;
        _impl->canceled =   true;
        _impl->onMessage    =   nullptr;
        if (_impl->webview != nullptr && _impl->messageHandler != nullptr)
        {
            _impl->webview->remove_WebMessageReceived(_impl->messageToken);
            _impl->messageHandler.Reset();
        }
        if (_impl->controller != nullptr)
        {
            _impl->controller->Close();
            _impl->controller.Reset();
        }
        _impl->webview.Reset();
        _impl->environment.Reset();
        _impl->status   =   Impl::Shutdown;
        _impl.reset();
    }
}
