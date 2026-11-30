"""在独立目录验证单文件包首次展开、中文路径和配置保留，不启动桌宠连接。"""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument("--launcher", type=Path, required=True)
parser.add_argument("--test-dir", type=Path, required=True)
parser.add_argument("--next-launcher", type=Path, help="可选：用另一个缓存版本的启动器检查跨版本展开")
args = parser.parse_args()
assert args.launcher.is_file(), "单文件启动程序尚未生成"
source = (Path(__file__).resolve().parents[1] / "launcher/launcher.cpp").read_text("utf8")
entry = source[source.index("int WINAPI wWinMain"):]
# 不启动正式后台也能检查更新入口顺序：新包必须先落盘，随后才允许唤醒旧实例。
assert entry.index("PrepareRuntime(") < entry.index("OpenEventW("), "已有后台不应阻止新版展开"
assert "SameExecutable(existing, executable)" in entry, "唤醒前必须核对正在运行的实际版本"
assert "GetNamedPipeServerProcessId" in source and "ProcessIdToSessionId" in source and "EqualSid" in source, "需准确识别正式后台并核对会话与账户"
assert "TerminateProcess" not in entry, "更新入口不能擅自终止正在运行的后台"
root = args.test_dir.resolve() / "中文路径 单文件验证"
command = [str(args.launcher.resolve()), "--prepare-only", str(root)]
subprocess.run(command, timeout=60, check=True)
runtimes = list((root / "runtime").glob("*/CodexPetStyle.exe"))
assert len(runtimes) == 1, runtimes
runtime = runtimes[0].parent
for name in ("Qt6Core.dll", "CodexAppearanceHost.exe", "imageformats/qwebp.dll", "platforms/qwindows.dll", "qt.conf"):
    assert (runtime / name).is_file(), name
assert not (runtime / "Qt6Widgets.dll").exists(), "界面不应部署无用的 Widgets 库"
assert (runtime / "源码/host_main.cpp").is_file()
assert (runtime / "源码/main.cpp").is_file()
assert (runtime / "许可/LGPL-3.0-only.txt").is_file()
config_file = root / "settings/样式配置.json"
config = json.loads(config_file.read_text("utf8"))
config["width"] = 231
config_file.write_text(json.dumps(config, ensure_ascii=False), "utf8")
scheme_file = root / "settings/外观方案.json"
scheme_before = scheme_file.read_bytes()
binary_before = (runtimes[0].stat().st_mtime_ns, hashlib.sha256(runtimes[0].read_bytes()).hexdigest())
subprocess.run(command, timeout=60, check=True)
assert json.loads(config_file.read_text("utf8"))["width"] == 231, "重复启动覆盖了用户配置"
assert scheme_file.read_bytes() == scheme_before, "重复启动覆盖了方案列表"
assert (runtimes[0].stat().st_mtime_ns, hashlib.sha256(runtimes[0].read_bytes()).hexdigest()) == binary_before, "重复启动重复解压了运行库"
if args.next_launcher:
    assert args.next_launcher.is_file(), "另一个缓存版本的启动器不存在"
    subprocess.run([str(args.next_launcher.resolve()), "--prepare-only", str(root)], timeout=60, check=True)
    updated = list((root / "runtime").glob("*/CodexPetStyle.exe"))
    assert len(updated) == 2, "跨版本检查需要两份具有不同缓存版本的单文件程序"
    assert (runtimes[0].stat().st_mtime_ns, hashlib.sha256(runtimes[0].read_bytes()).hexdigest()) == binary_before, "新版展开改动了旧运行目录"
    assert json.loads(config_file.read_text("utf8"))["width"] == 231 and scheme_file.read_bytes() == scheme_before, "新版展开覆盖用户配置"
print("单文件展开、中文路径、运行库、许可源码、重复启动复用、用户配置保留及版本检查顺序通过")
