/**
 * license.launcher —— miniSoftRender 授权启动器
 *
 * 典型流程：
 *   1. 读取本机硬件标识（licensecc identify_pc）。
 *   2. 校验 %ProgramData%\miniSoftRender\license.lic（licensecc acquire_license）。
 *   3. 有效 → 启动主程序；无效/过期 → 请求服务端创建会话，打开浏览器完成激活/订阅，
 *      轮询会话状态，拿到 license 文本后落盘、再次校验，最后启动主程序。
 *
 * 配置文件 license.launcher.ini（与 exe 同目录，可选）：
 *   server=http://127.0.0.1:5080
 *   app=tool.viewer.exe
 *   license=%ProgramData%\miniSoftRender\license.lic
 *   poll_seconds=2
 *   timeout_minutes=30
 */

#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <chrono>
#include <vector>

#include <licensecc/licensecc.h>

namespace {

struct Config {
    std::wstring server = L"http://127.0.0.1:5080";
    std::wstring appPath;       // 为空则使用 exe 同目录 tool.viewer.exe
    std::wstring licensePath;   // 为空则使用 %ProgramData%\miniSoftRender\license.lic
    int pollSeconds = 2;
    int timeoutMinutes = 30;
    bool upgrade = false;       // 强制进入升级/续费流程
    bool checkOnly = false;     // 只校验，不打开浏览器/不启动主程序
    bool noLaunch = false;      // 成功后不启动主程序（调试用）
    bool modulesOnly = false;   // 只输出当前 license 的模块代码（逗号分隔），供其他程序调用
};

struct HttpResponse {
    uint32_t status = 0;
    bool ok = false;
    std::string body;
};

// ===================== 基础工具 =====================

std::wstring exe_dir() {
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring path = buf;
    const auto pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : path.substr(0, pos);
}

std::string to_utf8(const std::wstring& text) {
    if (text.empty()) {
        return {};
    }
    const int len = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr,
                                        nullptr);
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring to_wide(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int len = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), len);
    return out;
}

// licensecc 的路径参数是窄字符（按系统 ANSI 代码页打开文件）
std::string to_ansi(const std::wstring& text) {
    const int len = WideCharToMultiByte(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr,
                                        nullptr);
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring trim(const std::wstring& s) {
    const auto begin = s.find_first_not_of(L" \t\r\n");
    if (begin == std::wstring::npos) {
        return {};
    }
    const auto end = s.find_last_not_of(L" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

std::string trim(const std::string& s) {
    const auto begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return {};
    }
    const auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

bool file_exists(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void ensure_parent_dir(const std::wstring& path) {
    const auto pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) {
        return;
    }
    const std::wstring dir = path.substr(0, pos);
    for (size_t i = 3; i <= dir.size(); ++i) {
        if (i == dir.size() || dir[i] == L'\\' || dir[i] == L'/') {
            CreateDirectoryW(dir.substr(0, i).c_str(), nullptr);
        }
    }
}

bool write_all(const std::wstring& path, const std::string& data) {
    ensure_parent_dir(path);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const bool ok = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) != 0 &&
                    written == data.size();
    CloseHandle(file);
    return ok;
}

std::string read_all(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return {};
    }
    LARGE_INTEGER size = {};
    GetFileSizeEx(file, &size);
    std::string out(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    if (!out.empty()) {
        ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &read, nullptr);
        out.resize(read);
    }
    CloseHandle(file);
    return out;
}

std::wstring env_or_empty(const wchar_t* name) {
    wchar_t buf[1024] = {};
    const DWORD n = GetEnvironmentVariableW(name, buf, 1024);
    return n > 0 && n < 1024 ? std::wstring(buf, n) : std::wstring();
}

std::wstring expand_env(const std::wstring& value) {
    // 仅支持 %NAME% 形式，够用且避免依赖环境块
    std::wstring result;
    size_t pos = 0;
    while (pos < value.size()) {
        const auto begin = value.find(L'%', pos);
        if (begin == std::wstring::npos) {
            result += value.substr(pos);
            break;
        }
        const auto end = value.find(L'%', begin + 1);
        if (end == std::wstring::npos) {
            result += value.substr(pos);
            break;
        }
        result += value.substr(pos, begin - pos);
        result += env_or_empty(value.substr(begin + 1, end - begin - 1).c_str());
        pos = end + 1;
    }
    return result;
}

// ===================== 配置 =====================

void load_ini(Config& cfg) {
    const std::wstring path = exe_dir() + L"\\license.launcher.ini";
    if (!file_exists(path)) {
        return;
    }
    const std::string text = read_all(path);
    size_t pos = 0;
    while (pos < text.size()) {
        auto end = text.find('\n', pos);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string line = trim(text.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') {
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));

        if (key == "server") {
            cfg.server = to_wide(value);
        } else if (key == "app") {
            cfg.appPath = expand_env(to_wide(value));
        } else if (key == "license") {
            cfg.licensePath = expand_env(to_wide(value));
        } else if (key == "poll_seconds") {
            cfg.pollSeconds = std::max(1, atoi(value.c_str()));
        } else if (key == "timeout_minutes") {
            cfg.timeoutMinutes = std::max(1, atoi(value.c_str()));
        }
    }
}

