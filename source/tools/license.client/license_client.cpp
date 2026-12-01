#include "license_client.h"

#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include <licensecc/licensecc.h>

namespace FE::license
{
namespace
{
    struct HttpResponse
    {
        uint32_t    status  = 0;
        bool        ok      = false;
        std::string body;
    };

    std::wstring exeDir()
    {
        wchar_t buf[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        std::wstring path = buf;
        const auto pos = path.find_last_of(L"\\/");
        return pos == std::wstring::npos ? L"." : path.substr(0, pos);
    }

    std::string toUtf8(const std::wstring& text)
    {
        if (text.empty())
        {
            return {};
        }
        const int len = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0,
                                            nullptr, nullptr);
        std::string out(static_cast<size_t>(len), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), len, nullptr, nullptr);
        return out;
    }

    std::wstring toWide(const std::string& text)
    {
        if (text.empty())
        {
            return {};
        }
        const int len = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring out(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), len);
        return out;
    }

    // licensecc 的路径参数是窄字符（按系统 ANSI 代码页打开文件）
    std::string toAnsi(const std::wstring& text)
    {
        const int len = WideCharToMultiByte(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr,
                                            nullptr);
        std::string out(static_cast<size_t>(len), '\0');
        WideCharToMultiByte(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()), out.data(), len, nullptr, nullptr);
        return out;
    }

    std::wstring trim(const std::wstring& s)
    {
        const auto begin = s.find_first_not_of(L" \t\r\n");
        if (begin == std::wstring::npos)
        {
            return {};
        }
        const auto end = s.find_last_not_of(L" \t\r\n");
        return s.substr(begin, end - begin + 1);
    }

    std::string trim(const std::string& s)
    {
        const auto begin = s.find_first_not_of(" \t\r\n");
        if (begin == std::string::npos)
        {
            return {};
        }
        const auto end = s.find_last_not_of(" \t\r\n");
        return s.substr(begin, end - begin + 1);
    }

    bool fileExists(const std::wstring& path)
    {
        const DWORD attr = GetFileAttributesW(path.c_str());
        return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }

    void ensureParentDir(const std::wstring& path)
    {
        const auto pos = path.find_last_of(L"\\/");
        if (pos == std::wstring::npos)
        {
            return;
        }
        const std::wstring dir = path.substr(0, pos);
        for (size_t i = 3; i <= dir.size(); ++i)
        {
            if (i == dir.size() || dir[i] == L'\\' || dir[i] == L'/')
            {
                CreateDirectoryW(dir.substr(0, i).c_str(), nullptr);
            }
        }
    }

    bool writeAll(const std::wstring& path, const std::string& data)
    {
        ensureParentDir(path);
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                   nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return false;
        }
        DWORD written = 0;
        const bool ok = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) != 0 &&
                        written == data.size();
        CloseHandle(file);
        return ok;
    }

    std::string readAll(const std::wstring& path)
    {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return {};
        }
        LARGE_INTEGER size = {};
        GetFileSizeEx(file, &size);
        std::string out(static_cast<size_t>(size.QuadPart), '\0');
        DWORD read = 0;
        if (!out.empty())
        {
            ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &read, nullptr);
            out.resize(read);
        }
        CloseHandle(file);
        return out;
    }

    std::wstring envOrEmpty(const wchar_t* name)
    {
        wchar_t buf[1024] = {};
        const DWORD n = GetEnvironmentVariableW(name, buf, 1024);
        return n > 0 && n < 1024 ? std::wstring(buf, n) : std::wstring();
    }

    std::wstring expandEnv(const std::wstring& value)
    {
        std::wstring result;
        size_t pos = 0;
        while (pos < value.size())
        {
            const auto begin = value.find(L'%', pos);
            if (begin == std::wstring::npos)
            {
                result += value.substr(pos);
                break;
            }
            const auto end = value.find(L'%', begin + 1);
            if (end == std::wstring::npos)
            {
                result += value.substr(pos);
                break;
            }
            result += value.substr(pos, begin - pos);
            result += envOrEmpty(value.substr(begin + 1, end - begin - 1).c_str());
            pos = end + 1;
        }
        return result;
    }

    // 读取简单的 key=value ini（与 launcher 共用部署配置）
    std::wstring iniValue(const std::wstring& path, const std::wstring& key)
    {
        if (!fileExists(path))
        {
            return {};
        }
        const std::string text = readAll(path);
        size_t pos = 0;
        while (pos < text.size())
        {
            auto end = text.find('\n', pos);
            if (end == std::string::npos)
            {
                end = text.size();
            }
            std::string line = trim(text.substr(pos, end - pos));
            pos = end + 1;
            if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[')
            {
                continue;
            }
            const auto eq = line.find('=');
            if (eq == std::string::npos)
            {
                continue;
            }
            if (toWide(trim(line.substr(0, eq))) == key)
            {
                return expandEnv(toWide(trim(line.substr(eq + 1))));
            }
        }
        return {};
    }

    std::string urlEncode(const std::string& text)
    {
        static const char* hex = "0123456789ABCDEF";
        std::string out;
        for (unsigned char c : text)
        {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                c == '.' || c == '~')
            {
                out.push_back(static_cast<char>(c));
            }
            else
            {
                out.push_back('%');
                out.push_back(hex[c >> 4]);
                out.push_back(hex[c & 0x0F]);
            }
        }
        return out;
    }

    // WinHttpConnect 要求 IPv6 字面量带方括号，而 WinHttpCrackUrl 在不同 Windows
    // 版本上可能带、也可能不带，因此生成两种候选形式依次尝试。
    std::vector<std::wstring> hostCandidates(const std::wstring& host)
    {
        std::vector<std::wstring> hosts;
        hosts.push_back(host);
        if (host.find(L':') == std::wstring::npos)
        {
            return hosts;
        }
        if (host.size() >= 2 && host.front() == L'[' && host.back() == L']')
        {
            hosts.push_back(host.substr(1, host.size() - 2));
        }
        else
        {
            hosts.push_back(L"[" + host + L"]");
        }
        return hosts;
    }

    HttpResponse httpRequestOnce(const wchar_t* method, const std::wstring& host, INTERNET_PORT port,
                                 const std::wstring& path, bool secure, const std::string& body,
                                 const wchar_t* contentType)
    {
        HttpResponse response;

        HINTERNET session = WinHttpOpen(L"miniSoftRender-license-client/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (session == nullptr)
        {
            return response;
        }
        // 长轮询最长 120 秒，接收超时留足余量
        WinHttpSetTimeouts(session, 5000, 5000, 15000, 130000);

        HINTERNET connect = WinHttpConnect(session, host.c_str(), port, 0);
        if (connect == nullptr)
        {
            WinHttpCloseHandle(session);
            return response;
        }

        const DWORD flags = secure ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET request = WinHttpOpenRequest(connect, method, path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                               WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (request == nullptr)
        {
            WinHttpCloseHandle(connect);
            WinHttpCloseHandle(session);
            return response;
        }

        BOOL sent = FALSE;
        if (!body.empty())
        {
            const std::wstring headers = L"Content-Type: " + std::wstring(contentType) + L"\r\n";
            sent = WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1),
                                      const_cast<char*>(body.data()), static_cast<DWORD>(body.size()),
                                      static_cast<DWORD>(body.size()), 0);
        }
        else
        {
            sent = WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
        }

        if (sent && WinHttpReceiveResponse(request, nullptr))
        {
            DWORD status = 0;
            DWORD statusSize = sizeof(status);
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
            response.status = status;
            response.ok = status >= 200 && status < 300;

            for (;;)
            {
                DWORD available = 0;
                if (!WinHttpQueryDataAvailable(request, &available) || available == 0)
                {
                    break;
                }
                std::string chunk(available, '\0');
                DWORD read = 0;
                if (!WinHttpReadData(request, chunk.data(), available, &read) || read == 0)
                {
                    break;
                }
                chunk.resize(read);
                response.body += chunk;
            }
        }

        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return response;
    }

    HttpResponse httpRequest(const wchar_t* method, const std::wstring& url, const std::string& body,
                             const wchar_t* contentType)
    {
        HttpResponse response;

        URL_COMPONENTS components = {};
        components.dwStructSize = sizeof(components);
        wchar_t host[256] = {};
        wchar_t path[2048] = {};
        components.lpszHostName = host;
        components.dwHostNameLength = _countof(host);
        components.lpszUrlPath = path;
        components.dwUrlPathLength = _countof(path);
        if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &components))
        {
            return response;
        }

        const INTERNET_PORT port =
            components.nPort != 0 ? components.nPort : (components.nScheme == INTERNET_SCHEME_HTTPS ? 443 : 80);
        const bool secure = components.nScheme == INTERNET_SCHEME_HTTPS;
        const std::wstring urlPath = path[0] == L'\0' ? L"/" : path;

        for (const auto& hostForm : hostCandidates(host))
        {
            response = httpRequestOnce(method, hostForm, port, urlPath, secure, body, contentType);
            if (response.status != 0)
            {
                break;
            }
        }
        return response;
    }

    bool protocolField(const std::string& body, const char* name, std::string* out)
    {
        const std::string prefix = std::string(name) + "=";
        size_t pos = 0;
        while (pos < body.size())
        {
            auto end = body.find('\n', pos);
            if (end == std::string::npos)
            {
                end = body.size();
            }
            const std::string line = trim(body.substr(pos, end - pos));
            pos = end + 1;
            if (line.rfind(prefix, 0) == 0)
            {
                *out = line.substr(prefix.size());
                return true;
            }
        }
        return false;
    }

    bool protocolLicense(const std::string& body, std::string* out)
    {
        const std::string beginMarker = "LICENSE_BEGIN";
        const std::string endMarker = "LICENSE_END";
        const auto begin = body.find(beginMarker);
        if (begin == std::string::npos)
        {
            return false;
        }
        auto contentBegin = begin + beginMarker.size();
        if (contentBegin < body.size() && body[contentBegin] == '\r')
        {
            ++contentBegin;
        }
        if (contentBegin < body.size() && body[contentBegin] == '\n')
        {
            ++contentBegin;
        }
        const auto end = body.find(endMarker, contentBegin);
        if (end == std::string::npos)
        {
            return false;
        }
        *out = body.substr(contentBegin, end - contentBegin);
        return true;
    }

    std::string charArrayToString(const char* text, size_t maxLength)
    {
        size_t length = 0;
        while (length < maxLength && text[length] != '\0')
        {
            ++length;
        }
        return std::string(text, length);
    }

    const char* eventText(LCC_EVENT_TYPE ev)
    {
        switch (ev)
        {
            case LICENSE_FILE_NOT_FOUND: return "未找到 license 文件";
            case LICENSE_SERVER_NOT_FOUND: return "授权服务不可用";
            case ENVIRONMENT_VARIABLE_NOT_DEFINED: return "环境变量未定义";
            case FILE_FORMAT_NOT_RECOGNIZED: return "license 文件格式无法识别";
            case LICENSE_MALFORMED: return "license 格式错误";
            case PRODUCT_NOT_LICENSED: return "产品未授权";
            case PRODUCT_EXPIRED: return "授权已过期";
            case LICENSE_CORRUPTED: return "license 被篡改或签名无效";
            case IDENTIFIERS_MISMATCH: return "授权与当前设备不匹配";
            case IDENTIFIER_NOT_AVAILABLE: return "无法读取设备标识";
            case TIME_OUT_OF_SYNC: return "本机时间异常";
            case LCC_INTERNAL_ERROR: return "授权库内部错误";
            case LICENSE_OK: return "授权有效";
            default: return "未知授权状态";
        }
    }

    std::wstring normalizeServer(std::wstring server)
    {
        while (!server.empty() && server.back() == L'/')
        {
            server.pop_back();
        }
        return server;
    }
}   // namespace

