#pragma once

#include <functional>
#include <memory>
#include <string>

namespace FE
{
    /// <summary>
    /// WebView2 的轻量封装：异步创建环境/控制器，按需导航、显示、调整位置。
    /// 所有方法必须在 UI 线程调用（与窗口消息同一个线程）。
    /// 运行时缺失或初始化失败时 failed() 返回 true，由上层回退到外部浏览器。
    /// </summary>
    class   FEWebView
    {
    public:
        FEWebView();
        ~FEWebView();

        FEWebView(const FEWebView&)             =   delete;
        FEWebView& operator=(const FEWebView&)  =   delete;

        /// <summary>开始异步创建（parent 为宿主窗口 HWND，userDataDir 为用户数据目录）。</summary>
        void    create(void* parent,const std::wstring& userDataDir);
        bool    ready()     const;
        bool    failed()    const;

        /// <summary>导航到 URL（UTF-8）；控制器未就绪时会先缓存，就绪后自动导航。</summary>
        void    navigate(const std::string& utf8Url);
        /// <summary>显示一段本地 HTML（用于授权状态对话框）。</summary>
        void    navigateToString(const std::string& html);
        /// <summary>接收页面 window.chrome.webview.postMessage(string) 的回调。</summary>
        void    setMessageHandler(std::function<void(const std::string&)> handler);
        void    setVisible(bool visible);
        void    setBounds(int x,int y,int width,int height);
        void    shutdown();

    private:
        struct  Impl;
        std::shared_ptr<Impl>   _impl;
    };
}