void apply_defaults(Config& cfg) {
    if (cfg.appPath.empty()) {
        cfg.appPath = exe_dir() + L"\\tool.viewer.exe";
    }
    if (cfg.licensePath.empty()) {
        const std::wstring programData = env_or_empty(L"ProgramData");
        cfg.licensePath = programData.empty() ? exe_dir() + L"\\license.lic"
                                              : programData + L"\\miniSoftRender\\license.lic";
    }
    // 去掉可能存在的引号与结尾斜杠
    while (!cfg.server.empty() && cfg.server.back() == L'/') {
        cfg.server.pop_back();
    }
}

void parse_args(Config& cfg, int argc, wchar_t** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        auto value_of = [&](const wchar_t* prefix) -> std::wstring {
            const std::wstring p = prefix;
            return arg.rfind(p, 0) == 0 ? arg.substr(p.size()) : std::wstring();
        };
        if (arg == L"--check") {
            cfg.checkOnly = true;
        } else if (arg == L"--upgrade") {
            cfg.upgrade = true;
        } else if (arg == L"--no-launch") {
            cfg.noLaunch = true;
        } else if (arg == L"--modules") {
            cfg.modulesOnly = true;
        } else if (arg == L"--help" || arg == L"-h") {
            std::printf("用法: license.launcher [--check] [--upgrade] [--no-launch] [--modules]\n"
                        "                     [--server=http://host:port] [--app=path] [--license=path]\n"
                        "      --modules：校验通过后只输出授权模块代码（逗号分隔）\n"
                        "      IPv6 服务地址示例：--server=http://[::1]:5080\n");
            ExitProcess(0);
        } else if (!value_of(L"--server=").empty()) {
            cfg.server = value_of(L"--server=");
        } else if (!value_of(L"--app=").empty()) {
            cfg.appPath = value_of(L"--app=");
        } else if (!value_of(L"--license=").empty()) {
            cfg.licensePath = value_of(L"--license=");
        } else {
            std::printf("忽略未知参数: %ls\n", arg.c_str());
        }
    }
}

// ===================== HTTP（WinHTTP） =====================

std::string url_encode(const std::string& text) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

// WinHttpConnect 要求 IPv6 字面量带方括号，而 WinHttpCrackUrl 的返回值在不同 Windows
// 版本上可能带、也可能不带方括号，因此这里生成两种候选形式依次尝试。
std::vector<std::wstring> host_candidates(const std::wstring& host) {
    std::vector<std::wstring> hosts;
    hosts.push_back(host);
    if (host.find(L':') == std::wstring::npos) {
        return hosts;  // 普通主机名、域名或 IPv4 字面量
    }
    if (host.size() >= 2 && host.front() == L'[' && host.back() == L']') {
        hosts.push_back(host.substr(1, host.size() - 2));
    } else {
        hosts.push_back(L"[" + host + L"]");
    }
    return hosts;
}

