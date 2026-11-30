"""验证 Windows 原生 HTTP、WebSocket 分片和恢复指令，不启动或操作 Codex。"""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import base64
import hashlib
import json
import socket
import struct
import subprocess
import threading
import argparse

methods = []


def exact(stream, size):
    result = b""
    while len(result) < size:
        chunk = stream.recv(size - len(result))
        if not chunk:
            raise EOFError()
        result += chunk
    return result


def receive(stream):
    header = exact(stream, 2)
    opcode, length = header[0] & 15, header[1] & 127
    if opcode == 8:
        raise EOFError()
    if length == 126:
        length = struct.unpack("!H", exact(stream, 2))[0]
    elif length == 127:
        length = struct.unpack("!Q", exact(stream, 8))[0]
    mask = exact(stream, 4) if header[1] & 128 else None
    data = exact(stream, length)
    if mask:
        data = bytes(value ^ mask[index % 4] for index, value in enumerate(data))
    return json.loads(data)


def frame(data, opcode=1, final=True):
    size = len(data)
    header = bytes([(128 if final else 0) | opcode])
    if size < 126:
        header += bytes([size])
    else:
        header += bytes([126]) + struct.pack("!H", size)
    return header + data


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/json/list":
            body = json.dumps([{"webSocketDebuggerUrl": "ws://127.0.0.1:9337/devtools/page/TEST-1"}]).encode()
            self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path != "/devtools/page/TEST-1":
            self.send_error(404)
            return
        key = self.headers["Sec-WebSocket-Key"]
        digest = hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()
        self.send_response(101)
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", base64.b64encode(digest).decode())
        self.end_headers()
        try:
            while True:
                request = receive(self.connection)
                method = request["method"]
                methods.append(method)
                if method == "Runtime.evaluate":
                    restoring = request["params"]["expression"].endswith("('', '', true)")
                    value = {"restored": True} if restoring else {"surface": True, "applied": True}
                    result = {"result": {"type": "object", "value": value}}
                elif method == "Page.addScriptToEvaluateOnNewDocument":
                    result = {"identifier": "test-registration"}
                else:
                    result = {}
                event = json.dumps({"method": "Runtime.executionContextCreated", "params": {}}).encode()
                self.connection.sendall(frame(event))
                payload = json.dumps({"id": request["id"], "result": result}).encode()
                middle = len(payload) // 2
                self.connection.sendall(frame(payload[:middle], final=False) + frame(payload[middle:], opcode=0))
        except (EOFError, ConnectionError, socket.timeout):
            pass
        self.close_connection = True


parser = argparse.ArgumentParser()
parser.add_argument("--tool", type=Path, required=True)
parser.add_argument("--data-dir", type=Path, required=True)
args = parser.parse_args()
root = args.data_dir.resolve()
server = ThreadingHTTPServer(("127.0.0.1", 9337), Handler)
thread = threading.Thread(target=server.serve_forever, daemon=True)
thread.start()
try:
    result = subprocess.run([str(args.tool.resolve()), "--data-dir", str(root), "--protocol-test"], timeout=25)
    assert result.returncode == 0, result.returncode
    assert methods == ["Runtime.enable", "Runtime.evaluate", "Page.addScriptToEvaluateOnNewDocument",
                       "Page.removeScriptToEvaluateOnNewDocument", "Runtime.evaluate"], methods
    print("HTTP读取、WebSocket分片、事件过滤、样式恢复协议通过")
finally:
    server.shutdown()
    server.server_close()
