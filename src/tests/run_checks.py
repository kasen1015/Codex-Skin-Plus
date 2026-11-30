"""在独立目录验证 Qt 界面；必须明确传入程序和运行库目录。"""
from pathlib import Path
import argparse
import json
import os
import shutil
import subprocess
import uuid

parser = argparse.ArgumentParser()
parser.add_argument("--tool", type=Path, required=True)
parser.add_argument("--qt-bin", type=Path, required=True)
parser.add_argument("--compiler-bin", type=Path, required=True)
parser.add_argument("--config-dir", type=Path, help="可选的既有配置目录；省略时验证首次启动默认配置")
parser.add_argument("--data-dir", type=Path, required=True)
parser.add_argument("--platform", choices=("windows", "offscreen"), help="Qt 检查平台")
parser.add_argument("--test-id", default="ui-check-" + uuid.uuid4().hex[:12], help="隔离界面单例标识")
args = parser.parse_args()
args.data_dir.mkdir(parents=True, exist_ok=True)
if args.config_dir is not None:
    for name in ("样式配置.json", "外观方案.json"):
        shutil.copy2(args.config_dir / name, args.data_dir / name)
env = os.environ.copy()
env["PATH"] = str(args.qt_bin.resolve()) + os.pathsep + str(args.compiler_bin.resolve()) + os.pathsep + env["PATH"]
command = [str(args.tool.resolve()), "--data-dir", str(args.data_dir.resolve()), "--test-id", args.test_id]
if args.platform:
    command.extend(["-platform", args.platform])
result = subprocess.run(command, env=env, timeout=30)
report = args.data_dir / "qt-test-result.json"
if result.returncode:
    for path in (report, args.data_dir / "界面日志.txt"):
        if path.exists():
            print(path.read_text("utf8"))
    raise SystemExit(result.returncode)
checks = json.loads(report.read_text("utf8"))
assert checks and all(value is True for value in checks.values()), checks
assert checks.get("independentUi") is True, "未验证设置界面独立退出"
print("方案保存、草稿重读、输入校验、取色、两页滚动边界及设置界面独立退出检查通过")
