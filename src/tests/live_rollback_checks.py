"""显式运行真实 Codex 回滚回归；先退出生产后台，并传入 .codex-tmp 内的设置副本。"""
import argparse
import base64
import ctypes
from ctypes import wintypes
import hashlib
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import time
from urllib.parse import parse_qs, urlsplit
from urllib.request import ProxyHandler, build_opener
import uuid


def current_sid():
    """只读取得当前账户 SID，用于检测正式管道，不连接或唤醒生产后台。"""
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    advapi = ctypes.WinDLL("advapi32", use_last_error=True)
    kernel.GetCurrentProcess.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    kernel.LocalFree.argtypes = [ctypes.c_void_p]
    advapi.OpenProcessToken.argtypes = [wintypes.HANDLE, wintypes.DWORD, ctypes.POINTER(wintypes.HANDLE)]
    advapi.GetTokenInformation.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)]
    advapi.ConvertSidToStringSidW.argtypes = [ctypes.c_void_p, ctypes.POINTER(wintypes.LPWSTR)]
    token = wintypes.HANDLE()
    if not advapi.OpenProcessToken(kernel.GetCurrentProcess(), 8, ctypes.byref(token)):
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        size = wintypes.DWORD()
        advapi.GetTokenInformation(token, 1, None, 0, ctypes.byref(size))
        buffer = ctypes.create_string_buffer(size.value)
        if not advapi.GetTokenInformation(token, 1, buffer, size.value, ctypes.byref(size)):
            raise ctypes.WinError(ctypes.get_last_error())
        sid = ctypes.cast(buffer, ctypes.POINTER(ctypes.c_void_p))[0]
        text = wintypes.LPWSTR()
        if not advapi.ConvertSidToStringSidW(sid, ctypes.byref(text)):
            raise ctypes.WinError(ctypes.get_last_error())
        try:
            return text.value
        finally:
            kernel.LocalFree(ctypes.cast(text, ctypes.c_void_p))
    finally:
        kernel.CloseHandle(token)


def require_production_stopped(sid):
    """查询管道是否存在；正式后台存在、正忙或状态不明时都拒绝运行。"""
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.OpenMutexW.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.LPCWSTR]
    kernel.OpenMutexW.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    mutex = kernel.OpenMutexW(0x00100000, False, "Local\\CodexAppearance.Host." + sid)
    if mutex:
        kernel.CloseHandle(mutex)
        raise RuntimeError("生产外观后台仍在运行。请先从生产托盘退出，再运行本回归。")
    error = ctypes.get_last_error()
    if error not in (2, 3):
        raise RuntimeError(f"无法确认生产后台单例已退出，拒绝回归；系统错误码 {error}")
    kernel.WaitNamedPipeW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD]
    name = "\\\\.\\pipe\\CodexAppearance." + sid
    if kernel.WaitNamedPipeW(name, 1):
        raise RuntimeError("生产外观后台仍在运行。请先从生产托盘退出，再运行本回归。")
    error = ctypes.get_last_error()
    if error not in (2, 3):
        raise RuntimeError(f"正式管道仍存在或无法确认已关闭，拒绝回归；系统错误码 {error}。请先退出生产后台。")


def close_test_window(pid):
    """通信失败时仅给本测试 PID 的隐藏窗口发正常关闭消息，不终止任何进程。"""
    user = ctypes.WinDLL("user32", use_last_error=True)
    callback_type = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user.EnumWindows.argtypes = [callback_type, wintypes.LPARAM]
    user.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
    user.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
    requested = False

    @callback_type
    def visit(window, _):
        """同时匹配进程和后台窗口类，避免影响 Codex 或生产窗口。"""
        nonlocal requested
        owner = wintypes.DWORD()
        user.GetWindowThreadProcessId(window, ctypes.byref(owner))
        if owner.value == pid:
            name = ctypes.create_unicode_buffer(256)
            user.GetClassNameW(window, name, len(name))
            if name.value == "CodexAppearanceHostWindow":
                requested = bool(user.PostMessageW(window, 0x0010, 0, 0))
                return False
        return True

    user.EnumWindows(visit, 0)
    return requested


