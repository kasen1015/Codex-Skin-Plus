#include "host_engine.hpp"
#include <iostream>

namespace {
constexpr UINT HostTrayMessage = WM_APP + 1;
constexpr UINT HostShowMessage = WM_APP + 2;
constexpr UINT HostExitMessage = WM_APP + 3;
constexpr UINT OpenSettings = 101, RestoreTheme = 102, RestorePet = 103, ExitHost = 104;
HWND hostWindow = nullptr;
AppearanceEngine* hostEngine = nullptr;
fs::path hostDirectory, settingsDirectory;
bool noUi = false;
NOTIFYICONDATAW tray{};

/// <summary>给当前账户授予访问权限，禁止其他普通账户连接管道或唤起测试实例。</summary>
class UserSecurity {
    PSECURITY_DESCRIPTOR descriptor_ = nullptr;
public:
    SECURITY_ATTRIBUTES attributes{};
    UserSecurity() {
        std::wstring dacl = L"D:P(A;;GA;;;" + HostUserSid() + L")";
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(dacl.c_str(), SDDL_REVISION_1, &descriptor_, nullptr))
            throw std::runtime_error("创建当前账户专用通信权限失败");
        attributes.nLength = sizeof(attributes); attributes.lpSecurityDescriptor = descriptor_;
    }
    ~UserSecurity() { if (descriptor_) LocalFree(descriptor_); }
};

/// <summary>正确引用带空格或末尾反斜杠的 Windows 命令参数。</summary>
std::wstring QuoteArgument(const std::wstring& text) {
    std::wstring quoted = L"\""; size_t slashes = 0;
    for (wchar_t character : text) {
        if (character == L'\\') { ++slashes; continue; }
        if (character == L'\"') quoted.append(slashes * 2 + 1, L'\\');
        else quoted.append(slashes, L'\\');
        quoted += character; slashes = 0;
    }
    quoted.append(slashes * 2, L'\\'); return quoted + L'\"';
}

/// <summary>先唤回已有设置窗口，否则独立启动 Qt 设置程序；后台本身不加载 Qt。</summary>
void ShowSettings() {
    if (!HostIpcTestId.empty()) return;
    NativeHandle existing(OpenEventW(EVENT_MODIFY_STATE, FALSE, HostUiShowEventName().c_str()));
    if (existing.valid()) { SetEvent(existing); return; }
    fs::path executable = hostDirectory / L"CodexPetStyle.exe";
    std::wstring command = QuoteArgument(executable.wstring()) + L" --data-dir " + QuoteArgument(settingsDirectory.wstring());
    if (!HostIpcTestId.empty()) command += L" --test-id " + QuoteArgument(HostIpcTestId);
    STARTUPINFOW startup{}; startup.cb = sizeof(startup); PROCESS_INFORMATION process{};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, hostDirectory.c_str(), &startup, &process)) {
        Report("启动设置窗口失败，系统错误码 " + std::to_string(GetLastError()));
        MessageBoxW(hostWindow, L"无法启动设置窗口，请确认同目录保留了 CodexPetStyle.exe 和界面运行库。", L"Codex-Skin-Plus", MB_OK | MB_ICONERROR);
        return;
    }
    CloseHandle(process.hThread); CloseHandle(process.hProcess);
}

/// <summary>托盘保留常用入口，退出统一经过后台恢复流程。</summary>
LRESULT CALLBACK HostWindowProcedure(HWND window, UINT message, WPARAM first, LPARAM second) {
    if (message == HostShowMessage) { ShowSettings(); return 0; }
    if (message == HostExitMessage || message == WM_CLOSE) { DestroyWindow(window); return 0; }
    if (message == HostTrayMessage) {
        if (LOWORD(second) == WM_LBUTTONDBLCLK || LOWORD(second) == NIN_SELECT) ShowSettings();
        else if (LOWORD(second) == WM_RBUTTONUP || LOWORD(second) == WM_CONTEXTMENU) {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, OpenSettings, L"打开设置");
            AppendMenuW(menu, MF_STRING, RestoreTheme, L"恢复主题");
            AppendMenuW(menu, MF_STRING, RestorePet, L"恢复气泡");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, ExitHost, L"退出");
            POINT point{}; GetCursorPos(&point); SetForegroundWindow(window);
            UINT selected = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, window, nullptr);
            DestroyMenu(menu); PostMessageW(window, WM_NULL, 0, 0);
            if (selected == OpenSettings) ShowSettings();
            else if (selected == ExitHost) DestroyWindow(window);
            else if (hostEngine && selected == RestoreTheme) hostEngine->Request({{"command", "restoreTheme"}});
            else if (hostEngine && selected == RestorePet) hostEngine->Request({{"command", "restorePet"}});
        }
        return 0;
    }
    static UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    if (message == taskbarCreated && HostIpcTestId.empty()) { Shell_NotifyIconW(NIM_ADD, &tray); return 0; }
    if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(window, message, first, second);
}

