"""把已部署的 Qt 便携目录和源码打入一个免安装启动文件。"""
from pathlib import Path
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import zipfile

parser = argparse.ArgumentParser()
parser.add_argument("--app-dir", type=Path, required=True)
parser.add_argument("--runtime-exe", type=Path, required=True)
parser.add_argument("--compiler-dir", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
parser.add_argument("--work-dir", type=Path, required=True)
args = parser.parse_args()
source = Path(__file__).resolve().parent
work = args.work_dir.resolve()
work.mkdir(parents=True, exist_ok=True)
archive = work / "payload.zip"
for required in ("CodexPetStyle.exe", "CodexAppearanceHost.exe", "Qt6Core.dll", "imageformats/qwebp.dll", "tls/qschannelbackend.dll", "Qt6Network.dll", "源码/main.cpp", "许可/Dream-Skin-MIT.txt"):
    if not (args.app_dir / required).is_file():
        raise FileNotFoundError("打包目录缺少必要文件：" + required)
with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as package:
    for file in sorted(args.app_dir.rglob("*")):
        relative = file.relative_to(args.app_dir)
        if not file.is_file() or file.name in {"连接日志.txt", "界面日志.txt"} or ".codex-tmp" in relative.parts:
            continue
        if relative == Path("CodexPetStyle.exe"):
            file = args.runtime_exe
        package.write(file, relative)
tag = "v3.0-" + hashlib.sha256(archive.read_bytes()).hexdigest()[:16]
(work / "bundle_info.hpp").write_text(
    '#pragma once\ninline constexpr wchar_t BundleTag[] = L"' + tag + '";\n'
    'inline constexpr char BundleTagUtf8[] = "' + tag + '";\n', "utf8")
shutil.copy2(source.parent / "branding/app-icon.ico", work / "pet-style.ico")
shutil.copy2(source / "single-file.manifest", work / "single-file.manifest")
(work / "launcher.rc").write_text('''#pragma code_page(65001)
1 ICON "pet-style.ico"
101 RCDATA "payload.zip"
1 24 "single-file.manifest"
1 VERSIONINFO
FILEVERSION 3,0,12,0
PRODUCTVERSION 3,0,12,0
FILEOS 0x40004
FILETYPE 0x1
BEGIN
 BLOCK "StringFileInfo"
 BEGIN
  BLOCK "080404B0"
  BEGIN
   VALUE "FileDescription", "Codex-Skin-Plus（免安装）\\0"
   VALUE "ProductName", "Codex-Skin-Plus\\0"
   VALUE "FileVersion", "3.0.12.0\\0"
   VALUE "ProductVersion", "3.0.12.0\\0"
  END
 END
 BLOCK "VarFileInfo"
 BEGIN
  VALUE "Translation", 0x0804, 1200
 END
END
''', "utf8")
compiler = args.compiler_dir.resolve() / "bin"
env = os.environ.copy()
env["PATH"] = str(compiler) + os.pathsep + env["PATH"]
subprocess.run([str(compiler / "windres.exe"), "--codepage=65001", "-i", "launcher.rc", "-o", "launcher-resource.o"],
    cwd=work, env=env, check=True)
args.output.parent.mkdir(parents=True, exist_ok=True)
subprocess.run([str(compiler / "g++.exe"), "-std=c++17", "-O2", "-static", "-municode", "-mwindows",
    "-finput-charset=UTF-8", "-I", str(work), str(source / "launcher.cpp"), str(work / "launcher-resource.o"),
    "-o", str(args.output.resolve()), "-lshell32", "-lole32", "-luser32", "-luuid"], env=env, check=True)
print(json.dumps({"文件": str(args.output), "大小MB": round(args.output.stat().st_size/1024**2,1), "缓存版本": tag}, ensure_ascii=False))
