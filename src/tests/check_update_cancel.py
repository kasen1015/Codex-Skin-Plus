"""在显式指定的隔离目录中，验证结束预备启动器会同时结束它自己的解包子进程。"""
from pathlib import Path
from ctypes import wintypes
import argparse
import ctypes
import hashlib
import shutil
import subprocess
import time

parser = argparse.ArgumentParser()
parser.add_argument("--launcher", type=Path, required=True)
parser.add_argument("--data-dir", type=Path, required=True)
args = parser.parse_args()
root = args.data_dir.resolve()
assert not root.exists(), "隔离目录必须是新目录，避免与其他检查共享解包状态"
settings = root / "settings"
settings.mkdir(parents=True)
source = Path(__file__).resolve().parents[1] / "默认配置"
for name in ("样式配置.json", "外观方案.json"):
    shutil.copy2(source / name, settings / name)
fingerprints = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in settings.iterdir()}
kernel = ctypes.WinDLL("kernel32", use_last_error=True)


class ProcessEntry(ctypes.Structure):
    """Windows 进程快照结构，仅用于找到本检查创建的 tar 子进程。"""
    _fields_ = [("size", wintypes.DWORD), ("usage", wintypes.DWORD), ("pid", wintypes.DWORD),
                ("heap", ctypes.c_size_t), ("module", wintypes.DWORD), ("threads", wintypes.DWORD),
                ("parent", wintypes.DWORD), ("priority", wintypes.LONG), ("flags", wintypes.DWORD),
                ("exe", wintypes.WCHAR * 260)]


kernel.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
kernel.OpenProcess.restype = wintypes.HANDLE
kernel.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
kernel.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
kernel.CloseHandle.argtypes = [wintypes.HANDLE]
kernel.TerminateProcess.argtypes = [wintypes.HANDLE, wintypes.UINT]
kernel.Process32FirstW.argtypes = [wintypes.HANDLE, ctypes.POINTER(ProcessEntry)]
kernel.Process32NextW.argtypes = [wintypes.HANDLE, ctypes.POINTER(ProcessEntry)]
process = subprocess.Popen([str(args.launcher.resolve()), "--prepare-only", str(root)])
child = None
try:
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline and process.poll() is None:
        snapshot = kernel.CreateToolhelp32Snapshot(2, 0)
        entry = ProcessEntry()
        entry.size = ctypes.sizeof(entry)
        try:
            found = kernel.Process32FirstW(snapshot, ctypes.byref(entry))
            while found:
                if entry.parent == process.pid and entry.exe.lower() == "tar.exe":
                    child = kernel.OpenProcess(0x100001, False, entry.pid)
                    break
                found = kernel.Process32NextW(snapshot, ctypes.byref(entry))
        finally:
            kernel.CloseHandle(snapshot)
        if child:
            break
        time.sleep(.01)
    assert child, "没有捕获到本次预备启动器的解包进程"
    process.terminate()
    process.wait(timeout=5)
    assert kernel.WaitForSingleObject(child, 150) == 0, "取消预备后 tar 子进程仍在运行"
    subprocess.run([str(args.launcher.resolve()), "--prepare-only", str(root)], check=True, timeout=90)
    for name, digest in fingerprints.items():
        assert hashlib.sha256((settings / name).read_bytes()).hexdigest() == digest, name
    print("取消解包后没有残留子进程，立即重试成功，原有配置字节保持一致")
finally:
    if process.poll() is None:
        process.terminate()
        process.wait(timeout=5)
    if child:
        if kernel.WaitForSingleObject(child, 0) != 0:
            kernel.TerminateProcess(child, 1)
            kernel.WaitForSingleObject(child, 3000)
        kernel.CloseHandle(child)
