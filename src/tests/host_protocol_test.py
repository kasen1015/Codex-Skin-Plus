"""在专用管道中检查后台协议，不连接或修改真实 Codex。"""
import argparse
import ctypes
from ctypes import wintypes
import json
import msvcrt
import os
from pathlib import Path
import struct
import subprocess
import time
import uuid


def main():
    """启动隔离后台并核对命令、长度限制和空闲资源占用。"""
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", type=Path, required=True)
    parser.add_argument("--data-dir", type=Path, required=True)
    args = parser.parse_args()
    test_id = "protocol-" + uuid.uuid4().hex[:12]
    directory = args.data_dir.resolve() / test_id
    directory.mkdir(parents=True, exist_ok=False)
    state_file = directory / "host-state.json"
    # 即使目录里的生产开关均为启用，测试实例也必须保持断开，不加载真实页面。
    state_file.write_text(json.dumps({"schemaVersion": 1, "petEnabled": True, "themeEnabled": True}), "utf8")
    prefix = [str(args.host.resolve()), "--data-dir", str(directory), "--test-id", test_id]

    def command(name):
        """命令行客户端必须把服务端 JSON 原样送回调用方。"""
        result = subprocess.run(prefix + ["--command", json.dumps({"command": name})], capture_output=True, timeout=5)
        response = json.loads(result.stdout.decode("utf8"))
        return result.returncode, response

    process = subprocess.Popen(prefix + ["--no-ui"], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        deadline = time.monotonic() + 8
        while True:
            code, response = command("getState")
            if code == 0:
                break
            if time.monotonic() >= deadline:
                raise AssertionError(response)
            time.sleep(0.1)
        required = {"connected", "connectionMessage", "petApplied", "petMessage", "themeApplied", "themeMessage", "port", "viewportWidth", "viewportHeight"}
        assert required <= response["state"].keys(), response
        assert not response["state"]["connected"]
        assert not response["state"]["petApplied"] and not response["state"]["themeApplied"]
        code, invalid = command("不支持的命令")
        assert code == 2 and invalid["ok"] is False
        assert command("getState")[1]["state"] == response["state"]
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        advapi = ctypes.WinDLL("advapi32", use_last_error=True)
        kernel.GetCurrentProcess.restype = wintypes.HANDLE
        kernel.CloseHandle.argtypes = [wintypes.HANDLE]
        advapi.OpenProcessToken.argtypes = [wintypes.HANDLE, wintypes.DWORD, ctypes.POINTER(wintypes.HANDLE)]
        advapi.GetTokenInformation.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)]
        advapi.ConvertSidToStringSidW.argtypes = [ctypes.c_void_p, ctypes.POINTER(wintypes.LPWSTR)]
        kernel.LocalFree.argtypes = [ctypes.c_void_p]
        token = wintypes.HANDLE()
        assert advapi.OpenProcessToken(kernel.GetCurrentProcess(), 8, ctypes.byref(token))
        try:
            needed = wintypes.DWORD()
            advapi.GetTokenInformation(token, 1, None, 0, ctypes.byref(needed))
            buffer = ctypes.create_string_buffer(needed.value)
            assert advapi.GetTokenInformation(token, 1, buffer, needed, ctypes.byref(needed))
            sid = ctypes.cast(buffer, ctypes.POINTER(ctypes.c_void_p))[0]
            sid_text = wintypes.LPWSTR()
            assert advapi.ConvertSidToStringSidW(sid, ctypes.byref(sid_text))
            try:
                pipe_name = "\\\\.\\pipe\\CodexAppearance." + sid_text.value + ".Test." + test_id
            finally:
                kernel.LocalFree(ctypes.cast(sid_text, ctypes.c_void_p))
        finally:
            kernel.CloseHandle(token)
        # 服务器必须先拒绝非法长度，不能按攻击者给出的长度分配内存。
        kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
        kernel.CreateFileW.restype = wintypes.HANDLE
        kernel.WaitNamedPipeW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD]
        for length in (0, 65537, 0xFFFFFFFF):
            deadline = time.monotonic() + 2
            while True:
                raw = kernel.CreateFileW(pipe_name, 0xC0000000, 0, None, 3, 0, None)
                if raw != ctypes.c_void_p(-1).value:
                    break
                error = ctypes.get_last_error()
                if error not in (2, 231) or time.monotonic() >= deadline:
                    raise ctypes.WinError(error)
                if error == 231:
                    kernel.WaitNamedPipeW(pipe_name, 100)
                else:
                    time.sleep(0.01)
            # 直接使用 Win32 句柄，避免 C 运行库把 PIPE_BUSY 翻译成不明确的 EINVAL。
            with os.fdopen(msvcrt.open_osfhandle(raw, os.O_RDWR | os.O_BINARY), "r+b", buffering=0) as pipe:
                pipe.write(struct.pack("<I", length))
                header = pipe.read(4)
                assert len(header) == 4
                rejected = json.loads(pipe.read(struct.unpack("<I", header)[0]).decode("utf8"))
                assert rejected["ok"] is False
                pipe.write(b"\x01")
        assert command("getState")[0] == 0
        for name in ("restorePet", "restoreTheme", "show"):
            assert command(name)[0] == 0
        # 恢复不会隐式发起连接，空闲后台也不加载界面运行库。
        time.sleep(0.2)
        assert command("getState")[1]["state"]["connected"] is False
        deadline = time.monotonic() + 2
        while True:
            saved = json.loads(state_file.read_text("utf8"))
            if not saved["petEnabled"] and not saved["themeEnabled"]:
                break
            assert time.monotonic() < deadline, saved
            time.sleep(0.02)
        psapi = ctypes.WinDLL("psapi", use_last_error=True)
        class MemoryCounters(ctypes.Structure):
            """Windows 进程工作集计数，布局与系统 API 对齐。"""
            _fields_ = [("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD)] + [(name, ctypes.c_size_t) for name in (
                "PeakWorkingSetSize", "WorkingSetSize", "QuotaPeakPagedPoolUsage", "QuotaPagedPoolUsage",
                "QuotaPeakNonPagedPoolUsage", "QuotaNonPagedPoolUsage", "PagefileUsage", "PeakPagefileUsage")]
        kernel.OpenProcess.restype = wintypes.HANDLE
        kernel.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
        kernel.CloseHandle.argtypes = [wintypes.HANDLE]
        psapi.GetProcessMemoryInfo.argtypes = [wintypes.HANDLE, ctypes.POINTER(MemoryCounters), wintypes.DWORD]
        handle = kernel.OpenProcess(0x1000 | 0x10, False, process.pid)
        assert handle
        try:
            counters = MemoryCounters(); counters.cb = ctypes.sizeof(counters)
            assert psapi.GetProcessMemoryInfo(handle, ctypes.byref(counters), counters.cb)
            working_set = counters.WorkingSetSize
        finally:
            kernel.CloseHandle(handle)
        assert working_set <= 30 * 1024 * 1024, f"后台工作集超过目标：{working_set}"
        # 再次启动只唤回当前隔离实例，不能产生第二个后台。
        second = subprocess.run(prefix + ["--no-ui"], capture_output=True, timeout=5)
        assert second.returncode == 0 and process.poll() is None
        # 退出只恢复页面，不应覆盖下一次启动选择；用磁盘快照验证退出未重新写开关。
        selected_state = {"schemaVersion": 1, "petEnabled": True, "themeEnabled": True}
        state_file.write_text(json.dumps(selected_state), "utf8")
        assert command("exit")[0] == 0
        assert process.wait(timeout=12) == 0
        assert json.loads(state_file.read_text("utf8")) == selected_state
        assert command("getState")[0] == 1
        print(json.dumps({"passed": True, "workingSetBytes": working_set, "isolated": True}, ensure_ascii=False))
    finally:
        if process.poll() is None:
            try:
                command("exit")
                process.wait(timeout=12)
            except (subprocess.TimeoutExpired, OSError, ValueError):
                # 只清理本测试自己启动的进程，绝不触碰用户已有后台。
                process.terminate(); process.wait(timeout=5)


if __name__ == "__main__":
    main()