/// <summary>串行处理短小的本机请求，每个客户有期限，响应完成后才触发退出。</summary>
void ServePipe(HANDLE stopEvent, const SECURITY_ATTRIBUTES& security) {
    while (WaitForSingleObject(stopEvent, 0) != WAIT_OBJECT_0) {
        NativeHandle pipe(CreateNamedPipeW(HostPipeName().c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
            HostMaximumMessage, HostMaximumMessage, 2000, const_cast<SECURITY_ATTRIBUTES*>(&security)));
        if (!pipe.valid()) { Report("创建后台通信管道失败，系统错误码 " + std::to_string(GetLastError())); break; }
        NativeHandle connected(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        OVERLAPPED pending{}; pending.hEvent = connected;
        BOOL ready = ConnectNamedPipe(pipe, &pending);
        DWORD error = ready ? ERROR_SUCCESS : GetLastError();
        if (error == ERROR_IO_PENDING) {
            HANDLE waits[]{stopEvent, connected};
            if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) {
                CancelIoEx(pipe, &pending); DWORD bytes = 0; GetOverlappedResult(pipe, &pending, &bytes, TRUE); break;
            }
            DWORD bytes = 0;
            if (!GetOverlappedResult(pipe, &pending, &bytes, FALSE)) continue;
        } else if (error != ERROR_SUCCESS && error != ERROR_PIPE_CONNECTED) continue;
        std::string command;
        try {
            ULONGLONG deadline = GetTickCount64() + 2000;
            Json request = HostPipeRead(pipe, deadline);
            command = request.value("command", request.value("action", ""));
            Json response = hostEngine->Request(request);
            HostPipeWrite(pipe, response, deadline);
            try { unsigned char received = 0; HostPipeTransfer(pipe, &received, 1, false, deadline); } catch (...) { }
        } catch (const std::exception& failure) {
            try {
                ULONGLONG deadline = GetTickCount64() + 250;
                HostPipeWrite(pipe, {{"ok", false}, {"message", failure.what()}, {"state", hostEngine->State()}}, deadline);
                unsigned char received = 0; HostPipeTransfer(pipe, &received, 1, false, deadline);
            } catch (...) { }
        }
        // 读写都已完成，不调用可被恶意客户端无限拖住的 FlushFileBuffers。
        DisconnectNamedPipe(pipe);
        if (command == "show") PostMessageW(hostWindow, HostShowMessage, 0, 0);
        if (command == "exit") PostMessageW(hostWindow, HostExitMessage, 0, 0);
    }
}

/// <summary>GUI 子系统命令行仍以 UTF-8 向调用方提供可直接解析的 JSON。</summary>
void PrintResponse(const Json& response) {
    std::string line = response.dump() + "\n";
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (output && output != INVALID_HANDLE_VALUE) { DWORD bytes = 0; WriteFile(output, line.data(), static_cast<DWORD>(line.size()), &bytes, nullptr); }
}
}

