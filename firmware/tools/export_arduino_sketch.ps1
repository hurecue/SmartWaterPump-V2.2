<#
.SYNOPSIS
    一键将标准 PlatformIO 固件工程导出为 Arduino IDE 可直接打开编译的 Sketch 目录。
.EXAMPLE
    .\tools\export_arduino_sketch.ps1
#>

$ErrorActionPreference = "Stop"

$RepoRoot  = Split-Path -Parent $PSScriptRoot
$OutDir    = Join-Path $RepoRoot "arduino_sketch\SmartWaterPump_V2_2"

if (Test-Path $OutDir) {
    Remove-Item -Path $OutDir -Recurse -Force
}
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null

# 复制 include/ 下所有头文件
Get-ChildItem -Path (Join-Path $RepoRoot "include") -Filter "*.h" | ForEach-Object {
    Copy-Item -Path $_.FullName -Destination (Join-Path $OutDir $_.Name) -Force
}

# 复制 src/ 下所有源文件，并将 main.cpp 重命名为与目录同名的 .ino
Get-ChildItem -Path (Join-Path $RepoRoot "src") -File | ForEach-Object {
    if ($_.Name -eq "main.cpp") {
        Copy-Item -Path $_.FullName -Destination (Join-Path $OutDir "SmartWaterPump_V2_2.ino") -Force
    } else {
        Copy-Item -Path $_.FullName -Destination (Join-Path $OutDir $_.Name) -Force
    }
}

Write-Host "[OK] Arduino IDE Sketch 已导出至: $OutDir" -ForegroundColor Green
Write-Host "请用 Arduino IDE 打开: $(Join-Path $OutDir 'SmartWaterPump_V2_2.ino')" -ForegroundColor Cyan