bool identify(std::string& hwId)
{
    char pcIdentifier[LCC_API_PC_IDENTIFIER_SIZE] = {};
    ExecutionEnvironmentInfo environment = {};
    if (!identify_pc(STRATEGY_DEFAULT, pcIdentifier, &environment))
    {
        return false;
    }
    hwId = pcIdentifier;
    return true;
}

std::string machineName()
{
    wchar_t name[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD size = _countof(name);
    GetComputerNameW(name, &size);
    return toUtf8(std::wstring(name, size));
}

std::string readModules(const std::wstring& licensePath)
{
    const std::string text = readAll(licensePath);
    if (text.empty())
    {
        return {};
    }
    const std::string section = "[MINISOFTRENDER]";
    const auto begin = text.find(section);
    if (begin == std::string::npos)
    {
        return {};
    }
    const auto bodyBegin = begin + section.size();
    const auto bodyEnd = text.find('[', bodyBegin);
    const std::string body =
        text.substr(bodyBegin, bodyEnd == std::string::npos ? std::string::npos : bodyEnd - bodyBegin);
    std::string value;
    return protocolField(body, "modules", &value) ? value : std::string();
}

Status check(const std::wstring& licensePath)
{
    Status status;
    identify(status.hwId);

    if (!fileExists(licensePath))
    {
        status.event = LICENSE_FILE_NOT_FOUND;
        status.eventText = eventText(LICENSE_FILE_NOT_FOUND);
        return status;
    }

    LicenseLocation location = {};
    location.license_data_type = LICENSE_PATH;
    const std::string ansiPath = toAnsi(licensePath);
    std::strncpy(location.licenseData, ansiPath.c_str(), LCC_API_MAX_LICENSE_DATA_LENGTH - 1);

    CallerInformations caller = {};
    caller.magic = 0;

    LicenseInfo info = {};
    const LCC_EVENT_TYPE ev = acquire_license(&caller, &location, &info);
    status.event = static_cast<int>(ev);
    status.eventText = eventText(ev);
    status.valid = ev == LICENSE_OK;
    status.expiry = charArrayToString(info.expiry_date, sizeof(info.expiry_date));
    status.daysLeft = static_cast<unsigned>(info.days_left);
    if (status.valid)
    {
        status.modules = readModules(licensePath);
    }
    return status;
}

std::wstring defaultLicensePath()
{
    const std::wstring envPath = envOrEmpty(L"MINISOFTRENDER_LICENSE_PATH");
    if (!envPath.empty())
    {
        return envPath;
    }
    const std::wstring programData = envOrEmpty(L"ProgramData");
    return programData.empty() ? exeDir() + L"\\license.lic" : programData + L"\\miniSoftRender\\license.lic";
}

std::wstring loadServerUrl()
{
    const std::wstring envServer = envOrEmpty(L"MINISOFTRENDER_LICENSE_SERVER");
    if (!envServer.empty())
    {
        return normalizeServer(envServer);
    }

    for (const wchar_t* name : {L"\\license.ini", L"\\license.launcher.ini"})
    {
        const std::wstring value = iniValue(exeDir() + name, L"server");
        if (!value.empty())
        {
            return normalizeServer(value);
        }
    }
    return L"http://127.0.0.1:5080";
}

bool startSession(const std::wstring& server, const std::string& hwId, const std::string& machine,
                  const std::string& os, const std::string& kind, Session& out, std::string& error)
{
    const std::string form = "hwid=" + urlEncode(hwId) + "&machine=" + urlEncode(machine) + "&os=" + urlEncode(os) +
                             "&kind=" + urlEncode(kind);
    const HttpResponse response =
        httpRequest(L"POST", normalizeServer(server) + L"/api/session/start", form,
                    L"application/x-www-form-urlencoded");
    if (!response.ok)
    {
        error = "无法连接授权服务（HTTP " + std::to_string(response.status) + "）";
        return false;
    }

    std::string code;
    std::string url;
    if (!protocolField(response.body, "CODE", &code) || !protocolField(response.body, "URL", &url))
    {
        error = "授权服务返回异常：" + response.body;
        return false;
    }
    out.code = code;
    out.url = url;
    protocolField(response.body, "KIND", &out.kind);
    return true;
}

bool waitSession(const std::wstring& server, const std::string& code, int timeoutSeconds, std::string& status,
                 std::string& licenseText, std::string& error)
{
    const int seconds = std::max(5, std::min(120, timeoutSeconds));
    const std::wstring url = normalizeServer(server) + L"/api/session/wait?code=" + toWide(urlEncode(code)) +
                             L"&timeout=" + std::to_wstring(seconds);
    const HttpResponse response = httpRequest(L"GET", url, {}, L"");
    if (!response.ok)
    {
        error = "无法连接授权服务（HTTP " + std::to_string(response.status) + "）";
        return false;
    }

    if (!protocolField(response.body, "STATUS", &status))
    {
        error = "授权服务返回异常：" + response.body;
        return false;
    }
    if (status == "approved")
    {
        protocolLicense(response.body, &licenseText);
    }
    return true;
}

bool installLicense(const std::wstring& licensePath, const std::string& licenseText, std::string& error)
{
    if (!writeAll(licensePath, licenseText))
    {
        error = "写入 license 失败：" + toUtf8(licensePath);
        return false;
    }
    return true;
}

bool openUrl(const std::string& utf8Url)
{
    const std::wstring url = toWide(utf8Url);
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

unsigned httpGet(const std::wstring& url, std::string& body, std::string& error)
{
    const HttpResponse response = httpRequest(L"GET", url, {}, L"text/plain");
    if (response.status == 0)
    {
        error = "无法连接：" + toUtf8(url);
        return 0;
    }
    if (!response.ok)
    {
        error = "HTTP " + std::to_string(response.status);
        return response.status;
    }
    body = response.body;
    return response.status;
}
}