def inside(directory, path):
    """所有读取的测试载荷和写入文件都必须留在设置副本内。"""
    resolved = path.resolve()
    if not resolved.is_relative_to(directory):
        raise RuntimeError(f"测试路径超出设置副本：{path}")
    return resolved


def read_json(path):
    """按 UTF-8 读取真实运行配置，不替换或忽略损坏内容。"""
    value = json.loads(path.read_text("utf8"))
    if not isinstance(value, dict):
        raise RuntimeError(f"配置必须为 JSON 对象：{path}")
    return value


def atomic_json(path, value, run_id):
    """先完整落盘，再原子替换小索引，避免后台读到半份故障配置。"""
    temporary = path.with_name(path.name + "." + run_id + ".tmp")
    with temporary.open("xb") as output:
        output.write((json.dumps(value, ensure_ascii=False, indent=2) + "\n").encode("utf8"))
        output.flush()
        os.fsync(output.fileno())
    os.replace(temporary, path)


class PageProbe:
    """仅使用标准库进行本机 CDP 只读回读，不依赖 Node 或额外 Python 包。"""
    def __init__(self, url, port):
        """校验回环页面通道并完成 WebSocket 握手。"""
        parsed = urlsplit(url)
        if parsed.scheme != "ws" or parsed.hostname not in ("127.0.0.1", "localhost") or parsed.port != port or parsed.query or parsed.fragment:
            raise RuntimeError("CDP 页面通道超出已验证的本机端口")
        prefix = "/devtools/page/"
        identifier = parsed.path[len(prefix):]
        if not parsed.path.startswith(prefix) or not identifier or any(c not in "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-" for c in identifier):
            raise RuntimeError("CDP 页面标识无效")
        self.connection = socket.create_connection(("127.0.0.1", port), timeout=4)
        self.pending = bytearray()
        try:
            key = base64.b64encode(os.urandom(16)).decode("ascii")
            request = (f"GET {parsed.path} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nUpgrade: websocket\r\n"
                       f"Connection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: {key}\r\n\r\n")
            self.connection.sendall(request.encode("ascii"))
            while b"\r\n\r\n" not in self.pending:
                chunk = self.connection.recv(4096)
                if not chunk or len(self.pending) + len(chunk) > 65536:
                    raise RuntimeError("CDP 握手响应无效")
                self.pending.extend(chunk)
            header, remaining = bytes(self.pending).split(b"\r\n\r\n", 1)
            self.pending = bytearray(remaining)
            lines = header.decode("ascii").split("\r\n")
            headers = dict(line.split(":", 1) for line in lines[1:] if ":" in line)
            headers = {name.lower(): value.strip() for name, value in headers.items()}
            expected = base64.b64encode(hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode("ascii")).digest()).decode("ascii")
            if not lines[0].startswith("HTTP/1.1 101 ") or headers.get("sec-websocket-accept") != expected:
                raise RuntimeError("CDP 未接受已校验的 WebSocket 握手")
        except Exception:
            self.connection.close()
            raise

    def exact(self, size):
        """读取指定字节，保留握手时已经收到的后续帧。"""
        while len(self.pending) < size:
            chunk = self.connection.recv(max(4096, size - len(self.pending)))
            if not chunk:
                raise RuntimeError("CDP 页面已断开")
            self.pending.extend(chunk)
        result = bytes(self.pending[:size])
        del self.pending[:size]
        return result

    def send_frame(self, payload, opcode=1):
        """客户端帧始终带随机掩码，不改变页面业务状态。"""
        size = len(payload)
        header = bytes([128 | opcode])
        if size < 126:
            header += bytes([128 | size])
        elif size < 65536:
            header += bytes([128 | 126]) + struct.pack("!H", size)
        else:
            header += bytes([128 | 127]) + struct.pack("!Q", size)
        mask = os.urandom(4)
        self.connection.sendall(header + mask + bytes(value ^ mask[index % 4] for index, value in enumerate(payload)))

    def evaluate(self, expression):
        """只发送 Runtime.evaluate 回读，不注册脚本、不刷新页面。"""
        request = {"id": 1, "method": "Runtime.evaluate", "params": {"expression": expression, "returnByValue": True}}
        self.send_frame(json.dumps(request).encode("utf8"))
        message = bytearray()
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            first, second = self.exact(2)
            opcode, size = first & 15, second & 127
            if size == 126:
                size = struct.unpack("!H", self.exact(2))[0]
            elif size == 127:
                size = struct.unpack("!Q", self.exact(8))[0]
            if size > 2 * 1024 * 1024:
                raise RuntimeError("CDP 回读消息超过限制")
            mask = self.exact(4) if second & 128 else None
            payload = self.exact(size)
            if mask:
                payload = bytes(value ^ mask[index % 4] for index, value in enumerate(payload))
            if opcode == 8:
                raise RuntimeError("CDP 页面关闭了回读通道")
            if opcode == 9:
                self.send_frame(payload, 10)
                continue
            if opcode == 10:
                continue
            if opcode not in (0, 1):
                raise RuntimeError("CDP 返回不支持的帧类型")
            message.extend(payload)
            if len(message) > 2 * 1024 * 1024:
                raise RuntimeError("CDP 分片消息超过限制")
            if not first & 128:
                continue
            result = json.loads(message.decode("utf8"))
            message.clear()
            if result.get("id") != 1:
                continue
            if "error" in result or "exceptionDetails" in result.get("result", {}):
                raise RuntimeError("CDP 只读回读失败：" + json.dumps(result, ensure_ascii=False))
            return result.get("result", {}).get("result", {}).get("value", {})
        raise RuntimeError("CDP 回读超时")

    def close(self):
        """只关闭本回读连接，不影响后台的页面会话。"""
        self.connection.close()


