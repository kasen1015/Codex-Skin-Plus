#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <sddl.h>
#include <string>
#include <stdexcept>
#include <vector>
#include "json.hpp"

using Json = nlohmann::json;

/// <summary>自动释放本机管道、事件和令牌句柄。</summary>
class NativeHandle {
    HANDLE handle_ = INVALID_HANDLE_VALUE;
public:
    explicit NativeHandle(HANDLE handle = INVALID_HANDLE_VALUE) : handle_(handle) {}
    ~NativeHandle() { if (handle_ && handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_); }
    NativeHandle(const NativeHandle&) = delete;
    NativeHandle& operator=(const NativeHandle&) = delete;
    operator HANDLE() const { return handle_; }
    bool valid() const { return handle_ && handle_ != INVALID_HANDLE_VALUE; }
};

/// <summary>读取实际登录账户标识，使不同账户的后台与管道互相隔离。</summary>
inline std::wstring HostUserSid() {
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw)) throw std::runtime_error("读取当前账户失败");
    NativeHandle token(raw);
    DWORD bytes = 0; GetTokenInformation(token, TokenUser, nullptr, 0, &bytes);
    std::vector<unsigned char> buffer(bytes);
    if (!GetTokenInformation(token, TokenUser, buffer.data(), bytes, &bytes)) throw std::runtime_error("读取账户标识失败");
    LPWSTR sid = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &sid)) throw std::runtime_error("转换账户标识失败");
    std::wstring result(sid); LocalFree(sid); return result;
}

inline std::wstring HostIpcTestId;
inline std::wstring HostIpcSuffix() { return HostIpcTestId.empty() ? L"" : L".Test." + HostIpcTestId; }
inline std::wstring HostPipeName() { return L"\\\\.\\pipe\\CodexAppearance." + HostUserSid() + HostIpcSuffix(); }
inline std::wstring HostMutexName() { return L"Local\\CodexAppearance.Host." + HostUserSid() + HostIpcSuffix(); }
inline std::wstring HostUiMutexName() { return L"Local\\CodexAppearance.Settings." + HostUserSid() + HostIpcSuffix(); }
inline std::wstring HostUiShowEventName() { return L"Local\\CodexAppearance.Settings.Show." + HostUserSid() + HostIpcSuffix(); }
inline std::wstring HostShowEventName() { return L"Local\\CodexAppearance.Show" + HostIpcSuffix(); }
constexpr DWORD HostMaximumMessage = 64 * 1024;

/// <summary>所有管道读写共用截止时间，异常客户端不能永久占住服务线程。</summary>
inline void HostPipeTransfer(HANDLE pipe, void* data, DWORD size, bool write, ULONGLONG deadline) {
    auto bytes = static_cast<unsigned char*>(data);
    while (size) {
        NativeHandle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!event.valid()) throw std::runtime_error("创建管道等待事件失败");
        OVERLAPPED pending{}; pending.hEvent = event;
        DWORD transferred = 0;
        BOOL done = write ? WriteFile(pipe, bytes, size, &transferred, &pending) : ReadFile(pipe, bytes, size, &transferred, &pending);
        if (!done) {
            if (GetLastError() != ERROR_IO_PENDING) throw std::runtime_error("后台通信已断开");
            ULONGLONG now = GetTickCount64();
            DWORD remain = now >= deadline ? 0 : static_cast<DWORD>(deadline - now);
            if (WaitForSingleObject(event, remain) != WAIT_OBJECT_0) {
                CancelIoEx(pipe, &pending); GetOverlappedResult(pipe, &pending, &transferred, TRUE);
                throw std::runtime_error("后台通信超时");
            }
            if (!GetOverlappedResult(pipe, &pending, &transferred, FALSE)) throw std::runtime_error("后台通信失败");
        }
        if (!transferred) throw std::runtime_error("后台通信返回空消息");
        bytes += transferred; size -= transferred;
    }
}

/// <summary>发送有长度上限的 UTF-8 JSON，长度字段采用 Windows 小端无符号整数。</summary>
inline void HostPipeWrite(HANDLE pipe, const Json& value, ULONGLONG deadline) {
    std::string text = value.dump();
    if (text.empty() || text.size() > HostMaximumMessage) throw std::runtime_error("后台消息超过 64 KiB");
    DWORD length = static_cast<DWORD>(text.size());
    HostPipeTransfer(pipe, &length, sizeof(length), true, deadline);
    HostPipeTransfer(pipe, text.data(), length, true, deadline);
}

/// <summary>在分配内存前验证报文长度，并拒绝无效 JSON 与非对象请求。</summary>
inline Json HostPipeRead(HANDLE pipe, ULONGLONG deadline) {
    DWORD length = 0; HostPipeTransfer(pipe, &length, sizeof(length), false, deadline);
    if (!length || length > HostMaximumMessage) throw std::runtime_error("后台消息长度无效");
    std::string text(length, '\0'); HostPipeTransfer(pipe, text.data(), length, false, deadline);
    Json value = Json::parse(text);
    if (!value.is_object()) throw std::runtime_error("后台消息必须是 JSON 对象");
    return value;
}

/// <summary>仅联系当前账户已有的后台，不隐式启动程序或修改 Codex。</summary>
inline Json HostRequest(const Json& request, DWORD timeoutMs = 2000, DWORD* serverProcessId = nullptr) {
    std::wstring name = HostPipeName();
    ULONGLONG deadline = GetTickCount64() + timeoutMs;
    HANDLE raw = INVALID_HANDLE_VALUE;
    while (GetTickCount64() <= deadline) {
        raw = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (raw != INVALID_HANDLE_VALUE) break;
        DWORD error = GetLastError();
        if (error != ERROR_PIPE_BUSY && error != ERROR_FILE_NOT_FOUND) break;
        ULONGLONG now = GetTickCount64();
        if (now >= deadline) break;
        // 单实例管道在上一客户断开到重建之间会短暂不存在，与后台未启动需用同一期限区分。
        if (error == ERROR_PIPE_BUSY) WaitNamedPipeW(name.c_str(), static_cast<DWORD>(deadline - now));
        else Sleep(10);
    }
    NativeHandle pipe(raw);
    if (!pipe.valid()) throw std::runtime_error("外观后台未运行，或当前账户无法连接后台");
    if (serverProcessId && !GetNamedPipeServerProcessId(pipe, serverProcessId))
        throw std::runtime_error("无法读取后台进程号");
    HostPipeWrite(pipe, request, deadline);
    Json response = HostPipeRead(pipe, deadline);
    // 确认已经读完响应后服务端才断开，避免管道断开时丢弃尚未读取的缓冲区。
    unsigned char received = 1; HostPipeTransfer(pipe, &received, 1, true, deadline);
    return response;
}
