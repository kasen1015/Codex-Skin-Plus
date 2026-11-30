# 使用 Qt 6.8.3、MinGW 13.1、CMake 和 Ninja 构建及部署便携程序。
param(
    [Parameter(Mandatory=$true)][string]$QtDirectory,
    [Parameter(Mandatory=$true)][string]$CompilerDirectory,
    [Parameter(Mandatory=$true)][string]$CMakeExecutable,
    [Parameter(Mandatory=$true)][string]$NinjaExecutable,
    [switch]$BuildTests
)
$ErrorActionPreference = 'Stop'
$sourceDirectory = $PSScriptRoot
$buildDirectory = Join-Path $sourceDirectory '.codex-tmp/qt-build'
$deployDirectory = Join-Path $buildDirectory '便携程序'
$compiler = Join-Path $CompilerDirectory 'bin/g++.exe'
$cCompiler = Join-Path $CompilerDirectory 'bin/gcc.exe'
$qtBin = Join-Path $QtDirectory 'bin'
$compilerBin = Join-Path $CompilerDirectory 'bin'
$testOption = if ($BuildTests) { 'ON' } else { 'OFF' }

# 编译进程临时使用工具链路径，不修改系统环境，也不要求使用者配置环境变量。
& $CMakeExecutable -E env --modify "PATH=path_list_prepend:$compilerBin" --modify "PATH=path_list_prepend:$qtBin" -- $CMakeExecutable `
    -S $sourceDirectory -B $buildDirectory -G Ninja "-DCMAKE_MAKE_PROGRAM=$NinjaExecutable" `
    "-DCMAKE_C_COMPILER=$cCompiler" "-DCMAKE_CXX_COMPILER=$compiler" "-DCMAKE_PREFIX_PATH=$QtDirectory" -DCMAKE_BUILD_TYPE=Release "-DPETSTYLE_BUILD_TESTS=$testOption"
if ($LASTEXITCODE -ne 0) { throw 'Qt 工程配置失败' }
& $CMakeExecutable -E env --modify "PATH=path_list_prepend:$compilerBin" --modify "PATH=path_list_prepend:$qtBin" -- $CMakeExecutable --build $buildDirectory --parallel 4
if ($LASTEXITCODE -ne 0) { throw 'Qt 程序编译失败' }
New-Item -ItemType Directory -Force $deployDirectory | Out-Null
Copy-Item -LiteralPath (Join-Path $buildDirectory 'CodexPetStyle.exe') -Destination $deployDirectory
Copy-Item -LiteralPath (Join-Path $buildDirectory 'CodexAppearanceHost.exe') -Destination $deployDirectory
& $CMakeExecutable -E env --modify "PATH=path_list_prepend:$compilerBin" --modify "PATH=path_list_prepend:$qtBin" -- `
    (Join-Path $qtBin 'windeployqt.exe') --release --compiler-runtime --no-opengl-sw --skip-plugin-types qmltooling,generic,networkinformation,tls `
    --translations zh_CN --qmldir $sourceDirectory (Join-Path $deployDirectory 'CodexPetStyle.exe')
if ($LASTEXITCODE -ne 0) { throw 'Qt 运行库部署失败' }
$utf8 = [System.Text.UTF8Encoding]::new($false)
[System.IO.File]::WriteAllText((Join-Path $deployDirectory 'qt.conf'), "[Paths]`nPrefix=.`nPlugins=.`nQmlImports=qml`nTranslations=translations`n", $utf8)
foreach ($name in @('样式配置.json', '外观方案.json')) {
    $existing = Join-Path (Join-Path $sourceDirectory '默认配置') $name
    $target = Join-Path $deployDirectory $name
    if ((Test-Path -LiteralPath $existing) -and !(Test-Path -LiteralPath $target)) {
        Copy-Item -LiteralPath $existing -Destination $target
    }
}
# 源码和许可随便携程序一起交付，单文件打包器不再依赖工作区中的旧版产物。
Copy-Item -LiteralPath (Join-Path $sourceDirectory '许可') -Destination $deployDirectory -Recurse -Force
$sourceCopy = Join-Path $deployDirectory '源码'
New-Item -ItemType Directory -Force $sourceCopy | Out-Null
Get-ChildItem -LiteralPath $sourceDirectory -Force | Where-Object { $_.Name -ne '.codex-tmp' } | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $sourceCopy -Recurse -Force
}
if (!(Test-Path -LiteralPath (Join-Path $deployDirectory 'imageformats/qwebp.dll'))) { throw '便携程序缺少 WebP 图片插件' }
Write-Output "编译完成：$deployDirectory"
