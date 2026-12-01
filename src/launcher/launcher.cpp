#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <sddl.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "bundle_info.hpp"

namespace fs = std::filesystem;

/// <summary>管理启动器使用的系统句柄，解压或启动失败时也能正常释放。</summary>
struct NativeHandle {
    HANDLE value = nullptr;
    explicit NativeHandle(HANDLE handle = nullptr) : value(handle) {}
    ~NativeHandle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    NativeHandle(const NativeHandle&) = delete;
    NativeHandle& operator=(const NativeHandle&) = delete;
};

/// <summary>给 Windows 原生进程参数中的路径加引号，不经过命令解释器。</summary>
static std::wstring Quoted(const fs::path& value) {
    return L"\"" + value.wstring() + L"\"";
}

/// <summary>读取进程实际账户标识，避免把其他账户的同名程序当作当前后台。</summary>
static std::vector<unsigned char> ProcessUser(HANDLE process) {
    HANDLE rawToken = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &rawToken)) return {};
    NativeHandle token(rawToken);
    DWORD size = 0;
    GetTokenInformation(token.value, TokenUser, nullptr, 0, &size);
    if (!size) return {};
    std::vector<unsigned char> user(size);
    if (!GetTokenInformation(token.value, TokenUser, user.data(), size, &size)) return {};
    return user;
}

/// <summary>从正式管道取得准确的后台进程，再核对账户、会话和真实路径；隔离测试实例不会误入。</summary>
static fs::path ExistingHostExecutable() {
    auto currentUser = ProcessUser(GetCurrentProcess());
    if (currentUser.empty()) return {};
    PSID currentSid = reinterpret_cast<TOKEN_USER*>(currentUser.data())->User.Sid;
    LPWSTR rawSid = nullptr;
    if (!ConvertSidToStringSidW(currentSid, &rawSid)) return {};
    std::wstring pipeName = L"\\\\.\\pipe\\CodexAppearance." + std::wstring(rawSid);
    LocalFree(rawSid);
    DWORD server = 0;
    ULONGLONG deadline = GetTickCount64() + 2000;
    while (GetTickCount64() < deadline) {
        NativeHandle pipe(CreateFileW(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr));
        if (pipe.value != INVALID_HANDLE_VALUE) {
            if (!GetNamedPipeServerProcessId(pipe.value, &server)) return {};
            break;
        }
        DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PIPE_BUSY) return {};
        if (error == ERROR_PIPE_BUSY) WaitNamedPipeW(pipeName.c_str(), 100);
        else Sleep(10);
    }
    if (!server) return {};
    DWORD currentSession = 0, serverSession = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &currentSession) ||
        !ProcessIdToSessionId(server, &serverSession) || currentSession != serverSession) return {};
    NativeHandle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, server));
    if (!process.value) return {};
    auto serverUser = ProcessUser(process.value);
    if (serverUser.empty() || !EqualSid(currentSid, reinterpret_cast<TOKEN_USER*>(serverUser.data())->User.Sid)) return {};
    wchar_t path[32768]; DWORD length = 32768;
    if (!QueryFullProcessImageNameW(process.value, 0, path, &length)) return {};
    fs::path executable(std::wstring(path, length));
    if (_wcsicmp(executable.filename().c_str(), L"CodexAppearanceHost.exe") != 0) return {};
    return executable;
}

/// <summary>Windows 路径按大小写无关比较，避免不同书写形式被误判为更新版本。</summary>
static bool SameExecutable(const fs::path& left, const fs::path& right) {
    return !left.empty() && _wcsicmp(left.lexically_normal().c_str(), right.lexically_normal().c_str()) == 0;
}

#include "update_bootstrap.hpp"

/// <summary>从系统已知目录取得当前用户的数据位置，不依赖额外的环境配置。</summary>
static fs::path UserDirectory() {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path)))
        throw std::runtime_error("无法取得当前用户的数据目录");
    fs::path result = fs::path(path) / L"CodexPetStyle";
    CoTaskMemFree(path);
    return result;
}