// 单次请求：status == 0 表示网络层失败（连接/DNS/发送失败），可用于判断是否需要换主机名格式重试。
HttpResponse http_request_once(const wchar_t* method, const std::wstring& host, INTERNET_PORT port,
                               const std::wstring& path, bool secure, const std::string& body,
                               const wchar_t* content_type) {
    HttpResponse response;

    HINTERNET session = WinHttpOpen(L"miniSoftRender-license-launcher/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session == nullptr) {
        return response;
    }
    WinHttpSetTimeouts(session, 5000, 5000, 10000, 20000);

    HINTERNET connect = WinHttpConnect(session, host.c_str(), port, 0);
    if (connect == nullptr) {
        WinHttpCloseHandle(session);
        return response;
    }

    const DWORD flags = secure ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET request = WinHttpOpenRequest(connect, method, path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (request == nullptr) {
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return response;
    }

    BOOL sent = FALSE;
    if (!body.empty()) {
        const std::wstring headers = L"Content-Type: " + std::wstring(content_type) + L"\r\n";
        sent = WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1), const_cast<char*>(body.data()),
                                  static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
    } else {
        sent = WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    }

    if (sent && WinHttpReceiveResponse(request, nullptr)) {
        DWORD status = 0;
        DWORD status_size = sizeof(status);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX);
        response.status = status;
        response.ok = status >= 200 && status < 300;

        for (;;) {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request, &available) || available == 0) {
                break;
            }
            std::string chunk(available, '\0');
            DWORD read = 0;
            if (!WinHttpReadData(request, chunk.data(), available, &read) || read == 0) {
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

HttpResponse http_request(const wchar_t* method, const std::wstring& url, const std::string& body,
                          const wchar_t* content_type) {
    HttpResponse response;

    URL_COMPONENTS components = {};
    components.dwStructSize = sizeof(components);
    wchar_t host[256] = {};
    wchar_t path[2048] = {};
    components.lpszHostName = host;
    components.dwHostNameLength = _countof(host);
    components.lpszUrlPath = path;
    components.dwUrlPathLength = _countof(path);
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &components)) {
        return response;
    }

    const INTERNET_PORT port =
        components.nPort != 0 ? components.nPort : (components.nScheme == INTERNET_SCHEME_HTTPS ? 443 : 80);
    const bool secure = components.nScheme == INTERNET_SCHEME_HTTPS;
    const std::wstring url_path = path[0] == L'\0' ? L"/" : path;

    for (const auto& host_form : host_candidates(host)) {
        response = http_request_once(method, host_form, port, url_path, secure, body, content_type);
        if (response.status != 0) {
            break;  // 已收到 HTTP 响应（包括 4xx/5xx），无需再换主机名格式
        }
    }
    return response;
}

// 行协议字段：NAME=value
bool protocol_field(const std::string& body, const char* name, std::string* out) {
    const std::string prefix = std::string(name) + "=";
    size_t pos = 0;
    while (pos < body.size()) {
        auto end = body.find('\n', pos);
        if (end == std::string::npos) {
            end = body.size();
        }
        const std::string line = trim(body.substr(pos, end - pos));
        pos = end + 1;
        if (line.rfind(prefix, 0) == 0) {
            *out = line.substr(prefix.size());
            return true;
        }
    }
    return false;
}

bool protocol_license(const std::string& body, std::string* out) {
    const std::string begin_marker = "LICENSE_BEGIN";
    const std::string end_marker = "LICENSE_END";
    const auto begin = body.find(begin_marker);
    if (begin == std::string::npos) {
        return false;
    }
    auto content_begin = begin + begin_marker.size();
    if (content_begin < body.size() && body[content_begin] == '\r') {
        ++content_begin;
    }
    if (content_begin < body.size() && body[content_begin] == '\n') {
        ++content_begin;
    }
    const auto end = body.find(end_marker, content_begin);
    if (end == std::string::npos) {
        return false;
    }
    *out = body.substr(content_begin, end - content_begin);
    return true;
}

// 读取 license 中 [MINISOFTRENDER] 段的 modules=... 行（逗号分隔的模块代码）。
// modules 字段参与服务端签名，因此 licensecc 校验通过即可信任其内容。
std::string license_modules(const std::wstring& path) {
    const std::string text = read_all(path);
    if (text.empty()) {
        return {};
    }
    const std::string section = "[MINISOFTRENDER]";
    const auto begin = text.find(section);
    if (begin == std::string::npos) {
        return {};
    }
    const auto body_begin = begin + section.size();
    const auto body_end = text.find('[', body_begin);
    const std::string body =
        text.substr(body_begin, body_end == std::string::npos ? std::string::npos : body_end - body_begin);
    std::string value;
    return protocol_field(body, "modules", &value) ? value : std::string();
}