OBSERVE = r"""(()=>{
 const root=document.documentElement,state=window.__CODEX_DREAM_SKIN_STATE__;
 const mascot=document.querySelector('[data-avatar-overlay-size="mascot"]');
 return {revision:state?.revision||'',themeMarker:window.__CODEX_APPEARANCE_THEME_REVISION__||'',themeState:!!state,
   themeStyleNode:!!document.getElementById('codex-dream-skin-style'),themeSheetCount:window.__CODEX_DREAM_SKIN_STYLE_SHEETS__?.size||0,
   themeBootstrap:!!window.__CODEX_APPEARANCE_THEME_BOOTSTRAP__,petBootstrap:!!window.__CODEX_APPEARANCE_PET_BOOTSTRAP__,
   active:root?.getAttribute('data-dream-skin')==='active',imageReady:state?.imageReady===true,
   style:!!state&&((!!state.styleSheet&&[...document.adoptedStyleSheets].includes(state.styleSheet))||!!state.styleNode?.isConnected),
   art:!!state?.artUrl&&!!root&&getComputedStyle(root).getPropertyValue('--dream-skin-art').includes(state.artUrl),
   petMarker:window.__CODEX_APPEARANCE_PET_REVISION__||'',petStyle:root?.getAttribute('data-codex-native-pet-style')==='glass'&&!!document.getElementById('codex-native-pet-style'),
   petState:!!window.__CODEX_NATIVE_PET_STYLE_ALIGNMENT__,petStyleNode:!!document.getElementById('codex-native-pet-style'),
   cards:[...document.querySelectorAll('[data-avatar-overlay-material-variant="activity"]')].filter(n=>n.querySelector('[data-avatar-overlay-activity-content]')).map(n=>{
     const box=n.getBoundingClientRect(),tray=n.closest('[data-avatar-overlay-size="notification-tray"]');
     return {width:box.width,gradient:getComputedStyle(n).backgroundImage.includes('gradient'),
       safe:!!tray&&!tray.querySelector('[data-avatar-overlay-waiting-request],[data-avatar-overlay-compact-waiting-request],textarea,input'),
       rightEdgeError:mascot?box.right-mascot.getBoundingClientRect().right:null};})};
})()"""


