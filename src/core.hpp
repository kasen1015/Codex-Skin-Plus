#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#include <iphlpapi.h>
#include <tlhelp32.h>
#include <appmodel.h>
#include <shellapi.h>
#include <functional>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <thread>
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <algorithm>
#include <cmath>
#include "json.hpp"
#include "payload.hpp"

using Json = nlohmann::json;
namespace fs = std::filesystem;

enum class ConnectionPhase { Ready, Connecting, Waiting, Applied, Error, Restored };
// 由 Qt 主线程注册；工作线程通过排队通知更新界面。
inline std::function<void(const std::string&, ConnectionPhase)> statusCallback;
inline std::function<void()> finishedCallback;
inline std::atomic<bool> stopping{false}, active{false}, restoreRequested{false};
inline std::thread worker;
inline fs::path toolDirectory;

/// <summary>将系统返回的 UTF-16 路径转换为 UTF-8，用于调试协议和日志。</summary>
static std::string Utf8(const std::wstring& value) {
    int size = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    std::string result(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
    return result;
}

/// <summary>将协议及配置中的 UTF-8 文本转换成 Windows 界面使用的文本。</summary>
static std::wstring Wide(const std::string& value) {
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (!size && !value.empty()) throw std::runtime_error("收到无法识别的 UTF-8 文本");
    std::wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size);
    return result;
}

static std::runtime_error SystemError(const char* operation) {
    return std::runtime_error(std::string(operation) + "，系统错误码 " + std::to_string(GetLastError()));
}

/// <summary>工作线程仅发送状态副本，界面更新与内存释放都在主线程完成。</summary>
static void Report(const std::string& text, ConnectionPhase phase = ConnectionPhase::Ready) {
    if (statusCallback) statusCallback(text, phase);
    std::ofstream log(toolDirectory / L"连接日志.txt", std::ios::app | std::ios::binary);
    SYSTEMTIME time; GetLocalTime(&time);
    log << time.wHour << ':' << time.wMinute << ':' << time.wSecond << " " << text << "\r\n";
}

/// <summary>保证 HTTP 和 WebSocket 的系统句柄按创建顺序释放。</summary>
class HttpHandle {
    HINTERNET value = nullptr;
public:
    explicit HttpHandle(HINTERNET handle = nullptr) : value(handle) {}
    ~HttpHandle() { if (value) WinHttpCloseHandle(value); }
    HttpHandle(const HttpHandle&) = delete;
    HttpHandle& operator=(const HttpHandle&) = delete;
    operator HINTERNET() const { return value; }
    void Reset(HINTERNET handle) { if (value) WinHttpCloseHandle(value); value = handle; }
};

/// <summary>仅通过 IPv4 回环地址连接指定调试端口，使用有限的连接与接收等待时间。</summary>
class DebugHttp {
    HttpHandle session, connection;
public:
    explicit DebugHttp(int port) {
        session.Reset(WinHttpOpen(L"CodexNativePetStyle/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
        if (!session) throw SystemError("创建调试连接失败");
        WinHttpSetTimeouts(session, 1800, 1800, 1800, 1800);
        connection.Reset(WinHttpConnect(session, L"127.0.0.1", static_cast<INTERNET_PORT>(port), 0));
        if (!connection) throw SystemError("连接本机调试端口失败");
    }

    Json Get(const wchar_t* path) {
        HttpHandle request(WinHttpOpenRequest(connection, L"GET", path, nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES, 0));
        if (!request || !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request, nullptr))
            throw SystemError("读取调试接口失败");
        DWORD status = 0, bytes = sizeof(status);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &bytes, WINHTTP_NO_HEADER_INDEX);
        if (status != 200) throw std::runtime_error("调试接口返回状态 " + std::to_string(status));
        std::string body;
        for (;;) {
            char buffer[8192]; DWORD read = 0;
            if (!WinHttpReadData(request, buffer, sizeof(buffer), &read)) throw SystemError("接收调试响应失败");
            if (!read) break;
            body.append(buffer, read);
            if (body.size() > 2 * 1024 * 1024) throw std::runtime_error("调试接口响应过大");
        }
        return Json::parse(body);
    }

