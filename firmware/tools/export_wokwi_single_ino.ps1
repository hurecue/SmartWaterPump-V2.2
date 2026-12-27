<#
.SYNOPSIS
    将整个多文件固件打包为单个自包含的 wokwi_sketch.ino，便于一键复制粘贴到 Wokwi 网页版在线仿真。
.EXAMPLE
    .\tools\export_wokwi_single_ino.ps1
#>

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
$OutDir   = Join-Path $RepoRoot "wokwi_web"
$OutFile  = Join-Path $OutDir "wokwi_sketch.ino"

if (-not (Test-Path $OutDir)) {
    New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
}

# 按拓扑依赖顺序内联全部头文件与实现文件，保持单文件 100% 等价编译
$OrderedFiles = @(
    "include\pins.h",
    "include\config.h",
    "src\storage.h",
    "src\encoder.h",
    "src\pump_ctrl.h",
    "src\battery.h",
    "src\audio_led.h",
    "src\ui_oled.h",
    "src\storage.cpp",
    "src\encoder.cpp",
    "src\pump_ctrl.cpp",
    "src\battery.cpp",
    "src\audio_led.cpp",
    "src\ui_oled.cpp",
    "src\main.cpp"
)

# 收集并去重顶层系统头文件，防止 Arduino/Wokwi 预处理器插入原型时顺序错位
$sysIncludes = New-Object System.Collections.Generic.List[string]
$seenSysInc  = New-Object 'System.Collections.Generic.HashSet[string]'
$sections    = New-Object System.Collections.Generic.List[string]

foreach ($rel in $OrderedFiles) {
    $full  = Join-Path $RepoRoot $rel
    $lines = Get-Content -Path $full -Encoding UTF8
    $kept  = New-Object System.Collections.Generic.List[string]

    $inConditionalBlock = 0
    foreach ($line in $lines) {
        if ($line -match '^\s*#\s*(if|ifdef|ifndef)\b') { $inConditionalBlock++ }
        elseif ($line -match '^\s*#\s*endif\b' -and $inConditionalBlock -gt 0) { $inConditionalBlock-- }

        if ($line -match '^\s*#pragma\s+once\s*$') {
            continue
        }
        if ($line -match '^\s*#include\s+"[^"]+"\s*$') {
            continue
        }
        # 仅提纯顶层无条件 #include <...>（保留 #ifdef __has_include 等条件块内 include 原样）
        if ($inConditionalBlock -eq 0 -and $line -match '^\s*(#include\s+<[^>]+>)\s*$') {
            $incStmt = $Matches[1]
            if ($seenSysInc.Add($incStmt)) {
                $sysIncludes.Add($incStmt)
            }
            continue
        }
        $kept.Add($line)
    }

    $body = ($kept -join "`r`n").Trim()
    $sections.Add("// -------------------- BEGIN: $rel --------------------`r`n$body`r`n// -------------------- END: $rel --------------------")
}

$sb = New-Object System.Text.StringBuilder
[void]$sb.AppendLine("// ============================================================================")
[void]$sb.AppendLine("// SmartWaterPump V2.2 - Wokwi 网页版一键仿真单文件草图 (由源码自动合并生成)")
[void]$sb.AppendLine("// 请同步将项目根目录的 diagram.json 与 libraries.txt (U8g2) 粘贴到 Wokwi 项目")
[void]$sb.AppendLine("// ============================================================================")
[void]$sb.AppendLine("")
foreach ($inc in $sysIncludes) {
    [void]$sb.AppendLine($inc)
}
[void]$sb.AppendLine("")
foreach ($sec in $sections) {
    [void]$sb.AppendLine($sec)
    [void]$sb.AppendLine("")
}

$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText($OutFile, $sb.ToString(), $utf8NoBom)

# 同步复制 diagram.json 与 libraries.txt 到 wokwi_web/ 方便一站取用
Copy-Item -Path (Join-Path $RepoRoot "diagram.json")  -Destination (Join-Path $OutDir "diagram.json")  -Force
Copy-Item -Path (Join-Path $RepoRoot "libraries.txt") -Destination (Join-Path $OutDir "libraries.txt") -Force

Write-Host "[OK] Wokwi 网页版单文件包已生成至: $OutDir" -ForegroundColor Green
Write-Host "  - wokwi_sketch.ino (全选复制粘贴到 Wokwi sketch.ino)" -ForegroundColor Cyan
Write-Host "  - diagram.json     (全选复制粘贴到 Wokwi diagram.json)" -ForegroundColor Cyan
Write-Host "  - libraries.txt    (在 Wokwi Library Manager 添加 U8g2)" -ForegroundColor Cyan