/// <summary>首次运行时展开内置压缩包；后续启动复用同一版本，用户设置独立保存。</summary>
static fs::path PrepareRuntime(const fs::path& root, const fs::path& launcherDirectory) {
    fs::create_directories(root);
    NativeHandle mutex(CreateMutexW(nullptr, FALSE, L"Local\\CodexPetStyle.SingleFile.Prepare"));
    if (!mutex.value) throw std::runtime_error("无法准备单文件程序");
    DWORD waiting = WaitForSingleObject(mutex.value, 60000);
    if (waiting != WAIT_OBJECT_0 && waiting != WAIT_ABANDONED)
        throw std::runtime_error("另一个启动程序仍在准备文件，请稍后再试");
    try {
        const fs::path runtime = root / L"runtime" / BundleTag;
        const fs::path marker = runtime / L".bundle-ready";
        const bool prepared = fs::is_regular_file(marker) && fs::is_regular_file(runtime / L"CodexPetStyle.exe") &&
            fs::is_regular_file(runtime / L"CodexAppearanceHost.exe") && fs::is_regular_file(runtime / L"Qt6Core.dll") && fs::is_regular_file(runtime / L"platforms/qwindows.dll");
        if (!prepared) {
            HMODULE module = GetModuleHandleW(nullptr);
            HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(101), RT_RCDATA);
            HGLOBAL loaded = resource ? LoadResource(module, resource) : nullptr;
            DWORD size = resource ? SizeofResource(module, resource) : 0;
            const void* bytes = loaded ? LockResource(loaded) : nullptr;
            if (!bytes || !size) throw std::runtime_error("单文件包内容不完整，请重新获取程序");
            const fs::path archive = root / (std::wstring(BundleTag) + L".zip");
            {
                std::ofstream output(archive, std::ios::binary | std::ios::trunc);
                output.write(static_cast<const char*>(bytes), size); output.close();
                if (!output) throw std::runtime_error("无法写入运行文件，请检查磁盘空间");
            }
            fs::create_directories(runtime);
            wchar_t systemDirectory[32768];
            if (!GetSystemDirectoryW(systemDirectory, 32768)) throw std::runtime_error("找不到 Windows 系统目录");
            const fs::path extractor = fs::path(systemDirectory) / L"tar.exe";
            if (!fs::is_regular_file(extractor)) throw std::runtime_error("当前 Windows 缺少内置解压工具，请使用完整便携压缩包");
            // 解包子进程随启动器一起结束，取消预备时不能留下并发写入运行目录的 tar。
            NativeHandle extractionJob(CreateJobObjectW(nullptr, nullptr));
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (!extractionJob.value || !SetInformationJobObject(extractionJob.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
                throw std::runtime_error("无法管理解包进程");
            std::wstring command = Quoted(extractor) + L" -xf " + Quoted(archive) + L" -C " + Quoted(runtime);
            STARTUPINFOW startup{}; startup.cb = sizeof(startup);
            startup.dwFlags = STARTF_USESHOWWINDOW; startup.wShowWindow = SW_HIDE;
            PROCESS_INFORMATION process{};
            if (!CreateProcessW(extractor.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                nullptr, root.c_str(), &startup, &process)) throw std::runtime_error("无法展开运行文件");
            NativeHandle processHandle(process.hProcess), threadHandle(process.hThread);
            if (!AssignProcessToJobObject(extractionJob.value, processHandle.value) || ResumeThread(threadHandle.value) == static_cast<DWORD>(-1)) {
                TerminateProcess(processHandle.value, 1); WaitForSingleObject(processHandle.value, 5000);
                throw std::runtime_error("无法启动受控解包进程");
            }
            if (WaitForSingleObject(processHandle.value, 60000) != WAIT_OBJECT_0) {
                TerminateProcess(processHandle.value, 1);
                WaitForSingleObject(processHandle.value, 5000);
                throw std::runtime_error("展开运行文件超时，请稍后重试");
            }
            DWORD result = 1; GetExitCodeProcess(processHandle.value, &result);
            if (result || !fs::is_regular_file(runtime / L"CodexPetStyle.exe"))
                throw std::runtime_error("运行文件解压失败，请检查磁盘空间后重试");
            std::ofstream complete(marker, std::ios::binary); complete << BundleTagUtf8; complete.close();
            if (!complete) throw std::runtime_error("无法保存运行文件状态");
            fs::remove(archive);
        }
        const fs::path settings = root / L"settings";
        fs::create_directories(settings);
        for (const wchar_t* name : {L"样式配置.json", L"外观方案.json"}) {
            const fs::path destination = settings / name;
            if (fs::exists(destination)) continue;
            fs::path origin = launcherDirectory / name;
            if (!fs::is_regular_file(origin)) origin = launcherDirectory / L"Codex桌宠外观Qt版" / name;
            if (!fs::is_regular_file(origin)) origin = runtime / name;
            // 仅在第一次创建用户目录时迁移旧配置，以后更新始终保留已保存的内容。
            fs::copy_file(origin, destination, fs::copy_options::skip_existing);
        }
        ReleaseMutex(mutex.value);
        return runtime;
    } catch (...) { ReleaseMutex(mutex.value); throw; }
}

/// <summary>双击即启动的用户级入口；准备完成后立即退出，只保留实际换肤进程。</summary>
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int count = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    bool prepareOnly = false;
    fs::path requestedRoot;
    DWORD waitUi = 0, waitHost = 0;
    fs::path root;
    try {
        for (int i = 1; i < count; ++i) {
            const std::wstring argument(arguments[i]);
            if ((argument == L"--prepare-only" || argument == L"--data-root") && i + 1 < count) {
                prepareOnly = argument == L"--prepare-only";
                requestedRoot = fs::absolute(arguments[++i]);
            } else if (argument == L"--wait-for-exit" && i + 2 < count) {
                waitUi = UpdateProcessId(arguments[++i]); waitHost = UpdateProcessId(arguments[++i]);
            } else throw std::runtime_error("无法识别启动参数");
        }
        if (waitUi || waitHost) WaitForUpdateProcesses(waitUi, waitHost);
        root = requestedRoot.empty() ? UserDirectory() : requestedRoot;
        wchar_t ownPath[32768]; GetModuleFileNameW(nullptr, ownPath, 32768);
        fs::path runtime = PrepareRuntime(root, fs::path(ownPath).parent_path());
        if (prepareOnly) { LocalFree(arguments); return 0; }

        RememberLauncher(runtime, fs::path(ownPath));
        fs::path executable = runtime / L"CodexAppearanceHost.exe";
        NativeHandle running(OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\CodexAppearance.Show"));
        if (running.value) {
            fs::path existing = ExistingHostExecutable();
            SetEvent(running.value);
            // 先展开新版便于后续直接启动，但更新不会替换或结束仍在使用的旧版进程。
            if (!SameExecutable(existing, executable)) {
                MessageBoxW(nullptr, existing.empty() ?
                    L"已有 Codex-Skin-Plus后台正在运行，暂时无法核实版本。请先从系统托盘退出后台，再重新打开。" :
                    L"另一个版本的 Codex-Skin-Plus仍在运行。请先从系统托盘退出旧版，再重新打开新版。",
                    L"请先退出正在运行的外观工具", MB_OK | MB_ICONINFORMATION);
            }
            LocalFree(arguments); return 0;
        }
        std::wstring command = Quoted(executable) + L" --data-dir " + Quoted(root / L"settings");
        STARTUPINFOW startup{}; startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESHOWWINDOW; startup.wShowWindow = SW_SHOWNORMAL;
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0,
            nullptr, runtime.c_str(), &startup, &process)) throw std::runtime_error("无法启动外观后台");
        CloseHandle(process.hThread); CloseHandle(process.hProcess);
        LocalFree(arguments); return 0;
    } catch (const std::exception& error) {
        std::wstring message = L"程序启动未完成，请确认目录可写且磁盘空间充足。";
        if (!root.empty()) {
            std::error_code ignored; fs::create_directories(root, ignored);
            std::ofstream log(root / L"启动日志.txt", std::ios::binary | std::ios::app);
            log << error.what() << '\n';
            message += L"\n详细信息：" + (root / L"启动日志.txt").wstring();
        }
        if (!prepareOnly) MessageBoxW(nullptr, message.c_str(), L"Codex-Skin-Plus", MB_OK | MB_ICONERROR);
        if (arguments) LocalFree(arguments);
        return 1;
    }
}