    HINTERNET Upgrade(const std::wstring& path) {
        HttpHandle request(WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES, 0));
        if (!request || !WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) ||
            !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(request, nullptr)) throw SystemError("调试通道握手失败");
        DWORD status = 0, bytes = sizeof(status);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &bytes, WINHTTP_NO_HEADER_INDEX);
        if (status != 101) throw std::runtime_error("调试通道没有接受 WebSocket 连接，状态 " + std::to_string(status));
        HINTERNET socket = WinHttpWebSocketCompleteUpgrade(request, 0);
        if (!socket) throw SystemError("建立调试通道失败");
        return socket;
    }
};

/// <summary>校验调试目标为当前端口的本机页面，拒绝接口返回的其他主机或浏览器级通道。</summary>
static std::wstring PageSocketPath(const std::string& url, int port) {
    std::string prefix = "ws://127.0.0.1:" + std::to_string(port) + "/devtools/page/";
    std::string alternate = "ws://localhost:" + std::to_string(port) + "/devtools/page/";
    size_t start = url.rfind(prefix, 0) == 0 ? prefix.size() : url.rfind(alternate, 0) == 0 ? alternate.size() : 0;
    if (!start || start == url.size()) throw std::runtime_error("调试页面地址超出当前本机端口");
    std::string id = url.substr(start);
    if (id.size() > 200 || id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") != std::string::npos)
        throw std::runtime_error("调试页面标识格式异常");
    return L"/devtools/page/" + Wide(id);
}

/// <summary>按请求编号接收调试响应，忽略事件通知，页面重建时由外层重新连接。</summary>
class PageSession {
    DebugHttp transport;
    HttpHandle socket;
    unsigned sequence = 0;
public:
    std::string earlyScript;
    std::string earlySource;
    bool pet = false;
    PageSession(int port, const std::string& url) : transport(port) {
        socket.Reset(transport.Upgrade(PageSocketPath(url, port)));
        Send("Runtime.enable", Json::object());
    }
    Json Send(const std::string& method, const Json& parameters) {
        unsigned id = ++sequence;
        std::string request = Json{{"id", id}, {"method", method}, {"params", parameters}}.dump();
        DWORD error = WinHttpWebSocketSend(socket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
            request.data(), static_cast<DWORD>(request.size()));
        if (error) throw std::runtime_error("发送调试指令失败，错误码 " + std::to_string(error));
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(6);
        std::string message;
        while (std::chrono::steady_clock::now() < deadline) {
            char buffer[16384]; DWORD bytes = 0; WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
            error = WinHttpWebSocketReceive(socket, buffer, sizeof(buffer), &bytes, &type);
            if (error) throw std::runtime_error("接收调试指令失败，错误码 " + std::to_string(error));
            if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) throw std::runtime_error("桌宠调试通道已关闭");
            message.append(buffer, bytes);
            if (message.size() > 2 * 1024 * 1024) throw std::runtime_error("调试消息过大");
            if (type == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE) continue;
            if (type != WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) throw std::runtime_error("收到不支持的调试消息类型");
            Json result = Json::parse(message); message.clear();
            if (result.value("id", 0U) != id) continue;
            if (result.contains("error")) throw std::runtime_error("客户端拒绝调试指令 " + method + "，" + result["error"].value("message", "未知原因"));
            return result.value("result", Json::object());
        }
        throw std::runtime_error("等待调试响应超时");
    }
    Json Evaluate(const std::string& script) {
        Json result = Send("Runtime.evaluate", {{"expression", script}, {"returnByValue", true}, {"awaitPromise", false}});
        if (result.contains("exceptionDetails")) {
            const Json& details = result["exceptionDetails"];
            std::string reason = details.value("text", "未知原因");
            if (details.contains("exception") && details["exception"].is_object())
                reason = details["exception"].value("description", reason);
            throw std::runtime_error("桌宠页面执行样式脚本失败：" + reason);
        }
        return result.value("result", Json::object()).value("value", Json::object());
    }
    void Restore() {
        if (!pet) return;
        if (!earlyScript.empty()) {
            Send("Page.removeScriptToEvaluateOnNewDocument", {{"identifier", earlyScript}});
            earlyScript.clear();
        }
        Evaluate(std::string(InjectionFunction) + "('', '', true)");
    }
};