void print_modules(const std::wstring& path) {
    const std::string modules = license_modules(path);
    std::printf("授权模块: %s\n", modules.empty() ? "（无）" : modules.c_str());
}

// ===================== licensecc =====================

const char* event_name(LCC_EVENT_TYPE ev) {
    switch (ev) {
        case LICENSE_FILE_NOT_FOUND: return "LICENSE_FILE_NOT_FOUND（未找到 license 文件）";
        case LICENSE_SERVER_NOT_FOUND: return "LICENSE_SERVER_NOT_FOUND";
        case ENVIRONMENT_VARIABLE_NOT_DEFINED: return "ENVIRONMENT_VARIABLE_NOT_DEFINED";
        case FILE_FORMAT_NOT_RECOGNIZED: return "FILE_FORMAT_NOT_RECOGNIZED";
        case LICENSE_MALFORMED: return "LICENSE_MALFORMED（license 格式错误）";
        case PRODUCT_NOT_LICENSED: return "PRODUCT_NOT_LICENSED";
        case PRODUCT_EXPIRED: return "PRODUCT_EXPIRED（授权已过期）";
        case LICENSE_CORRUPTED: return "LICENSE_CORRUPTED（license 被篡改）";
        case IDENTIFIERS_MISMATCH: return "IDENTIFIERS_MISMATCH（与当前设备不匹配）";
        case IDENTIFIER_NOT_AVAILABLE: return "IDENTIFIER_NOT_AVAILABLE";
        case TIME_OUT_OF_SYNC: return "TIME_OUT_OF_SYNC（本机时间异常）";
        case LCC_INTERNAL_ERROR: return "LCC_INTERNAL_ERROR";
        case LICENSE_OK: return "LICENSE_OK（有效）";
        default: return "UNKNOWN";
    }
}

struct CheckResult {
    LCC_EVENT_TYPE event = LCC_INTERNAL_ERROR;
    LicenseInfo info = {};
};

CheckResult check_license(const std::wstring& path) {
    CheckResult result;

    LicenseLocation location = {};
    location.license_data_type = LICENSE_PATH;
    const std::string ansi_path = to_ansi(path);
    std::strncpy(location.licenseData, ansi_path.c_str(), LCC_API_MAX_LICENSE_DATA_LENGTH - 1);

    CallerInformations caller = {};
    caller.magic = 0;

    result.event = acquire_license(&caller, &location, &result.info);
    return result;
}

