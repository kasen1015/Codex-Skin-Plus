#pragma once
#include <limits>
#include <utility>

/// <summary>严格读取进程号，避免错误参数导致等待无关进程。</summary>
static DWORD UpdateProcessId(const std::wstring& text) {
    if (text.empty() || text.find_first_not_of(L"0123456789") != std::wstring::npos)
        throw std::runtime_error("更新进程号无效");
    const auto value = std::stoull(text);
    if (value > std::numeric_limits<DWORD>::max()) throw std::runtime_error("更新进程号超出范围");
    return static_cast<DWORD>(value);
}

/// <summary>只等待同一账户、会话的旧设置与后台退出，不强制结束任何现有进程。</summary>
static void WaitForUpdateProcesses(DWORD ui, DWORD host) {
    const auto currentUser = ProcessUser(GetCurrentProcess());
    DWORD currentSession = 0; ProcessIdToSessionId(GetCurrentProcessId(), &currentSession);
    const ULONGLONG deadline = GetTickCount64() + 30000;
    for (const auto& entry : {std::make_pair(ui, L"CodexPetStyle.exe"), std::make_pair(host, L"CodexAppearanceHost.exe")}) {
        if (!entry.first) continue;
        NativeHandle process(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.first));
        if (!process.value) {
            if (GetLastError() == ERROR_INVALID_PARAMETER) continue;
            throw std::runtime_error("无法等待旧版进程退出");
        }
        const auto user = ProcessUser(process.value); DWORD session = 0;
        wchar_t path[32768]; DWORD length = 32768;
        if (currentUser.empty() || user.empty() || !ProcessIdToSessionId(entry.first, &session) || session != currentSession
            || !EqualSid(reinterpret_cast<const TOKEN_USER*>(currentUser.data())->User.Sid, reinterpret_cast<const TOKEN_USER*>(user.data())->User.Sid)
            || !QueryFullProcessImageNameW(process.value, 0, path, &length)
            || _wcsicmp(fs::path(std::wstring(path, length)).filename().c_str(), entry.second) != 0)
            throw std::runtime_error("旧版进程身份不匹配");
        const auto now = GetTickCount64();
        if (WaitForSingleObject(process.value, now >= deadline ? 0 : static_cast<DWORD>(deadline - now)) != WAIT_OBJECT_0)
            throw std::runtime_error("旧版进程尚未退出，请稍后重新打开工具");
    }
}

/// <summary>记录实际双击的启动器路径，更新时替换同一文件；用户配置不参与写入。</summary>
static void RememberLauncher(const fs::path& runtime, const fs::path& executable) {
    const std::wstring path = fs::absolute(executable).wstring();
    const int size = WideCharToMultiByte(CP_UTF8, 0, path.data(), static_cast<int>(path.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) throw std::runtime_error("无法记录启动文件路径");
    std::string text(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, path.data(), static_cast<int>(path.size()), text.data(), size, nullptr, nullptr);
    std::ofstream output(runtime / L"launcher-location.txt", std::ios::binary | std::ios::trunc);
    output.write(text.data(), text.size()); output.close();
    if (!output) throw std::runtime_error("无法保存启动文件路径");
}