/// <summary>通过系统包 API 查找当前注册的 Codex 商店版，避免把版本号写死在路径中。</summary>
static fs::path CodexExecutable() {
    UINT32 count = 0, length = 0;
    LONG result = GetPackagesByPackageFamily(L"OpenAI.Codex_2p2nqsd0c76g0", &count, nullptr, &length, nullptr);
    if (result != ERROR_INSUFFICIENT_BUFFER) throw std::runtime_error("未找到已安装的 Codex 商店版");
    std::vector<PWSTR> names(count); std::vector<wchar_t> buffer(length);
    result = GetPackagesByPackageFamily(L"OpenAI.Codex_2p2nqsd0c76g0", &count, names.data(), &length, buffer.data());
    if (result != ERROR_SUCCESS) throw std::runtime_error("读取 Codex 安装信息失败");
    fs::path executable;
    for (UINT32 index = 0; index < count; ++index) {
        UINT32 size = 0;
        if (GetPackagePathByFullName(names[index], &size, nullptr) != ERROR_INSUFFICIENT_BUFFER) continue;
        std::vector<wchar_t> path(size);
        if (GetPackagePathByFullName(names[index], &size, path.data()) != ERROR_SUCCESS) continue;
        fs::path candidate = fs::path(path.data()) / L"app" / L"ChatGPT.exe";
        if (fs::is_regular_file(candidate)) executable = candidate;
    }
    if (executable.empty()) throw std::runtime_error("Codex 安装信息存在，但找不到启动程序");
    return executable;
}

static bool SamePath(const fs::path& left, const fs::path& right) {
    return _wcsicmp(left.lexically_normal().c_str(), right.lexically_normal().c_str()) == 0;
}

static fs::path ProcessPath(DWORD id) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
    if (!process) return {};
    wchar_t path[32768]; DWORD length = 32768;
    bool ok = QueryFullProcessImageNameW(process, 0, path, &length) != FALSE;
    CloseHandle(process);
    return ok ? fs::path(std::wstring(path, length)) : fs::path();
}

/// <summary>确认调试端口由本次注册的 Codex 持有，并且只监听回环地址。</summary>
static bool PortOwnedByCodex(int port, const fs::path& executable) {
    ULONG size = 0;
    GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
    std::vector<unsigned char> buffer(size);
    if (GetExtendedTcpTable(buffer.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0) != NO_ERROR)
        throw std::runtime_error("读取调试端口所属进程失败");
    auto table = reinterpret_cast<MIB_TCPTABLE_OWNER_PID*>(buffer.data());
    bool matched = false;
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        const auto& row = table->table[i];
        if (ntohs(static_cast<u_short>(row.dwLocalPort)) != port) continue;
        if (row.dwLocalAddr != htonl(INADDR_LOOPBACK) || !SamePath(ProcessPath(row.dwOwningPid), executable))
            throw std::runtime_error("调试端口被其他进程占用，或没有限定本机访问");
        matched = true;
    }
    return matched;
}

static bool CodexRunning(const fs::path& executable) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) throw SystemError("读取进程列表失败");
    PROCESSENTRY32W row{}; row.dwSize = sizeof(row);
    bool found = false;
    if (Process32FirstW(snapshot, &row)) do {
        if (_wcsicmp(row.szExeFile, L"ChatGPT.exe") == 0 && SamePath(ProcessPath(row.th32ProcessID), executable)) { found = true; break; }
    } while (Process32NextW(snapshot, &row));
    CloseHandle(snapshot); return found;
}

/// <summary>只有用户按下启动按钮且 Codex 已退出时才启动，保留当前配置目录之外的独立调试浏览器资料。</summary>
static void LaunchCodex(const fs::path& executable, int port) {
    wchar_t local[32768]; DWORD count = GetEnvironmentVariableW(L"LOCALAPPDATA", local, 32768);
    if (!count || count >= 32768) throw std::runtime_error("找不到 Windows 本地应用数据目录");
    fs::path profile = fs::path(local) / L"CodexNativePetStyle" / L"profile";
    fs::create_directories(profile);
    std::wstring command = L"\"" + executable.wstring() + L"\" --remote-debugging-address=127.0.0.1 --remote-debugging-port=" +
        std::to_wstring(port) + L" --user-data-dir=\"" + profile.wstring() + L"\"";
    STARTUPINFOW startup{}; startup.cb = sizeof(startup); PROCESS_INFORMATION process{};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
        executable.parent_path().c_str(), &startup, &process)) throw SystemError("启动 Codex 失败");
    CloseHandle(process.hThread); CloseHandle(process.hProcess);
}