def probe_pages(port):
    """仅识别 Codex 主窗口和桌宠，不回读网页或会话正文。"""
    opener = build_opener(ProxyHandler({}))
    with opener.open(f"http://127.0.0.1:{port}/json/list", timeout=4) as response:
        body = response.read(2 * 1024 * 1024 + 1)
    if len(body) > 2 * 1024 * 1024:
        raise RuntimeError("CDP 页面列表超过限制")
    result = {"main": [], "pet": []}
    for target in json.loads(body.decode("utf8")):
        parsed = urlsplit(target.get("url", ""))
        if target.get("type") != "page" or parsed.scheme != "app" or parsed.netloc != "-":
            continue
        route = parse_qs(parsed.query).get("initialRoute", [""])[0]
        pet = parsed.path == "/avatar-overlay-composition-surface.html" or route == "/avatar-overlay" or route.startswith("/avatar-overlay/")
        if not pet and parsed.path != "/index.html":
            continue
        probe = PageProbe(target["webSocketDebuggerUrl"], port)
        try:
            result["pet" if pet else "main"].append(probe.evaluate(OBSERVE))
        finally:
            probe.close()
    return result


def valid_pages(pages, revision, pet_config):
    """主题需真实图片就绪，气泡需有真实任务卡片且满足配置中的尺寸和对齐。"""
    if not pages["main"] or not pages["pet"]:
        return False
    for page in pages["main"]:
        if page.get("revision") != revision or not all(page.get(key) for key in ("active", "imageReady", "style", "art")):
            return False
    cards = []
    for page in pages["pet"]:
        if page["cards"] and (not page["petStyle"] or not page["petMarker"]):
            return False
        cards.extend(page["cards"])
    if not cards:
        return False
    for card in cards:
        if not card["gradient"] or card["width"] < 1:
            return False
        if pet_config.get("resizeWidth", False) and card["safe"]:
            if abs(card["width"] - pet_config.get("width", 220)) > 1 or card["rightEdgeError"] is None or abs(card["rightEdgeError"]) > 1:
                return False
    return True