bool launch_app(const std::wstring& app_path) {
    if (!file_exists(app_path)) {
        std::printf("错误：主程序不存在：%ls\n", app_path.c_str());
        return false;
    }
    const auto pos = app_path.find_last_of(L"\\/");
    const std::wstring work_dir = pos == std::wstring::npos ? L"." : app_path.substr(0, pos);
    std::wstring command = L"\"" + app_path + L"\"";

    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(app_path.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, work_dir.c_str(), &si,
                        &pi)) {
        std::printf("错误：启动主程序失败（%lu）\n", GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    std::printf("已启动：%ls\n", app_path.c_str());
    return true;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);

    Config config;
    load_ini(config);
    parse_args(config, argc, argv);
    apply_defaults(config);

    std::printf("miniSoftRender 授权启动器\n");
    std::printf("  服务地址: %ls\n", config.server.c_str());
    std::printf("  主程序  : %ls\n", config.appPath.c_str());
    std::printf("  license : %ls\n\n", config.licensePath.c_str());

    // 1. 硬件标识
    char pc_identifier[LCC_API_PC_IDENTIFIER_SIZE] = {};
    ExecutionEnvironmentInfo environment = {};
    if (!identify_pc(STRATEGY_DEFAULT, pc_identifier, &environment)) {
        std::printf("错误：无法生成硬件标识，请联系技术支持。\n");
        return 2;
    }
    std::printf("设备标识: %s\n", pc_identifier);

    // 2. 本地 license 校验
    bool need_activation = true;
    if (file_exists(config.licensePath)) {
        const CheckResult local = check_license(config.licensePath);
        std::printf("本地校验: %s\n", event_name(local.event));
        if (local.event == LICENSE_OK) {
            std::printf("授权到期日: %s，剩余 %u 天\n", local.info.expiry_date,
                        static_cast<unsigned>(local.info.days_left));
            if (config.modulesOnly) {
                const std::string modules = license_modules(config.licensePath);
                if (!modules.empty()) {
                    std::printf("%s\n", modules.c_str());
                }
                return 0;
            }
            print_modules(config.licensePath);
            if (!config.upgrade) {
                if (config.checkOnly) {
                    return 0;
                }
                if (!config.noLaunch && !launch_app(config.appPath)) {
                    return 5;
                }
                return 0;
            }
            std::printf("进入升级/续费流程…\n");
        }
        need_activation = false;
    } else {
        std::printf("本地校验: 未找到 license 文件（%ls）\n", config.licensePath.c_str());
    }

    if (config.modulesOnly) {
        std::printf("当前没有有效授权，无法读取模块列表。\n");
        return 1;
    }

    if (config.checkOnly) {
        return 1;
    }

    // 3. 创建服务端会话
    wchar_t machine[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD machine_size = _countof(machine);
    GetComputerNameW(machine, &machine_size);

    const std::string form = "hwid=" + url_encode(pc_identifier) + "&machine=" + url_encode(to_utf8(machine)) +
                             "&os=Windows&kind=" + (config.upgrade ? "upgrade" : (need_activation ? "activate" : "subscribe"));
    const HttpResponse start = http_request(L"POST", config.server + L"/api/session/start", form,
                                            L"application/x-www-form-urlencoded");
    if (!start.ok) {
        std::printf("错误：无法连接授权服务（HTTP %u）。请检查网络或 server 配置。\n", start.status);
        return 3;
    }

    std::string code;
    std::string kind;
    std::string url;
    if (!protocol_field(start.body, "CODE", &code) || !protocol_field(start.body, "URL", &url)) {
        std::printf("错误：授权服务返回异常：\n%s\n", start.body.c_str());
        return 3;
    }
    protocol_field(start.body, "KIND", &kind);

    // 4. 打开浏览器完成激活/订阅
    std::printf("\n请在浏览器中完成%s：\n  %s\n", kind == "activate" ? "注册激活" : "订阅/升级", url.c_str());
    const std::wstring wide_url = to_wide(url);
    ShellExecuteW(nullptr, L"open", wide_url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);

    // 5. 轮询结果
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(config.timeoutMinutes);
    std::string license_text;
    while (std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::seconds(config.pollSeconds));
        std::printf(".");
        std::fflush(stdout);

        const HttpResponse status = http_request(L"GET", config.server + L"/api/session/status?code=" + to_wide(code),
                                                 {}, L"");
        if (!status.ok) {
            continue;
        }

        std::string state;
        if (!protocol_field(status.body, "STATUS", &state)) {
            continue;
        }
        if (state == "approved") {
            if (!protocol_license(status.body, &license_text)) {
                std::printf("\n错误：会话已通过但没有取到 license 内容。\n");
                return 4;
            }
            break;
        }
        if (state == "expired" || state == "failed") {
            std::printf("\n会话已失效（%s），请重新运行启动器。\n", state.c_str());
            return 4;
        }
    }

    if (license_text.empty()) {
        std::printf("\n等待超时（%d 分钟）。请重新运行启动器。\n", config.timeoutMinutes);
        return 4;
    }

    // 6. 落盘并校验
    if (!write_all(config.licensePath, license_text)) {
        std::printf("\n错误：写入 license 失败：%ls\n", config.licensePath.c_str());
        return 5;
    }
    std::printf("\nlicense 已保存：%ls\n", config.licensePath.c_str());

    const CheckResult final_check = check_license(config.licensePath);
    if (final_check.event != LICENSE_OK) {
        std::printf("错误：license 校验失败：%s\n", event_name(final_check.event));
        return 6;
    }
    std::printf("授权成功，到期日: %s，剩余 %u 天\n", final_check.info.expiry_date,
                static_cast<unsigned>(final_check.info.days_left));
    print_modules(config.licensePath);

    if (!config.noLaunch && !launch_app(config.appPath)) {
        return 5;
    }
    return 0;
}