/// <summary>限制颜色为六位十六进制，避免配置值意外成为任意样式声明。</summary>
static std::string Color(const Json& config, const char* key, const char* fallback) {
    std::string color = config.value(key, std::string(fallback));
    if (color.size() != 7 || color[0] != '#' || color.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos)
        throw std::runtime_error(std::string("配置中的颜色格式不正确：") + key);
    return color;
}

static double Number(const Json& config, const char* key, double fallback, double minimum, double maximum) {
    double number = config.value(key, fallback);
    if (!std::isfinite(number) || number < minimum || number > maximum)
        throw std::runtime_error(std::string("配置值超出范围：") + key);
    return number;
}

static std::string Rgb(const std::string& hex) {
    return std::to_string(std::stoi(hex.substr(1, 2), nullptr, 16)) + " " +
        std::to_string(std::stoi(hex.substr(3, 2), nullptr, 16)) + " " +
        std::to_string(std::stoi(hex.substr(5, 2), nullptr, 16));
}

/// <summary>从明确的本地配置生成原卡片样式，字体、宽度和透明度只影响带桌宠标记的元素。</summary>
static std::string MakeCss(const Json& config, bool probe) {
    if (probe) return "[data-avatar-overlay-material-variant=activity]{outline:2px solid #AFF8DB!important;outline-offset:-2px!important}";
    double width = Number(config, "width", 220, 180, 400), radius = Number(config, "radius", 18, 4, 36);
    double opacity = Number(config, "opacity", .34, .1, 1), blur = Number(config, "blur", 12, 0, 24);
    double font = Number(config, "titleFontSize", 13, 12, 20), subtitle = Number(config, "subtitleFontSize", 12, 12, 18);
    std::string background = Rgb(Color(config, "backgroundColor", "#52635B"));
    std::string start = Color(config, "titleStartColor", "#AFF8DB"), end = Color(config, "titleEndColor", "#FFE19F");
    std::string body = Color(config, "subtitleColor", "#EDF1E9");
    std::ostringstream css;
    const std::string scope = "html[data-codex-native-pet-style=glass] ";
    css << scope << "[data-avatar-overlay-material-variant=activity]{background:linear-gradient(130deg,rgb(" << background << " / " << opacity << "),rgb(" << background << " / " << opacity * .78 << "))!important;"
        << "backdrop-filter:blur(" << blur << "px) saturate(115%);--avatar-overlay-native-corner-radius:" << radius << "px;border-radius:" << radius << "px!important;"
        << "box-shadow:inset 0 1px 0 #ffffff38,0 3px 10px #091c1620!important;border-color:#e9f6e166!important;}"
        << scope << "[data-avatar-overlay-material-variant=activity]:after{border-color:#e9f6e155!important;border-radius:inherit!important;}"
        // 原生状态切换可能新增自行设色的文字子节点，内容区先提供配色回退，标题和副标题再分别继承。
        << scope << "[data-avatar-overlay-activity-content]{color:" << start << "!important;--color-text:" << start << ";--color-text-secondary:" << body << ";}"
        << scope << "[data-avatar-overlay-activity-text=title]{font-size:" << font << "px!important;line-height:1.4!important;color:" << start << "!important;"
        << "background:linear-gradient(100deg," << start << "," << end << ")!important;background-clip:text!important;-webkit-text-fill-color:transparent!important;filter:drop-shadow(0 1px 1px #14211ccc);}"
        << scope << "[data-avatar-overlay-activity-text=title] :where(span,strong,b,em,i,a,code){color:inherit!important;-webkit-text-fill-color:inherit!important;}"
        << scope << "[data-avatar-overlay-activity-text=subtitle]{font-size:" << subtitle << "px!important;color:" << body << "!important;--color-text:" << body << ";--color-text-secondary:" << body << ";--shimmer-text-secondary:" << body << "!important;text-shadow:0 1px 2px #14211ccc;}"
        << scope << "[data-avatar-overlay-activity-text=subtitle]:not([data-avatar-overlay-loading]){-webkit-text-fill-color:currentColor!important;}"
        << scope << "[data-avatar-overlay-activity-text=subtitle][data-avatar-overlay-loading]{-webkit-text-fill-color:transparent!important;background-color:" << body << "!important;}"
        << scope << "[data-avatar-overlay-activity-text=subtitle] :where(span,strong,b,em,i,a,code){color:inherit!important;-webkit-text-fill-color:inherit!important;}";
    if (config.value("resizeWidth", false)) {
        // 仅在普通卡片状态缩窄。确认或输入区域需要按其实际内容布局。
        std::string safe = scope + "[data-avatar-overlay-size=notification-tray]:not(:has([data-avatar-overlay-waiting-request],[data-avatar-overlay-compact-waiting-request],textarea,input))";
        css << safe << "{width:" << width << "px!important;max-width:" << width << "px!important;margin-left:auto!important;margin-right:0!important;--codex-native-pet-align:1;translate:var(--codex-native-pet-offset,0px) 0!important;}"
            << safe << " [data-avatar-overlay-size=notification-tray-list],"
            << safe << " [data-avatar-overlay-size=notification-stack-visible-layout],"
            << safe << " [data-avatar-overlay-size=notification-stack-backing-layout],"
            << safe << " [data-avatar-overlay-measure=notification-tray-row],"
            << safe << " [data-avatar-overlay-activity-stack-item]," << safe << " [data-avatar-overlay-material-variant=activity]{max-width:" << width << "px!important;width:" << width << "px!important;box-sizing:border-box;}";
    }
    // 高对比度使用原生最早层的强制规则，避免透明填充覆盖系统文字色。
    css << "@media(forced-colors:active){@layer properties{" << scope << "[data-avatar-overlay-activity-content],"
        << scope << "[data-avatar-overlay-activity-text]," << scope << "[data-avatar-overlay-activity-text] :where(span,strong,b,em,i,a,code)"
        << "{color:CanvasText!important;-webkit-text-fill-color:CanvasText!important;background:none!important;filter:none!important;}}}";
    return css.str();
}