/// <summary>纯 Win32 常驻入口，仅在用户打开设置时才启动独立的 Qt 进程。</summary>
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    try {
        int count = 0; LPWSTR* rawArguments = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!rawArguments) throw std::runtime_error("读取后台启动参数失败");
        std::vector<std::wstring> arguments(rawArguments, rawArguments + count); LocalFree(rawArguments);
        std::string command;
        wchar_t appData[32768]; DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", appData, 32768);
        if (!size || size >= 32768) throw std::runtime_error("读取用户设置目录失败");
        settingsDirectory = fs::path(appData) / L"CodexPetStyle" / L"settings";
        for (size_t i = 1; i < arguments.size(); ++i) {
            const std::wstring& argument = arguments[i];
            if (argument == L"--no-ui") noUi = true;
            else if (argument == L"--data-dir" || argument == L"--command" || argument == L"--test-id") {
                if (i + 1 >= arguments.size() || arguments[i + 1].empty()) throw std::runtime_error("后台启动参数缺少值");
                const std::wstring& value = arguments[++i];
                if (argument == L"--data-dir") settingsDirectory = fs::absolute(fs::path(value));
                else if (argument == L"--command") command = Utf8(value);
                else {
                    if (value.size() > 48 || value.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != std::wstring::npos)
                        throw std::runtime_error("测试标识仅允许 1 至 48 位 ASCII 字母、数字、横线和下划线");
                    HostIpcTestId = value;
                }
            } else throw std::runtime_error("无法识别的后台启动参数");
        }
        if (!command.empty()) {
            Json response = HostRequest(Json::parse(command)); PrintResponse(response); return response.value("ok", false) ? 0 : 2;
        }
        UserSecurity security;
        NativeHandle mutex(CreateMutexW(&security.attributes, FALSE, HostMutexName().c_str()));
        bool existing = GetLastError() == ERROR_ALREADY_EXISTS;
        if (!mutex.valid()) throw std::runtime_error("创建后台单例标识失败");
        if (existing) {
            try { HostRequest({{"command", "show"}}); }
            catch (...) { NativeHandle event(OpenEventW(EVENT_MODIFY_STATE, FALSE, HostShowEventName().c_str())); if (event.valid()) SetEvent(event); }
            return 0;
        }
        fs::create_directories(settingsDirectory); toolDirectory = settingsDirectory;
        wchar_t executable[32768]; DWORD length = GetModuleFileNameW(nullptr, executable, 32768);
        if (!length || length >= 32768) throw std::runtime_error("读取后台程序目录失败");
        hostDirectory = fs::path(std::wstring(executable, length)).parent_path();
        NativeHandle showEvent(CreateEventW(&security.attributes, FALSE, FALSE, HostShowEventName().c_str()));
        NativeHandle stopEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!showEvent.valid() || !stopEvent.valid()) throw std::runtime_error("创建后台等待事件失败");
        WNDCLASSW windowClass{}; windowClass.lpfnWndProc = HostWindowProcedure; windowClass.hInstance = instance;
        windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
        windowClass.lpszClassName = L"CodexAppearanceHostWindow";
        if (!RegisterClassW(&windowClass)) throw std::runtime_error("注册后台窗口失败");
        hostWindow = CreateWindowExW(0, windowClass.lpszClassName, L"Codex-Skin-Plus后台", 0, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
        if (!hostWindow) throw std::runtime_error("创建后台窗口失败");
        AppearanceEngine engine(settingsDirectory); hostEngine = &engine;
        std::thread pipeThread([&] { ServePipe(stopEvent, security.attributes); });
        if (HostIpcTestId.empty()) {
            tray.cbSize = sizeof(tray); tray.hWnd = hostWindow; tray.uID = 1;
            tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP; tray.uCallbackMessage = HostTrayMessage;
            tray.hIcon = windowClass.hIcon; lstrcpynW(tray.szTip, L"Codex-Skin-Plus", 128);
            Shell_NotifyIconW(NIM_ADD, &tray);
            if (!noUi) ShowSettings();
        }
        bool running = true;
        while (running) {
            HANDLE wakeEvent = showEvent;
            DWORD result = MsgWaitForMultipleObjects(1, &wakeEvent, FALSE, INFINITE, QS_ALLINPUT);
            if (result == WAIT_OBJECT_0) ShowSettings();
            else if (result == WAIT_OBJECT_0 + 1) {
                MSG message{};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                    if (message.message == WM_QUIT) { running = false; break; }
                    TranslateMessage(&message); DispatchMessageW(&message);
                }
            } else running = false;
        }
        SetEvent(stopEvent); if (pipeThread.joinable()) pipeThread.join();
        engine.Stop(); hostEngine = nullptr;
        if (HostIpcTestId.empty()) Shell_NotifyIconW(NIM_DELETE, &tray);
        return 0;
    } catch (const std::exception& error) {
        PrintResponse({{"ok", false}, {"message", error.what()}, {"state", Json::object()}});
        return 1;
    }
}
