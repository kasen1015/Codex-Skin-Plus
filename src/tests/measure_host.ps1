# 测量指定后台的稳定工作集和按整机逻辑处理器折算的空闲 CPU，不改变程序或系统设置。
param(
    [Parameter(Mandatory=$true)][int]$HostProcessId,
    [Parameter(Mandatory=$true)][string]$OutputFile,
    [int]$Seconds = 30
)
$ErrorActionPreference = 'Stop'
if ($Seconds -lt 5 -or $Seconds -gt 60) { throw '采样时长必须在 5 到 60 秒之间' }
$process = Get-Process -Id $HostProcessId
if ($process.ProcessName -ne 'CodexAppearanceHost') { throw '目标不是整合版后台进程' }
$processors = (Get-CimInstance Win32_ComputerSystem).NumberOfLogicalProcessors
$startCpu = $process.TotalProcessorTime.TotalSeconds
$clock = [Diagnostics.Stopwatch]::StartNew()
$samples = @()
for ($index = 0; $index -lt $Seconds; $index++) {
    Start-Sleep -Seconds 1
    $process.Refresh()
    $samples += [pscustomobject]@{
        second = $clock.Elapsed.TotalSeconds
        workingSet = $process.WorkingSet64
        privateBytes = $process.PrivateMemorySize64
        cpuSeconds = $process.TotalProcessorTime.TotalSeconds
    }
}
$elapsed = $clock.Elapsed.TotalSeconds
$loaded = @($process.Modules | ForEach-Object {$_.ModuleName})
$result = [pscustomobject]@{
    processId = $HostProcessId
    elapsedSeconds = $elapsed
    logicalProcessors = $processors
    machineCpuPercent = 100 * ($samples[-1].cpuSeconds - $startCpu) / $elapsed / $processors
    workingSetMax = ($samples | Measure-Object workingSet -Maximum).Maximum
    workingSetMin = ($samples | Measure-Object workingSet -Minimum).Minimum
    qtLoaded = @($loaded | Where-Object {$_ -like 'Qt6*'}).Count -gt 0
    samples = $samples
}
$json = $result | ConvertTo-Json -Depth 5
[IO.File]::WriteAllText([IO.Path]::GetFullPath($OutputFile), $json, [Text.UTF8Encoding]::new($false))
$result | Select-Object processId,elapsedSeconds,logicalProcessors,machineCpuPercent,workingSetMax,workingSetMin,qtLoaded | ConvertTo-Json
