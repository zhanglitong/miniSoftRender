#pragma once

#include <string>

/// <summary>
/// 客户端授权公共库：硬件标识、本地 license 校验、服务端会话（长轮询）、
/// license 落盘与模块读取。供 license.launcher 与 tool.viewer 共用。
///
/// 服务地址优先级：环境变量 MINISOFTRENDER_LICENSE_SERVER → exe 同目录 license.ini
/// → exe 同目录 license.launcher.ini → 默认 http://127.0.0.1:5080。
/// license 文件默认 %ProgramData%\miniSoftRender\license.lic，可用环境变量
/// MINISOFTRENDER_LICENSE_PATH 覆盖（便于测试或多实例部署）。
/// </summary>
namespace FE::license
{
    /// <summary>本地校验结果。</summary>
    struct Status
    {
        bool        valid       = false;
        int         event       = 0;        ///< licensecc LCC_EVENT_TYPE
        std::string eventText;              ///< 中文事件描述
        std::string expiry;                 ///< 到期日 yyyy-MM-dd（可能为空）
        unsigned    daysLeft    = 0;
        std::string hwId;                   ///< 本机硬件标识
        std::string modules;                ///< 逗号分隔的模块代码（仅有效时读取）
    };

    /// <summary>服务端创建的激活/订阅会话。</summary>
    struct Session
    {
        std::string code;                   ///< 会话码
        std::string kind;                   ///< activate / subscribe / upgrade
        std::string url;                    ///< 浏览器打开地址（UTF-8）
    };

    /// <summary>读取本机硬件标识。</summary>
    bool        identify(std::string& hwId);

    /// <summary>获取计算机名（UTF-8）。</summary>
    std::string machineName();

    /// <summary>校验本地 license（签名、硬件绑定、有效期）。</summary>
    Status      check(const std::wstring& licensePath);

    /// <summary>读取 license 中 [MINISOFTRENDER] 段的 modules=... 字段。</summary>
    std::string readModules(const std::wstring& licensePath);

    /// <summary>默认 license 路径：%ProgramData%\miniSoftRender\license.lic。</summary>
    std::wstring defaultLicensePath();

    /// <summary>服务地址（读取环境变量/ini，缺省使用默认值）。</summary>
    std::wstring loadServerUrl();

    /// <summary>
    /// 发起 HTTP/HTTPS GET 请求（WinHTTP，自动跟随重定向）。
    /// 网络失败返回 0，否则返回 HTTP 状态码；body 为响应正文。
    /// </summary>
    unsigned    httpGet(const std::wstring& url, std::string& body, std::string& error);

    /// <summary>创建服务端会话。kind 由服务端按设备是否已注册最终决定。</summary>
    bool        startSession(const std::wstring& server, const std::string& hwId, const std::string& machine,
                             const std::string& os, const std::string& kind, Session& out, std::string& error);

    /// <summary>
    /// 长轮询等待会话结束（approved/expired/failed）或超时。
    /// 返回 false 表示网络失败，可稍后重试；status 为 pending 表示本次等待超时。
    /// </summary>
    bool        waitSession(const std::wstring& server, const std::string& code, int timeoutSeconds,
                            std::string& status, std::string& licenseText, std::string& error);

    /// <summary>把 license 文本写入目标路径（自动创建父目录）。</summary>
    bool        installLicense(const std::wstring& licensePath, const std::string& licenseText, std::string& error);

    /// <summary>用默认浏览器打开 URL（UTF-8）。</summary>
    bool        openUrl(const std::string& utf8Url);
}