static Json ReadConfig() {
    std::ifstream input(toolDirectory / L"样式配置.json", std::ios::binary);
    if (!input) throw std::runtime_error("找不到旁边的样式配置.json");
    Json config = Json::parse(input);
    if (!config.is_object()) throw std::runtime_error("样式配置必须是 JSON 对象");
    return config;
}

#include "preset_store.hpp"

/// <summary>连接原桌宠页面并回读实际样式，验证模式和玻璃模式共用同一条协议路径。</summary>
static void Run(bool probe) {
    std::map<std::string, std::unique_ptr<PageSession>> pages;
    std::string lastStatus, lastConfiguration;
    auto reportChanged = [&](const std::string& text, ConnectionPhase phase) { if (text != lastStatus) { Report(text, phase); lastStatus = text; } };
    try {
        Json config = ReadConfig(); MakeCss(config, probe);
        int port = static_cast<int>(Number(config, "port", 9336, 1024, 65535));
        fs::path executable = CodexExecutable();
        if (!PortOwnedByCodex(port, executable)) {
            if (CodexRunning(executable)) throw std::runtime_error("Codex 当前没有开放调试端口。请先退出 Codex，再回来点击“连接并应用”。工具会自动重新启动 Codex。");
            Report("正在启动 Codex，并等待连接……", ConnectionPhase::Connecting);
            LaunchCodex(executable, port);
            auto until = std::chrono::steady_clock::now() + std::chrono::seconds(25);
            bool ready = false;
            while (!stopping && std::chrono::steady_clock::now() < until) {
                if (PortOwnedByCodex(port, executable)) { ready = true; break; }
                std::this_thread::sleep_for(std::chrono::milliseconds(300));
            }
            if (!ready) throw std::runtime_error(stopping ? "已取消等待调试端口。" : "Codex 没有开放调试端口。当前版本可能忽略此启动参数。未修改客户端文件；可以正常使用 Codex。详细信息见连接日志。");
        }
        DebugHttp http(port);
        Json version = http.Get(L"/json/version");
        std::string identity = version.value("webSocketDebuggerUrl", "");
        if (identity.empty()) throw std::runtime_error("调试接口没有返回浏览器身份");
        Report("已连接 Codex，正在自动识别桌宠和任务卡片……", ConnectionPhase::Waiting);
        while (!stopping && !restoreRequested) {
            if (!PortOwnedByCodex(port, executable)) throw std::runtime_error("Codex 调试端口已关闭，请重新连接。");
            if (http.Get(L"/json/version").value("webSocketDebuggerUrl", "") != identity)
                throw std::runtime_error("Codex 已重新启动，请重新连接当前实例。");
            config = ReadConfig();
            std::string css = MakeCss(config, probe), mode = probe ? "probe" : "glass";
            std::string script = std::string(InjectionFunction) + "(" + Json(css).dump() + "," + Json(mode).dump() + ",false)";
            if (script != lastConfiguration) { lastStatus.clear(); lastConfiguration = script; }
            Json targets = http.Get(L"/json/list");
            if (!targets.is_array()) throw std::runtime_error("客户端返回的页面列表格式异常");
            std::vector<std::string> alive;
            bool surface = false, applied = false;
            int count = 0; std::string widths, edgeErrors;
            std::string pageError;
            for (const Json& target : targets) {
                if (stopping || restoreRequested) break;
                if (target.value("type", "") != "page" || target.value("url", "").rfind("app://", 0) != 0) continue;
                std::string id = target.value("id", "");
                if (id.empty() || !target.contains("webSocketDebuggerUrl")) continue;
                alive.push_back(id);
                try {
                    auto& page = pages[id];
                    if (!page) page = std::make_unique<PageSession>(port, target["webSocketDebuggerUrl"].get<std::string>());
                    Json result = page->Evaluate(script);
                    if (!result.value("surface", false)) continue;
                    page->pet = true; surface = true;
                    // 页面刷新会丢掉样式，保留一次早期加载脚本，并在配置变化时替换它。
                    if (page->earlySource != script) {
                        if (!page->earlyScript.empty()) page->Send("Page.removeScriptToEvaluateOnNewDocument", {{"identifier", page->earlyScript}});
                        page->earlyScript.clear();
                        try {
                            page->earlyScript = page->Send("Page.addScriptToEvaluateOnNewDocument", {{"source", script}}).value("identifier", "");
                            page->earlySource = script;
                        } catch (const std::exception&) { /* 部分运行层不提供早期脚本，下一轮仍会重新确认样式。 */ }
                    }
                    count += result.value("count", 0);
                    applied = applied || result.value("applied", false);
                    if (result.contains("widths")) widths = result["widths"].dump();
                    if (result.contains("rightEdgeErrors")) edgeErrors = result["rightEdgeErrors"].dump();
                } catch (const std::exception& error) {
                    auto failed = pages.find(id);
                    if (failed != pages.end() && failed->second) try { failed->second->Restore(); } catch (...) { }
                    pages.erase(id); pageError = error.what();
                }
            }
            for (auto it = pages.begin(); it != pages.end();) {
                if (std::find(alive.begin(), alive.end(), it->first) == alive.end()) it = pages.erase(it);
                else ++it;
            }
            if (applied) reportChanged(std::string(probe ? "原卡片描边验证已生效。" : "原卡片玻璃样式已生效。") + "检测到 " + std::to_string(count) + " 张任务卡片，实际宽度 " + widths + " 像素。" + ((!probe && config.value("resizeWidth", false)) ? "右侧对齐偏差 " + edgeErrors + " 像素。" : "") + "", ConnectionPhase::Applied);
            else if (surface && count) reportChanged("已找到任务卡片，但样式校验未通过，请查看连接日志。", ConnectionPhase::Error);
            else if (surface) reportChanged("已找到桌宠，等待任务卡片出现……", ConnectionPhase::Waiting);
            else if (!pageError.empty()) reportChanged("桌宠页面访问失败：" + pageError, ConnectionPhase::Error);
            else reportChanged("已连接 Codex，请在 Codex 中打开桌宠。", ConnectionPhase::Waiting);
            for (int i = 0; i < 10 && !stopping && !restoreRequested; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    } catch (const std::exception& error) {
        Report(std::string("连接未完成：") + error.what(), ConnectionPhase::Error);
    }
    bool restored = true;
    for (auto& [id, page] : pages) try { page->Restore(); } catch (const std::exception&) { restored = false; }
    if (!restored) Report("部分页面没有响应恢复，刷新或重开 Codex 可恢复原样。", ConnectionPhase::Error);
    else if (restoreRequested) Report("已恢复原样，可以调整后重新连接。", ConnectionPhase::Restored);
    active = false;
    if (finishedCallback) finishedCallback();
}