def main():
    """显式授权后运行真实页面回归，所有故障文件和审计快照都只写设置副本。"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", type=Path, required=True)
    parser.add_argument("--data-dir", type=Path, required=True)
    parser.add_argument("--run", action="store_true", help="明确允许本次回归连接真实 Codex 并短暂替换主题")
    args = parser.parse_args()
    if not args.run:
        parser.error("必须显式指定 --run；运行前请退出生产后台，并打开 Codex 桌宠及任务气泡")
    if os.name != "nt":
        parser.error("本回归仅支持 Windows")
    directory = args.data_dir.resolve(strict=True)
    if ".codex-tmp" not in directory.parts or not directory.is_dir():
        parser.error("--data-dir 必须是项目 .codex-tmp 目录内的用户设置副本")
    host = args.host.resolve(strict=True)
    if not host.is_file():
        parser.error("--host 必须指向后台可执行文件")
    sid = current_sid()
    require_production_stopped(sid)
    run_id = "rollback-" + uuid.uuid4().hex[:12]
    audit = inside(directory, directory / "live-checks" / run_id)
    audit.mkdir(parents=True, exist_ok=False)
    runtime_path = inside(directory, directory / "theme-runtime.json")
    runtime = read_json(runtime_path)
    revision = runtime.get("revision")
    if not isinstance(revision, str) or not revision or any(c not in "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-" for c in revision):
        raise RuntimeError("设置副本的主题修订无效")
    payload = Path(runtime["payloadFile"])
    if payload.is_absolute() and not payload.resolve().is_relative_to(directory):
        expected = directory / "theme-cache" / revision / "theme.js"
        if payload.parts[-3:] != ("theme-cache", revision, "theme.js") or not expected.is_file():
            raise RuntimeError("副本的主题脚本仍指向原数据目录，请先复制对应主题缓存")
        payload = expected
    payload = inside(directory, payload if payload.is_absolute() else directory / payload)
    if not payload.is_file():
        raise RuntimeError("设置副本缺少主题脚本")
    for key in ("sourceImageFile", "compiledCssFile"):
        if key in runtime and not inside(directory, directory / runtime[key]).is_file():
            raise RuntimeError(f"设置副本缺少已应用快照文件：{key}")
    runtime["payloadFile"] = payload.relative_to(directory).as_posix()
    atomic_json(runtime_path, runtime, run_id)
    # 移走副本里的历史绝对路径索引；保留备份，但后台不会引用生产设置中的旧载荷。
    good = inside(directory, directory / "host-last-good-theme.json")
    if good.exists():
        good.replace(audit / "host-last-good-theme.before.json")
    pet_config = read_json(inside(directory, directory / "样式配置.json"))
    prefix = [str(host), "--data-dir", str(directory), "--test-id", run_id]
    process = None
    port = None
    failure = None
    final_pages = None
    cleanup_verified = False
    cleanup_error = None

    def command(operation):
        """只通过随机测试管道发命令，永远不向生产后台发控制请求。"""
        result = subprocess.run(prefix + ["--command", json.dumps({"command": operation})], capture_output=True, timeout=6)
        response = json.loads(result.stdout.decode("utf8"))
        if result.returncode or not response.get("ok"):
            raise RuntimeError(response.get("message", "测试后台命令失败"))
        return response["state"]

    try:
        process = subprocess.Popen(prefix + ["--no-ui"], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        deadline = time.monotonic() + 12
        while True:
            try:
                state = command("getState")
                break
            except (RuntimeError, ValueError, subprocess.TimeoutExpired):
                if process.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError("隔离后台未能启动，请检查程序依赖及测试目录")
                time.sleep(0.2)
        if state["connected"] or state["petApplied"] or state["themeApplied"]:
            raise RuntimeError("测试后台出现未经显式命令的自动连接，停止回归")
        require_production_stopped(sid)
        command("applyTheme")
        command("applyPet")
        deadline = time.monotonic() + 90
        stable_revision, stable_since = None, time.monotonic()
        while time.monotonic() < deadline:
            state = command("getState")
            if state["connected"]:
                port = int(state["port"])
            if state["connected"] and state["themeApplied"] and state["petApplied"]:
                current = read_json(runtime_path)
                pages = probe_pages(port)
                current_revision = current["revision"]
                sized = current.get("imageWidth", 0) >= state["viewportWidth"] and current.get("imageHeight", 0) >= state["viewportHeight"]
                if sized and valid_pages(pages, current_revision, pet_config):
                    if stable_revision != current_revision:
                        stable_revision, stable_since = current_revision, time.monotonic()
                    elif time.monotonic() - stable_since >= 3:
                        runtime, revision = current, current_revision
                        break
                else:
                    stable_revision = None
            time.sleep(1)
        else:
            raise RuntimeError("基线未通过：需要主窗口图片真实就绪及可见任务气泡；后台状态：" + json.dumps(state, ensure_ascii=False))
        atomic_json(audit / "theme-runtime.before-fault.json", runtime, run_id)
        atomic_json(audit / "pages.before-fault.json", pages, run_id)
        saved_good = read_json(good)
        saved_payload = Path(saved_good["payloadFile"])
        inside(directory, saved_payload if saved_payload.is_absolute() else directory / saved_payload)
        if saved_good.get("revision") != revision:
            raise RuntimeError("后台没有保存本次已验证的基线主题，不能继续回滚测试")
        pet_markers = sorted({page["petMarker"] for page in pages["pet"] if page["cards"]})
        faulty = inside(directory, directory / "theme-cache" / run_id)
        faulty.mkdir(parents=True, exist_ok=False)
        marker = "外观回滚回归主动异常-" + run_id
        (faulty / "throw-theme.js").write_text("throw new Error(" + json.dumps(marker, ensure_ascii=False) + ");\n", "utf8")
        candidate = dict(runtime)
        candidate.update({"revision": run_id, "themeName": "回滚回归故障候选", "payloadFile": (faulty / "throw-theme.js").relative_to(directory).as_posix()})
        require_production_stopped(sid)
        atomic_json(runtime_path, candidate, run_id)
        command("applyTheme")
        deadline = time.monotonic() + 60
        while time.monotonic() < deadline:
            state = command("getState")
            restored = read_json(runtime_path)
            pages = probe_pages(port)
            message = state.get("themeMessage", "")
            if marker in message and "已恢复上次主题" in message and state["themeApplied"] and state["petApplied"] and restored.get("revision") == revision:
                restored_payload = Path(restored["payloadFile"])
                restored_payload = inside(directory, restored_payload if restored_payload.is_absolute() else directory / restored_payload)
                if restored_payload != payload and restored_payload != inside(directory, directory / "theme-cache" / revision / "theme.js"):
                    raise RuntimeError("回滚后的小索引没有指回基线主题脚本")
                if valid_pages(pages, revision, pet_config) and sorted({page["petMarker"] for page in pages["pet"] if page["cards"]}) == pet_markers:
                    final_pages = pages
                    atomic_json(audit / "pages.after-rollback.json", pages, run_id)
                    atomic_json(audit / "host.after-rollback.json", state, run_id)
                    break
            time.sleep(1)
        else:
            raise RuntimeError("未能验证真实回滚及气泡独立性；后台状态：" + json.dumps(state, ensure_ascii=False))
    except Exception as error:
        failure = error
    finally:
        if process is not None and process.poll() is None:
            try:
                command("exit")
                process.wait(timeout=20)
            except Exception as error:
                cleanup_error = str(error)
                if process.poll() is None:
                    try:
                        close_test_window(process.pid)
                    except Exception as close_error:
                        cleanup_error += "；发送正常关闭消息失败：" + str(close_error)
                    try:
                        process.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        cleanup_error = f"测试后台未完成正常退出，测试进程 PID 为 {process.pid}。未强制终止进程；请先确认测试后台退出及页面恢复。"
                if process.poll() is None and failure is None:
                    failure = RuntimeError(cleanup_error)
        if process is not None and process.poll() is not None and process.returncode != 0 and failure is None:
            failure = RuntimeError(f"测试后台异常退出，退出码 {process.returncode}")
        if process is not None and process.poll() is not None and port is not None:
            try:
                cleaned = probe_pages(port)
                theme_remains = any(any(page[key] for key in ("themeState", "active", "themeStyleNode", "themeSheetCount", "themeBootstrap")) for page in cleaned["main"])
                pet_remains = any(any(page[key] for key in ("petStyle", "petState", "petStyleNode", "petBootstrap")) for page in cleaned["pet"])
                if not cleaned["main"] or not cleaned["pet"] or theme_remains or pet_remains:
                    raise RuntimeError("测试后台退出后仍有样式资源，或对应页面已关闭而无法验证清理")
                atomic_json(audit / "pages.after-exit.json", cleaned, run_id)
                cleanup_verified = True
            except Exception as error:
                if failure is None:
                    failure = error
    report = {"passed": failure is None and final_pages is not None, "testId": run_id, "baselineRevision": revision,
              "dataDirectory": str(directory), "auditDirectory": str(audit), "cleaned": cleanup_verified,
              "processExited": process is not None and process.poll() is not None}
    if failure is not None:
        report["error"] = str(failure)
    if cleanup_error is not None:
        report["cleanupMessage"] = cleanup_error
    atomic_json(audit / "result.json", report, run_id)
    print(json.dumps(report, ensure_ascii=False))
    if failure is not None:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
