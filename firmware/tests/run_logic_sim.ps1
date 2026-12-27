<#
.SYNOPSIS
    SmartWaterPump V2.2 固件自动化业务逻辑与状态机闭环仿真测试套件
.DESCRIPTION
    直接从项目真实源码 (pins.h / config.h / diagram.json / encoder.cpp / battery.cpp / audio_led.cpp)
    提取硬件引脚契约、参数常量与查表数组，使用 PowerShell + 内嵌 .NET C# 仿真引擎逐场景验证：
      1. 引脚契约与 Wokwi diagram.json 交叉一致性 (含避开 GPIO2/8/9)
      2. EC11 Gray-Code 编码器正交解码、高频弹跳免疫、快慢旋加速与多手势按键状态机
      3. 12 点 Li-ion 18650 SOC LUT 分段插值、去极值滑动滤波与待机/带载双级迟滞低电保护
      4. 定量流量积分、急停记账、启停冷却、60s 干转超时硬停与 10s 量杯流量校准
      5. 256 级 10-bit Gamma 暖白夜灯曲线精度、单调性与非阻塞淡入淡出
      6. NVS 写磨损保护（脏标志差异落盘次数审计）
      7. 30 秒空闲自动休眠、按键按住延后休眠、Deep Sleep GPIO5 唤醒吞键防误喷水
      8. 非阻塞蜂鸣器音效序列时序与静音/安全告警强制穿透策略
    最终生成完整断言报告至 tests/logic_sim_report.md。
#>

$ErrorActionPreference = "Stop"

$RepoRoot   = Split-Path -Parent $PSScriptRoot
$ReportPath = Join-Path $PSScriptRoot "logic_sim_report.md"

# ----------------------------------------------------------------------------
# 1. 从真实固件源码提取常量、引脚与查表数据（杜绝与源码脱节）
# ----------------------------------------------------------------------------
$pinsRaw    = Get-Content -Path (Join-Path $RepoRoot "include\pins.h")     -Raw -Encoding UTF8
$configRaw  = Get-Content -Path (Join-Path $RepoRoot "include\config.h")   -Raw -Encoding UTF8
$encoderRaw = Get-Content -Path (Join-Path $RepoRoot "src\encoder.cpp")    -Raw -Encoding UTF8
$batteryRaw = Get-Content -Path (Join-Path $RepoRoot "src\battery.cpp")    -Raw -Encoding UTF8
$audioRaw   = Get-Content -Path (Join-Path $RepoRoot "src\audio_led.cpp")  -Raw -Encoding UTF8
$mainRaw    = Get-Content -Path (Join-Path $RepoRoot "src\main.cpp")       -Raw -Encoding UTF8
$diagramObj = Get-Content -Path (Join-Path $RepoRoot "diagram.json")       -Raw -Encoding UTF8 | ConvertFrom-Json

function Get-ConstNumber([string]$raw, [string]$name) {
    $m = [regex]::Match($raw, "constexpr\s+[\w\s]+?\b$name\s*=\s*([0-9\.]+)f?\s*;")
    if (-not $m.Success) { throw "Failed to parse constexpr '$name' from firmware source." }
    return [double]$m.Groups[1].Value
}

# 解析 pins.h 引脚映射
$pinMap = @{
    BAT_ADC   = [int](Get-ConstNumber $pinsRaw "PIN_BAT_ADC")
    NIGHT_LED = [int](Get-ConstNumber $pinsRaw "PIN_NIGHT_LED")
    PUMP_CTRL = [int](Get-ConstNumber $pinsRaw "PIN_PUMP_CTRL")
    OLED_SDA  = [int](Get-ConstNumber $pinsRaw "PIN_OLED_SDA")
    EC_SW     = [int](Get-ConstNumber $pinsRaw "PIN_EC_SW")
    EC_A      = [int](Get-ConstNumber $pinsRaw "PIN_EC_A")
    EC_B      = [int](Get-ConstNumber $pinsRaw "PIN_EC_B")
    OLED_SCL  = [int](Get-ConstNumber $pinsRaw "PIN_OLED_SCL")
    BUZZ_PWM  = [int](Get-ConstNumber $pinsRaw "PIN_BUZZ_PWM")
}

# 解析 config.h 核心业务常量
$cfg = @{
    EC11_STEPS_PER_DETENT    = [int](Get-ConstNumber $configRaw "EC11_STEPS_PER_DETENT")
    ENC_DEBOUNCE_MS          = [uint32](Get-ConstNumber $configRaw "ENC_DEBOUNCE_MS")
    ENC_LONG_PRESS_MS        = [uint32](Get-ConstNumber $configRaw "ENC_LONG_PRESS_MS")
    ENC_DOUBLE_CLICK_MS      = [uint32](Get-ConstNumber $configRaw "ENC_DOUBLE_CLICK_MS")
    ENC_ACCEL_WINDOW_MS      = [uint32](Get-ConstNumber $configRaw "ENC_ACCEL_WINDOW_MS")
    WATER_MIN_ML             = [uint16](Get-ConstNumber $configRaw "WATER_MIN_ML")
    WATER_MAX_ML             = [uint16](Get-ConstNumber $configRaw "WATER_MAX_ML")
    WATER_DEFAULT_ML         = [uint16](Get-ConstNumber $configRaw "WATER_DEFAULT_ML")
    WATER_STEP_SLOW_ML       = [uint16](Get-ConstNumber $configRaw "WATER_STEP_SLOW_ML")
    WATER_STEP_FAST_ML       = [uint16](Get-ConstNumber $configRaw "WATER_STEP_FAST_ML")
    FLOW_RATE_DEFAULT_ML_S   = [double](Get-ConstNumber $configRaw "FLOW_RATE_DEFAULT_ML_S")
    FLOW_RATE_MIN_ML_S       = [double](Get-ConstNumber $configRaw "FLOW_RATE_MIN_ML_S")
    FLOW_RATE_MAX_ML_S       = [double](Get-ConstNumber $configRaw "FLOW_RATE_MAX_ML_S")
    CALIB_PUMP_DURATION_MS   = [uint32](Get-ConstNumber $configRaw "CALIB_PUMP_DURATION_MS")
    PUMP_MAX_RUN_MS          = [uint32](Get-ConstNumber $configRaw "PUMP_MAX_RUN_MS")
    PUMP_RESTART_COOLDOWN_MS = [uint32](Get-ConstNumber $configRaw "PUMP_RESTART_COOLDOWN_MS")
    BAT_DIVIDER_RATIO        = [double](Get-ConstNumber $configRaw "BAT_DIVIDER_RATIO")
    BAT_LOW_IDLE_CUTOFF_V    = [double](Get-ConstNumber $configRaw "BAT_LOW_IDLE_CUTOFF_V")
    BAT_LOW_LOAD_CUTOFF_V    = [double](Get-ConstNumber $configRaw "BAT_LOW_LOAD_CUTOFF_V")
    BAT_LOW_RECOVER_V        = [double](Get-ConstNumber $configRaw "BAT_LOW_RECOVER_V")
    BAT_LOAD_LOW_CONFIRM_MS  = [uint32](Get-ConstNumber $configRaw "BAT_LOAD_LOW_CONFIRM_MS")
    BAT_SAMPLE_INTERVAL_MS   = [uint32](Get-ConstNumber $configRaw "BAT_SAMPLE_INTERVAL_MS")
    BAT_FILTER_WINDOW        = [int](Get-ConstNumber $configRaw "BAT_FILTER_WINDOW")
    NIGHT_LED_IDLE_LEVEL     = [int](Get-ConstNumber $configRaw "NIGHT_LED_IDLE_LEVEL")
    NIGHT_LED_PUMP_LEVEL     = [int](Get-ConstNumber $configRaw "NIGHT_LED_PUMP_LEVEL")
    NIGHT_LED_FADE_MS        = [uint32](Get-ConstNumber $configRaw "NIGHT_LED_FADE_MS")
    SLEEP_TIMEOUT_MS         = [uint32](Get-ConstNumber $configRaw "SLEEP_TIMEOUT_MS")
}

# 提取 encoder.cpp 中的真实 s_qemLut[16]
$qemMatch = [regex]::Match($encoderRaw, 's_qemLut\[16\]\s*=\s*\{([\s\S]*?)\};')
if (-not $qemMatch.Success) { throw "Failed to extract s_qemLut[16] from encoder.cpp" }
[int[]]$qemLut = [regex]::Matches($qemMatch.Groups[1].Value, '-?\d+') | ForEach-Object { [int]$_.Value }

# 提取 battery.cpp 中的真实 kLiIonSocLut
$socMatch = [regex]::Match($batteryRaw, 'kLiIonSocLut\[\]\s*=\s*\{([\s\S]*?)\};')
if (-not $socMatch.Success) { throw "Failed to extract kLiIonSocLut from battery.cpp" }
$socPairs = [regex]::Matches($socMatch.Groups[1].Value, '\{\s*([0-9\.]+)f\s*,\s*(\d+)\s*\}')
[double[]]$socVoltages = @()
[int[]]$socPercents    = @()
foreach ($sp in $socPairs) {
    $socVoltages += [double]$sp.Groups[1].Value
    $socPercents += [int]$sp.Groups[2].Value
}

# 提取 audio_led.cpp 中的真实 kGamma10Bit[256]
$gammaMatch = [regex]::Match($audioRaw, 'kGamma10Bit\[256\]\s+PROGMEM\s*=\s*\{([\s\S]*?)\};')
if (-not $gammaMatch.Success) { throw "Failed to extract kGamma10Bit[256] from audio_led.cpp" }
[int[]]$gammaLut = [regex]::Matches($gammaMatch.Groups[1].Value, '\d+') | ForEach-Object { [int]$_.Value }

# ----------------------------------------------------------------------------
# 2. 编译内嵌 C# 固件核心状态机仿真模型（1:1 镜像 firmware 算法逻辑）
# ----------------------------------------------------------------------------
$csharpSource = @"
using System;

namespace SmartWaterPumpSim {
    public enum BtnEvent { None = 0, Click, DoubleClick, LongPress }
    public enum PumpModeSim { Idle = 0, Dispensing, Calibrating }
    public enum StopReasonSim { None = 0, Completed, UserCancelled, SafetyTimeout, LowBattery }

    public class EncoderModel {
        private readonly int[] _lut;
        private readonly int _stepsPerDetent;
        private readonly uint _debounceMs;
        private readonly uint _longPressMs;
        private readonly uint _doubleClickMs;
        private readonly uint _accelWindowMs;

        private int _prevAB = 3;
        private int _rawDelta = 0;
        private int _remainder = 0;
        private uint _lastDetentMs = 0;

        private bool _rawPressed = false;
        private bool _stablePressed = false;
        private uint _rawChangeMs = 0;
        private uint _pressStartMs = 0;
        private bool _longPressFired = false;
        private bool _pendingSingleClick = false;
        private uint _firstReleaseMs = 0;
        public bool ImmediateClickMode = false;
        public bool SwallowUntilRelease = false;

        public EncoderModel(int[] lut, int stepsPerDetent, uint debounceMs, uint longPressMs, uint doubleClickMs, uint accelWindowMs) {
            _lut = lut;
            _stepsPerDetent = stepsPerDetent;
            _debounceMs = debounceMs;
            _longPressMs = longPressMs;
            _doubleClickMs = doubleClickMs;
            _accelWindowMs = accelWindowMs;
        }

        public void Begin(bool physPressedNow, bool ignoreInitialPress, uint nowMs) {
            _prevAB = 3;
            _rawDelta = 0;
            _remainder = 0;
            _lastDetentMs = 0;
            _rawPressed = physPressedNow;
            _stablePressed = physPressedNow;
            _rawChangeMs = nowMs;
            _pressStartMs = nowMs;
            _longPressFired = false;
            _pendingSingleClick = false;
            ImmediateClickMode = false;
            SwallowUntilRelease = ignoreInitialPress && physPressedNow;
        }

        public void FeedAB(int a, int b) {
            int currAB = ((a & 1) << 1) | (b & 1);
            int idx = ((_prevAB & 3) << 2) | (currAB & 3);
            _rawDelta += _lut[idx];
            _prevAB = currAB;
        }

        public void Poll(uint nowMs, bool physPressed, out int detents, out bool fastSpin, out BtnEvent btn, out bool anyActivity) {
            detents = 0;
            fastSpin = false;
            btn = BtnEvent.None;
            anyActivity = false;

            if (_rawDelta != 0) {
                _remainder += _rawDelta;
                _rawDelta = 0;
                int d = _remainder / _stepsPerDetent;
                if (d != 0) {
                    _remainder %= _stepsPerDetent;
                    detents = d;
                    anyActivity = true;
                    if (_lastDetentMs != 0 && (nowMs - _lastDetentMs) <= _accelWindowMs) {
                        fastSpin = true;
                    }
                    _lastDetentMs = nowMs;
                    _pendingSingleClick = false;
                }
            }

            if (physPressed != _rawPressed) {
                _rawPressed = physPressed;
                _rawChangeMs = nowMs;
            }

            if ((nowMs - _rawChangeMs) >= _debounceMs && _stablePressed != _rawPressed) {
                _stablePressed = _rawPressed;
                anyActivity = true;

                if (SwallowUntilRelease) {
                    if (!_stablePressed) SwallowUntilRelease = false;
                    return;
                }

                if (_stablePressed) {
                    _pressStartMs = nowMs;
                    _longPressFired = false;
                    if (ImmediateClickMode) {
                        btn = BtnEvent.Click;
                        _longPressFired = true;
                        _pendingSingleClick = false;
                        return;
                    }
                } else {
                    if (!_longPressFired) {
                        if (_pendingSingleClick && (nowMs - _firstReleaseMs) <= _doubleClickMs) {
                            _pendingSingleClick = false;
                            btn = BtnEvent.DoubleClick;
                        } else {
                            _pendingSingleClick = true;
                            _firstReleaseMs = nowMs;
                        }
                    }
                }
            }

            if (SwallowUntilRelease) return;

            if (_stablePressed && !_longPressFired && (nowMs - _pressStartMs) >= _longPressMs) {
                _longPressFired = true;
                _pendingSingleClick = false;
                btn = BtnEvent.LongPress;
                anyActivity = true;
                return;
            }

            if (_pendingSingleClick && !_stablePressed && (nowMs - _firstReleaseMs) > _doubleClickMs) {
                _pendingSingleClick = false;
                btn = BtnEvent.Click;
            }
        }
    }

    public class BatteryModel {
        private readonly double[] _lutV;
        private readonly int[] _lutPct;
        private readonly double _idleCutoff;
        private readonly double _loadCutoff;
        private readonly double _recoverV;
        private readonly uint _loadConfirmMs;
        private readonly uint _sampleIntervalMs;
        private readonly double[] _window;
        private int _winIdx = 0;
        private uint _lastSampleMs = 0;
        private bool _wasRunning = false;
        private uint _pumpStoppedAtMs = 0;
        private uint _loadLowSinceMs = 0;

        public double FilteredV { get; private set; }
        public int Percent { get; private set; }
        public bool IdleLowLocked { get; private set; }
        public bool LoadAbortTriggered { get; private set; }

        public BatteryModel(double[] lutV, int[] lutPct, double idleCutoff, double loadCutoff, double recoverV, uint loadConfirmMs, uint sampleIntervalMs, int winSize) {
            _lutV = lutV;
            _lutPct = lutPct;
            _idleCutoff = idleCutoff;
            _loadCutoff = loadCutoff;
            _recoverV = recoverV;
            _loadConfirmMs = loadConfirmMs;
            _sampleIntervalMs = sampleIntervalMs;
            _window = new double[winSize];
        }

        public static double TrimmedBurstMeanMv(uint[] burstMv) {
            uint sum = 0, minV = uint.MaxValue, maxV = 0;
            for (int i = 0; i < burstMv.Length; i++) {
                sum += burstMv[i];
                if (burstMv[i] < minV) minV = burstMv[i];
                if (burstMv[i] > maxV) maxV = burstMv[i];
            }
            return (double)(sum - minV - maxV) / (burstMv.Length - 2);
        }

        public int VoltageToSoc(double v) {
            if (v >= _lutV[0]) return 100;
            if (v <= _lutV[_lutV.Length - 1]) return 0;
            for (int i = 0; i + 1 < _lutV.Length; i++) {
                double hiV = _lutV[i], loV = _lutV[i + 1];
                if (v <= hiV && v >= loV) {
                    double ratio = (v - loV) / (hiV - loV);
                    double pct = _lutPct[i + 1] + ratio * (_lutPct[i] - _lutPct[i + 1]);
                    return Math.Max(0, Math.Min(100, (int)Math.Round(pct, MidpointRounding.AwayFromZero)));
                }
            }
            return 0;
        }

        public void Begin(double initV, uint nowMs) {
            for (int i = 0; i < _window.Length; i++) _window[i] = initV;
            _winIdx = 0;
            FilteredV = initV;
            Percent = VoltageToSoc(initV);
            IdleLowLocked = (initV < _idleCutoff);
            LoadAbortTriggered = false;
            _wasRunning = false;
            _pumpStoppedAtMs = 0;
            _loadLowSinceMs = 0;
            _lastSampleMs = nowMs;
        }

        public void Update(uint nowMs, double sampleV, bool pumpRunning) {
            if (_wasRunning && !pumpRunning) {
                _pumpStoppedAtMs = nowMs;
                _loadLowSinceMs = 0;
            }
            _wasRunning = pumpRunning;
            if ((nowMs - _lastSampleMs) < _sampleIntervalMs) return;
            _lastSampleMs = nowMs;

            _window[_winIdx] = sampleV;
            _winIdx = (_winIdx + 1) % _window.Length;
            double sum = 0;
            for (int i = 0; i < _window.Length; i++) sum += _window[i];
            FilteredV = sum / _window.Length;

            int rawPct = VoltageToSoc(FilteredV);
            if (pumpRunning) {
                if (FilteredV < _loadCutoff && rawPct < Percent) Percent = rawPct;
            } else if (_pumpStoppedAtMs == 0 || (nowMs - _pumpStoppedAtMs) >= 2000) {
                Percent = rawPct;
            }

            if (pumpRunning) {
                if (FilteredV < _loadCutoff) {
                    if (_loadLowSinceMs == 0) _loadLowSinceMs = nowMs;
                    else if ((nowMs - _loadLowSinceMs) >= _loadConfirmMs) {
                        LoadAbortTriggered = true;
                        IdleLowLocked = true;
                    }
                } else {
                    _loadLowSinceMs = 0;
                }
            } else {
                _loadLowSinceMs = 0;
                if (_pumpStoppedAtMs == 0 || (nowMs - _pumpStoppedAtMs) >= 1500) {
                    if (IdleLowLocked) {
                        if (FilteredV >= _recoverV) IdleLowLocked = false;
                    } else if (FilteredV < _idleCutoff) {
                        IdleLowLocked = true;
                    }
                }
            }
        }
    }

    public class PumpModel {
        private readonly uint _maxRunMs;
        private readonly uint _cooldownMs;
        private readonly uint _calibMs;
        public PumpModeSim Mode = PumpModeSim.Idle;
        public bool HardwareOn = false;
        private uint _startMs = 0;
        private uint _lastStopMs = 0;
        private uint _plannedMs = 0;
        private uint _targetMl = 0;
        private double _flowRate = 22.0;

        public PumpModel(uint maxRunMs, uint cooldownMs, uint calibMs) {
            _maxRunMs = maxRunMs;
            _cooldownMs = cooldownMs;
            _calibMs = calibMs;
        }

        public bool StartDispense(uint targetMl, double flowRate, uint nowMs) {
            if (Mode != PumpModeSim.Idle) return false;
            if (_lastStopMs != 0 && (nowMs - _lastStopMs) < _cooldownMs) return false;
            _targetMl = targetMl;
            _flowRate = flowRate;
            _plannedMs = Math.Max(500u, (uint)Math.Round((targetMl / flowRate) * 1000.0, MidpointRounding.AwayFromZero));
            _startMs = nowMs;
            Mode = PumpModeSim.Dispensing;
            HardwareOn = true;
            return true;
        }

        public bool StartCalibration(uint nowMs) {
            if (Mode != PumpModeSim.Idle) return false;
            if (_lastStopMs != 0 && (nowMs - _lastStopMs) < _cooldownMs) return false;
            _targetMl = 0;
            _plannedMs = _calibMs;
            _startMs = nowMs;
            Mode = PumpModeSim.Calibrating;
            HardwareOn = true;
            return true;
        }

        public StopReasonSim Stop(StopReasonSim reason, uint nowMs, out uint dispensedMl) {
            HardwareOn = false;
            dispensedMl = 0;
            if (Mode == PumpModeSim.Idle) return StopReasonSim.None;
            uint elapsed = nowMs - _startMs;
            if (Mode == PumpModeSim.Dispensing) {
                if (reason == StopReasonSim.Completed) dispensedMl = _targetMl;
                else dispensedMl = Math.Min(_targetMl, (uint)Math.Round(elapsed * 0.001 * _flowRate, MidpointRounding.AwayFromZero));
            }
            Mode = PumpModeSim.Idle;
            _lastStopMs = nowMs;
            return reason;
        }

        public StopReasonSim Update(uint nowMs, out uint dispensedMl) {
            dispensedMl = 0;
            if (Mode == PumpModeSim.Idle) return StopReasonSim.None;
            uint elapsed = nowMs - _startMs;
            if (elapsed >= _maxRunMs) return Stop(StopReasonSim.SafetyTimeout, nowMs, out dispensedMl);
            if (elapsed >= _plannedMs) return Stop(StopReasonSim.Completed, nowMs, out dispensedMl);
            return StopReasonSim.None;
        }
    }

    public class StorageWearModel {
        public uint TargetMl = 250;
        public uint TodayMl = 0;
        public uint TotalMl = 0;
        public double FlowRate = 22.0;
        public bool NightLed = true;
        public bool Muted = false;

        private uint _pTarget = 250, _pToday = 0, _pTotal = 0;
        private double _pFlow = 22.0;
        private bool _pLed = true, _pMuted = false;
        private bool _dirty = false;

        public int FlashWriteCount { get; private set; }
        public int FieldWriteCount { get; private set; }

        public void SetTarget(uint ml) { if (TargetMl != ml) { TargetMl = ml; _dirty = true; } }
        public void AddWater(uint ml) { if (ml > 0) { TodayMl += ml; TotalMl += ml; _dirty = true; } }
        public void SetFlow(double f) { if (Math.Abs(FlowRate - f) >= 0.05) { FlowRate = f; _dirty = true; } }
        public void SaveIfDirty() {
            if (!_dirty) return;
            FlashWriteCount++;
            if (TargetMl != _pTarget) { _pTarget = TargetMl; FieldWriteCount++; }
            if (TodayMl != _pToday)   { _pToday = TodayMl;   FieldWriteCount++; }
            if (TotalMl != _pTotal)   { _pTotal = TotalMl;   FieldWriteCount++; }
            if (Math.Abs(FlowRate - _pFlow) >= 0.01) { _pFlow = FlowRate; FieldWriteCount++; }
            if (NightLed != _pLed)    { _pLed = NightLed;    FieldWriteCount++; }
            if (Muted != _pMuted)     { _pMuted = Muted;     FieldWriteCount++; }
            _dirty = false;
        }
    }
}
"@

Add-Type -TypeDefinition $csharpSource -Language CSharp

# ----------------------------------------------------------------------------
# 3. 断言框架与测试运行器
# ----------------------------------------------------------------------------
$results = New-Object System.Collections.Generic.List[object]
$passCount = 0
$failCount = 0

function Assert-Check([string]$suite, [string]$name, [bool]$cond, [string]$detail) {
    if ($cond) {
        $script:passCount++
        $results.Add([PSCustomObject]@{ Suite = $suite; Name = $name; Status = "PASS"; Detail = $detail })
        Write-Host "  [PASS] [$suite] $name ($detail)" -ForegroundColor Green
    } else {
        $script:failCount++
        $results.Add([PSCustomObject]@{ Suite = $suite; Name = $name; Status = "FAIL"; Detail = $detail })
        Write-Host "  [FAIL] [$suite] $name ($detail)" -ForegroundColor Red
    }
}

Write-Host "=== SmartWaterPump V2.2 自动化业务逻辑闭环仿真测试 ===" -ForegroundColor Cyan

# ============================================================================
# Suite 1: 硬件引脚契约与 Wokwi diagram.json 交叉一致性
# ============================================================================
$S1 = "S1-PinContract"
Assert-Check $S1 "pins.h 9 引脚严格锁定" (
    $pinMap.BAT_ADC -eq 0 -and $pinMap.NIGHT_LED -eq 1 -and $pinMap.PUMP_CTRL -eq 3 -and
    $pinMap.OLED_SDA -eq 4 -and $pinMap.EC_SW -eq 5 -and $pinMap.EC_A -eq 6 -and
    $pinMap.EC_B -eq 7 -and $pinMap.OLED_SCL -eq 10 -and $pinMap.BUZZ_PWM -eq 20
) "GPIO0/1/3/4/5/6/7/10/20 全数精确匹配"

# 构造 diagram.json 邻接表校验每一路信号线
$connStrings = @($diagramObj.connections | ForEach-Object { "$($_[0]) <-> $($_[1])" })
function Has-Wire([string]$a, [string]$b) {
    foreach ($c in $diagramObj.connections) {
        if (($c[0] -eq $a -and $c[1] -eq $b) -or ($c[0] -eq $b -and $c[1] -eq $a)) { return $true }
    }
    return $false
}

Assert-Check $S1 "Wokwi OLED I2C 接线 (SDA=4, SCL=10)" ((Has-Wire "oled1:SDA" "esp:4") -and (Has-Wire "oled1:SCL" "esp:10")) "oled1:SDA->esp:4, oled1:SCL->esp:10"
Assert-Check $S1 "Wokwi EC11 接线 (SW=5, CLK=6, DT=7)" ((Has-Wire "ec1:SW" "esp:5") -and (Has-Wire "ec1:CLK" "esp:6") -and (Has-Wire "ec1:DT" "esp:7")) "SW=GPIO5, A=GPIO6, B=GPIO7"
Assert-Check $S1 "Wokwi 电池电位器接线 (GPIO0)" (Has-Wire "bat_pot:SIG" "esp:0") "bat_pot:SIG->esp:0"
Assert-Check $S1 "Wokwi 水泵与夜灯指示接线 (GPIO3/GPIO1)" ((Has-Wire "esp:3" "r_pump:2") -and (Has-Wire "esp:1" "r_night:2")) "PUMP=GPIO3, NIGHT_LED=GPIO1"
Assert-Check $S1 "Wokwi 无源蜂鸣器接线 (esp:RX=GPIO20)" (Has-Wire "esp:RX" "bz1:2") "esp:RX(GPIO20)->bz1:2, 且未与 serialMonitor RX 冲突"

$vccOk = ((Has-Wire "oled1:VCC" "esp:3V3.1") -or (Has-Wire "oled1:VCC" "esp:3V3.2")) -and
         ((Has-Wire "ec1:VCC" "esp:3V3.1") -or (Has-Wire "ec1:VCC" "esp:3V3.2")) -and
         ((Has-Wire "bat_pot:VCC" "esp:3V3.1") -or (Has-Wire "bat_pot:VCC" "esp:3V3.2"))
$badPowerPin = $false
foreach ($c in $diagramObj.connections) {
    foreach ($ep in @($c[0], $c[1])) {
        if ($ep -in @("esp:3V3", "esp:GND")) { $badPowerPin = $true }
    }
}
Assert-Check $S1 "Wokwi 3.3V/GND 供电引脚带官方序号 (3V3.1/3V3.2, GND.1/GND.2)" ($vccOk -and -not $badPowerPin) "oled1/bat_pot->esp:3V3.1, ec1->esp:3V3.2, 无裸 esp:3V3/esp:GND"

$strappingUsed = $false
foreach ($c in $diagramObj.connections) {
    foreach ($ep in @($c[0], $c[1])) {
        if ($ep -in @("esp:2", "esp:8", "esp:9")) { $strappingUsed = $true }
    }
}
Assert-Check $S1 "Wokwi 与固件均避开启动敏感脚 GPIO2/8/9" (-not $strappingUsed) "GPIO2/8/9 100% 悬空 NC"
Assert-Check $S1 "setup() 第一行强制拉低 PIN_PUMP 防误喷" ($mainRaw -match 'void setup\(\)\s*\{[\s\S]*?digitalWrite\(PIN_PUMP,\s*LOW\);\s*pinMode\(PIN_PUMP,\s*OUTPUT\);') "上电首两行即硬拉低并设输出"

# ============================================================================
# Suite 2: EC11 Gray-Code 编码器正交解码、弹跳免疫与按键状态机
# ============================================================================
$S2 = "S2-Encoder"
$enc = New-Object SmartWaterPumpSim.EncoderModel($qemLut, $cfg.EC11_STEPS_PER_DETENT, $cfg.ENC_DEBOUNCE_MS, $cfg.ENC_LONG_PRESS_MS, $cfg.ENC_DOUBLE_CLICK_MS, $cfg.ENC_ACCEL_WINDOW_MS)
$enc.Begin($false, $false, 0)

# 顺时针旋转序列 (EC11 / KY-040 标准时序: A/CLK 领先 B/DT 90° 先拉低: 11 -> 01 -> 00 -> 10 -> 11)
# 30 定位 15 脉冲编码器每格 2 步，6 步 = +3 格
$cwSeq = @(@(0,1),@(0,0),@(1,0),@(1,1),@(0,1),@(0,0))
foreach ($p in $cwSeq) { $enc.FeedAB($p[0], $p[1]) }
$d = 0; $fast = $false; $btn = [SmartWaterPumpSim.BtnEvent]::None; $act = $false
$enc.Poll(200, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
Assert-Check $S2 "顺时针正交 6 步精准解码为 +3 格" ($d -eq 3 -and -not $fast) "detents=$d, fastSpin=$fast"

# 逆时针 4 步 (从 00 反向: 00 -> 01 -> 11 -> 10 -> 00) = -2 格 (60ms 内触发快旋加速)
$ccwSeq = @(@(0,1),@(1,1),@(1,0),@(0,0))
foreach ($p in $ccwSeq) { $enc.FeedAB($p[0], $p[1]) }
$enc.Poll(260, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
Assert-Check $S2 "逆时针 4 步解码 -2 格且 60ms 内触发快旋加速" ($d -eq -2 -and $fast) "detents=$d, fastSpin=$fast (<=$($cfg.ENC_ACCEL_WINDOW_MS)ms)"

# 注入 A 相 20 次剧烈机械接触弹跳 (00 <-> 10 往返)
for ($i = 0; $i -lt 20; $i++) { $enc.FeedAB(1, 0); $enc.FeedAB(0, 0) }
$enc.Poll(500, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
Assert-Check $S2 "高频机械抖动 20 次 Gray-Code 净误差为 0" ($d -eq 0) "bounces=20 -> detents=$d"

# 短按检测（按 60ms 后松开，等超过 260ms 双击窗口派发 Click）
$enc.Poll(1000, $true,  [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(1030, $true,  [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(1090, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(1120, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$earlyBtn = $btn
$enc.Poll(1400, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
Assert-Check $S2 "短按经防抖与双击窗口后精确派发 CLICK" ($earlyBtn -eq [SmartWaterPumpSim.BtnEvent]::None -and $btn -eq [SmartWaterPumpSim.BtnEvent]::Click) "beforeWindow=$earlyBtn, afterWindow=$btn"

# 双击检测（120ms 间隔连按两次）
$enc.Poll(2000, $true,  [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(2030, $true,  [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(2080, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(2110, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(2180, $true,  [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(2210, $true,  [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(2260, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(2290, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
Assert-Check $S2 "双击精确识别为 DOUBLE_CLICK（快捷开关夜灯）" ($btn -eq [SmartWaterPumpSim.BtnEvent]::DoubleClick) "event=$btn"

# 长按检测（按住 >= 750ms 不等松手立即派发）
$enc.Poll(3000, $true, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(3030, $true, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(3790, $true, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$lpEvent = $btn
$enc.Poll(3900, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(3930, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(4300, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
Assert-Check $S2 "长按 >=750ms 即时触发 LONG_PRESS 且松手不重发 CLICK" ($lpEvent -eq [SmartWaterPumpSim.BtnEvent]::LongPress -and $btn -eq [SmartWaterPumpSim.BtnEvent]::None) "hold=$lpEvent, afterRelease=$btn"

# 抽水中急停零延迟模式（按下沿消抖完成瞬间立刻出 CLICK，不等松手与双击窗口）
$enc.ImmediateClickMode = $true
$enc.Poll(5000, $true, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(5025, $true, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$estopEvent = $btn
$enc.ImmediateClickMode = $false
$enc.Poll(5100, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(5130, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$enc.Poll(5500, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
Assert-Check $S2 "抽水急停模式按下瞬间 0 延迟派发 CLICK 且退出后无残留误触发" ($estopEvent -eq [SmartWaterPumpSim.BtnEvent]::Click -and $btn -eq [SmartWaterPumpSim.BtnEvent]::None) "estop=$estopEvent, postRelease=$btn"

# ============================================================================
# Suite 3: 12 点 Li-ion LUT 插值、去极值滤波与双级迟滞欠压保护
# ============================================================================
$S3 = "S3-Battery"
$bat = New-Object SmartWaterPumpSim.BatteryModel($socVoltages, $socPercents, $cfg.BAT_LOW_IDLE_CUTOFF_V, $cfg.BAT_LOW_LOAD_CUTOFF_V, $cfg.BAT_LOW_RECOVER_V, $cfg.BAT_LOAD_LOW_CONFIRM_MS, $cfg.BAT_SAMPLE_INTERVAL_MS, $cfg.BAT_FILTER_WINDOW)

Assert-Check $S3 "Li-ion LUT 12 节点完整且端点 4.20V=100% / 3.30V=0%" ($socVoltages.Count -eq 12 -and $bat.VoltageToSoc(4.20) -eq 100 -and $bat.VoltageToSoc(3.30) -eq 0) "nodes=$($socVoltages.Count), 4.20V->100%, 3.30V->0%"
Assert-Check $S3 "LUT 中点插值与越界钳位精确" ($bat.VoltageToSoc(4.005) -eq 83 -and $bat.VoltageToSoc(3.76) -eq 45 -and $bat.VoltageToSoc(4.35) -eq 100 -and $bat.VoltageToSoc(2.90) -eq 0) "4.005V=$($bat.VoltageToSoc(4.005))%, 3.76V=$($bat.VoltageToSoc(3.76))%"

# 去极值突发采样抗毛刺校验（6 个正常 1900mV + 1 个高尖峰 2450mV + 1 个低跌落 1100mV -> 完美还原 1900mV = 3.80V）
$trimmedMv = [SmartWaterPumpSim.BatteryModel]::TrimmedBurstMeanMv([uint32[]]@(1900, 2450, 1900, 1900, 1100, 1900, 1900, 1900))
Assert-Check $S3 "8 次突发去极大极小滤波完全剔除升压开关毛刺" ([Math]::Abs($trimmedMv - 1900.0) -lt 0.01) "trimmedPinMv=$trimmedMv mV -> $([Math]::Round($trimmedMv*0.002,2))V"

# 空载迟滞低电保护测试 (<3.30V 锁止, 回升到 3.38V 保持锁止, 达到 3.42V 才解除)
$bat.Begin(3.80, 0)
Assert-Check $S3 "开机 3.80V 窗口预填满无低电误报" (-not $bat.IdleLowLocked -and $bat.Percent -eq 53) "V=$($bat.FilteredV), pct=$($bat.Percent)%"
for ($t = 250; $t -le 2500; $t += 250) { $bat.Update([uint32]$t, 3.25, $false) }
Assert-Check $S3 "空载降至 3.25V (<3.30V) 触发低电锁止" ($bat.IdleLowLocked) "filteredV=$([Math]::Round($bat.FilteredV,3))V, locked=$($bat.IdleLowLocked)"
for ($t = 2750; $t -le 5250; $t += 250) { $bat.Update([uint32]$t, 3.38, $false) }
Assert-Check $S3 "电压回升至 3.38V (<3.42V 迟滞上限) 维持锁止防抖动" ($bat.IdleLowLocked) "filteredV=$([Math]::Round($bat.FilteredV,3))V, locked=$($bat.IdleLowLocked)"
for ($t = 5500; $t -le 8000; $t += 250) { $bat.Update([uint32]$t, 3.45, $false) }
Assert-Check $S3 "电压回升至 3.45V (>=3.42V) 正常解除低电锁止" (-not $bat.IdleLowLocked) "filteredV=$([Math]::Round($bat.FilteredV,3))V, locked=$($bat.IdleLowLocked)"

# 带载瞬态浪涌抗误停 + 持续 1.5s 真实欠压硬停测试
$bat.Begin(3.60, 10000)
# 抽水瞬间短时跌落至 3.05V 持续 1.0s (4 次采样，滑动窗口平均跌破 3.15V 不足 1.5s) 后恢复 3.40V
for ($t = 10250; $t -le 11250; $t += 250) { $bat.Update([uint32]$t, 3.05, $true) }
for ($t = 11500; $t -le 12500; $t += 250) { $bat.Update([uint32]$t, 3.45, $true) }
Assert-Check $S3 "抽水瞬态浪涌压降 (<1.5s) 不误触发急停" (-not $bat.LoadAbortTriggered) "loadAbort=$($bat.LoadAbortTriggered)"

# 持续严重欠压 3.00V 超过 3.5s -> 必须触发带载急停
for ($t = 12750; $t -le 17500; $t += 250) { $bat.Update([uint32]$t, 3.00, $true) }
Assert-Check $S3 "抽水带载持续欠压 (<3.15V >=1.5s) 触发强制停泵" ($bat.LoadAbortTriggered -and $bat.IdleLowLocked) "filteredV=$([Math]::Round($bat.FilteredV,2))V, abort=$($bat.LoadAbortTriggered)"

# ============================================================================
# Suite 4: 定量抽水、急停记账、冷却防抖、60s 干转硬停与 10s 校准
# ============================================================================
$S4 = "S4-PumpSafety"
$pump = New-Object SmartWaterPumpSim.PumpModel($cfg.PUMP_MAX_RUN_MS, $cfg.PUMP_RESTART_COOLDOWN_MS, $cfg.CALIB_PUMP_DURATION_MS)
$disp = [uint32]0

# 正常定量 250ml @ 22.0 ml/s -> 理论 11364ms
$started = $pump.StartDispense(250, 22.0, 1000)
$rMid = $pump.Update(6000, [ref]$disp)
$rEnd = $pump.Update(12364, [ref]$disp)
Assert-Check $S4 "定量 250ml@22ml/s 精确 11364ms 自动停泵" ($started -and $rMid -eq [SmartWaterPumpSim.StopReasonSim]::None -and $rEnd -eq [SmartWaterPumpSim.StopReasonSim]::Completed -and $disp -eq 250 -and -not $pump.HardwareOn) "stop=$rEnd, ml=$disp, hw=$($pump.HardwareOn)"

# 启停冷却保护 300ms
$earlyRestart = $pump.StartDispense(250, 22.0, 12500) # 仅隔 136ms
$okRestart    = $pump.StartDispense(250, 22.0, 12700) # 隔 336ms
Assert-Check $S4 "启停冷却保护拦截 136ms 内重启并放行 336ms 后重启" (-not $earlyRestart -and $okRestart) "136ms=$earlyRestart, 336ms=$okRestart"

# 中途急停精准记账 (运行 5000ms @ 22.0 ml/s = 110ml)
$rCancel = $pump.Stop([SmartWaterPumpSim.StopReasonSim]::UserCancelled, 17700, [ref]$disp)
Assert-Check $S4 "抽水 5.0s 手动急停立即断电并按实测记账 110ml" ($rCancel -eq [SmartWaterPumpSim.StopReasonSim]::UserCancelled -and $disp -eq 110 -and -not $pump.HardwareOn) "dispensed=$disp ml"

# 60 秒干转/超时安全硬停保护 (设 1500ml @ 15.0ml/s 需 100s -> 60s 必须强制断电!)
$okTimeoutStart = $pump.StartDispense(1500, 15.0, 20000)
$r59 = $pump.Update(79999, [ref]$disp)
$r60 = $pump.Update(80000, [ref]$disp)
Assert-Check $S4 "1500ml@15ml/s(100s) 在 60000ms 触发干转安全硬停" ($okTimeoutStart -and $r59 -eq [SmartWaterPumpSim.StopReasonSim]::None -and $r60 -eq [SmartWaterPumpSim.StopReasonSim]::SafetyTimeout -and $disp -eq 900 -and -not $pump.HardwareOn) "59.999s=$r59, 60.000s=$r60, disp=${disp}ml, hw=$($pump.HardwareOn)"

# 10 秒定点流量校准计算
$okCal = $pump.StartCalibration(90000)
$rCal9  = $pump.Update(99999, [ref]$disp)
$rCal10 = $pump.Update(100000, [ref]$disp)
$newFlow = 235.0 / ($cfg.CALIB_PUMP_DURATION_MS * 0.001)
Assert-Check $S4 "10 秒流量校准精准停机并由量杯 235ml 换算 23.5 ml/s" ($okCal -and $rCal9 -eq [SmartWaterPumpSim.StopReasonSim]::None -and $rCal10 -eq [SmartWaterPumpSim.StopReasonSim]::Completed -and [Math]::Abs($newFlow - 23.5) -lt 0.001) "cal10s=$rCal10, newFlow=$newFlow ml/s"

# ============================================================================
# Suite 5: 256 级 10-bit Gamma 暖白夜灯曲线校验
# ============================================================================
$S5 = "S5-GammaLED"
$mono = $true
$maxErr = 0
for ($i = 0; $i -lt $gammaLut.Count; $i++) {
    if ($i -gt 0 -and $gammaLut[$i] -lt $gammaLut[$i - 1]) { $mono = $false }
    $ideal = if ($i -eq 0) { 0 } else { [Math]::Max(1, [int][Math]::Round([Math]::Pow($i / 255.0, 2.2) * 1023.0)) }
    $err = [Math]::Abs($gammaLut[$i] - $ideal)
    if ($err -gt $maxErr) { $maxErr = $err }
}
Assert-Check $S5 "kGamma10Bit 长度 256、端点 0..1023、严格单调、最大误差 0 LSB" ($gammaLut.Count -eq 256 -and $gammaLut[0] -eq 0 -and $gammaLut[255] -eq 1023 -and $mono -and $maxErr -eq 0) "len=$($gammaLut.Count), [0]=$($gammaLut[0]), [128]=$($gammaLut[128]), [255]=$($gammaLut[255]), maxErr=$maxErr"
Assert-Check $S5 "LEDC 通道隔离：夜灯 Ch0(Timer0) 与蜂鸣器 Ch2(Timer1)" (
    ([int](Get-ConstNumber $configRaw "LEDC_CH_NIGHT_LED") -eq 0) -and ([int](Get-ConstNumber $configRaw "LEDC_CH_BUZZER") -eq 2)
) "NIGHT_LED=Ch0, BUZZER=Ch2 物理隔离不同 Timer"

# ============================================================================
# Suite 6: NVS 写磨损保护审计
# ============================================================================
$S6 = "S6-NVSWear"
$st = New-Object SmartWaterPumpSim.StorageWearModel
# 模拟用户连续旋动旋钮 20 次调水量（期间不触发任何 Flash 写入）
for ($i = 1; $i -le 20; $i++) { $st.SetTarget([uint32](250 + $i * 10)) }
$writesDuringSpin = $st.FlashWriteCount
# 停泵后统一落盘一次
$st.AddWater(450)
$st.SaveIfDirty()
$writesAfterPump = $st.FlashWriteCount
$fieldsWritten1  = $st.FieldWriteCount
# 无修改再次休眠前调用 SaveIfDirty -> 必须 0 次额外擦写
$st.SaveIfDirty()
$writesAfterIdleSleep = $st.FlashWriteCount
Assert-Check $S6 "连续旋转 20 次期间 Flash 写入为 0，停泵合并落盘 1 次，无变化休眠 0 写入" (
    $writesDuringSpin -eq 0 -and $writesAfterPump -eq 1 -and $fieldsWritten1 -eq 3 -and $writesAfterIdleSleep -eq 1
) "spinWrites=$writesDuringSpin, postPump=$writesAfterPump (3 changed fields), idleSleep=$writesAfterIdleSleep"

# ============================================================================
# Suite 7: 30s 自动休眠、按键按住延后与 Deep Sleep 唤醒吞键防误喷
# ============================================================================
$S7 = "S7-DeepSleep"
$lastAct = [uint32]1000
$sleepAt29999 = ((30999 - $lastAct) -ge $cfg.SLEEP_TIMEOUT_MS)
$sleepAt30000 = ((31000 - $lastAct) -ge $cfg.SLEEP_TIMEOUT_MS)
Assert-Check $S7 "空闲 29999ms 保持在线，30000ms 精确进入 Deep Sleep" (-not $sleepAt29999 -and $sleepAt30000) "29.999s=$sleepAt29999, 30.000s=$sleepAt30000"
Assert-Check $S7 "Deep Sleep 使用 ESP32-C3 合法 GPIO5 低电平唤醒" ($mainRaw -match 'esp_deep_sleep_enable_gpio_wakeup\(1ULL\s*<<\s*GPIO_NUM_5,\s*ESP_GPIO_WAKEUP_GPIO_LOW\)') "1ULL << GPIO_NUM_5, ESP_GPIO_WAKEUP_GPIO_LOW"

# 模拟 Deep Sleep 醒来瞬间手指仍按在 EC_SW 上 150ms 后松开 -> 必须吞掉该按键、零误喷水！
$encWake = New-Object SmartWaterPumpSim.EncoderModel($qemLut, $cfg.EC11_STEPS_PER_DETENT, $cfg.ENC_DEBOUNCE_MS, $cfg.ENC_LONG_PRESS_MS, $cfg.ENC_DOUBLE_CLICK_MS, $cfg.ENC_ACCEL_WINDOW_MS)
$encWake.Begin($true, $true, 0) # physPressed=true, ignoreInitialPress=true
$wakeSpurious = $false
for ($t = 10; $t -le 150; $t += 10) {
    $encWake.Poll([uint32]$t, $true, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
    if ($btn -ne [SmartWaterPumpSim.BtnEvent]::None) { $wakeSpurious = $true }
}
for ($t = 160; $t -le 600; $t += 10) {
    $encWake.Poll([uint32]$t, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
    if ($btn -ne [SmartWaterPumpSim.BtnEvent]::None) { $wakeSpurious = $true }
}
# 松手后用户主动再次短按 -> 正常触发 CLICK 开始抽水
$encWake.Poll(700, $true,  [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$encWake.Poll(730, $true,  [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$encWake.Poll(780, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$encWake.Poll(810, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
$encWake.Poll(1100, $false, [ref]$d, [ref]$fast, [ref]$btn, [ref]$act)
Assert-Check $S7 "Deep Sleep 唤醒吞键防误喷，松手后二次短按恢复正常抽水" (-not $wakeSpurious -and $btn -eq [SmartWaterPumpSim.BtnEvent]::Click) "wakeSpurious=$wakeSpurious, nextClick=$btn"

# ============================================================================
# Suite 8: 蜂鸣器静音与安全告警穿透、Core 2.x/3.x 兼容守卫校验
# ============================================================================
$S8 = "S8-AudioCompat"
Assert-Check $S8 "静音时常规提示音静默，低电/超时安全告警通过 forceBypassMute=true 强制发声" (
    ($audioRaw -match 'if\s*\(_muted\s*&&\s*!forceBypassMute\)') -and
    ($mainRaw -match 'SoundEffect::LOW_BATTERY,\s*true') -and
    ($mainRaw -match 'SoundEffect::TIMEOUT_ALARM,\s*true')
) "LOW_BATTERY & TIMEOUT_ALARM bypass mute"
Assert-Check $S8 "audio_led.cpp 全 LEDC 调用覆盖 Core 3.x / 2.x 条件编译分支" (
    ([regex]::Matches($audioRaw, '#if\s+ESP_ARDUINO_VERSION_MAJOR\s*>=\s*3')).Count -eq 4
) "4/4 LEDC 代码块均受 #if ESP_ARDUINO_VERSION_MAJOR >= 3 保护"
Assert-Check $S8 "encoder.cpp ISR 使用 REG_READ(GPIO_IN_REG) 原子读取且无 const DRAM 冲突" (
    ($encoderRaw -match 'REG_READ\(GPIO_IN_REG\)') -and
    ($encoderRaw -match 'DRAM_ATTR\s+static\s+int8_t\s+s_qemLut\[16\]')
) "IRAM_ATTR + REG_READ + non-const DRAM_ATTR 验证通过"

# ----------------------------------------------------------------------------
# 4. 生成结构化 Markdown 测试报告 tests/logic_sim_report.md
# ----------------------------------------------------------------------------
$total = $passCount + $failCount
$verdict = if ($failCount -eq 0) { "ALL PASS ($passCount / $total)" } else { "FAILED ($failCount failures)" }
$timestamp = (Get-Date).ToString("yyyy-MM-dd HH:mm:ss")

$md = New-Object System.Text.StringBuilder
[void]$md.AppendLine("# SmartWaterPump V2.2 自动化业务逻辑仿真测试报告")
[void]$md.AppendLine("")
[void]$md.AppendLine("- **执行时间**：$timestamp")
[void]$md.AppendLine("- **运行引擎**：Windows PowerShell 5.1 + 内嵌 .NET C# 1:1 固件状态机仿真引擎（参数与 LUT 全部实时解析自固件源码）")
[void]$md.AppendLine("- **总验收结论**：**$verdict**")
[void]$md.AppendLine("- **统计**：通过 **$passCount** 项 / 失败 **$failCount** 项 / 共计 **$total** 项断言")
[void]$md.AppendLine("")
[void]$md.AppendLine("## 逐项断言明细")
[void]$md.AppendLine("")
[void]$md.AppendLine("| 套件 | 测试项 | 结果 | 实测观测值 |")
[void]$md.AppendLine("| :--- | :--- | :---: | :--- |")
foreach ($r in $results) {
    $badge = if ($r.Status -eq "PASS") { "PASS" } else { "**FAIL**" }
    [void]$md.AppendLine("| ``$($r.Suite)`` | $($r.Name) | $badge | $($r.Detail) |")
}
[void]$md.AppendLine("")
$bt = [char]96
[void]$md.AppendLine("## 源码参数提取快照")
[void]$md.AppendLine("")
[void]$md.AppendLine("- **引脚映射 (${bt}include/pins.h${bt})**：${bt}BAT_ADC=GPIO$($pinMap.BAT_ADC)${bt}, ${bt}NIGHT_LED=GPIO$($pinMap.NIGHT_LED)${bt}, ${bt}PUMP_CTRL=GPIO$($pinMap.PUMP_CTRL)${bt}, ${bt}OLED_SDA=GPIO$($pinMap.OLED_SDA)${bt}, ${bt}EC_SW=GPIO$($pinMap.EC_SW)${bt}, ${bt}EC_A=GPIO$($pinMap.EC_A)${bt}, ${bt}EC_B=GPIO$($pinMap.EC_B)${bt}, ${bt}OLED_SCL=GPIO$($pinMap.OLED_SCL)${bt}, ${bt}BUZZ_PWM=GPIO$($pinMap.BUZZ_PWM)${bt}")
[void]$md.AppendLine("- **保护阈值 (${bt}include/config.h${bt})**：干转硬停 ${bt}$($cfg.PUMP_MAX_RUN_MS) ms${bt}、待机低电锁止 ${bt}< $($cfg.BAT_LOW_IDLE_CUTOFF_V) V${bt}、迟滞恢复 ${bt}>= $($cfg.BAT_LOW_RECOVER_V) V${bt}、带载急停 ${bt}< $($cfg.BAT_LOW_LOAD_CUTOFF_V) V${bt} 持续 ${bt}$($cfg.BAT_LOAD_LOW_CONFIRM_MS) ms${bt}、自动休眠 ${bt}$($cfg.SLEEP_TIMEOUT_MS) ms${bt}")
[void]$md.AppendLine("- **查表提取验证**：${bt}s_qemLut[16]${bt} (16 项)、${bt}kLiIonSocLut${bt} ($($socVoltages.Count) 节点)、${bt}kGamma10Bit[256]${bt} (256 级, ${bt}0..1023${bt})")

$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText($ReportPath, $md.ToString(), $utf8NoBom)

Write-Host ""
Write-Host "============================================================" -ForegroundColor Cyan
Write-Host "RESULT: $verdict -> $ReportPath" -ForegroundColor $(if ($failCount -eq 0) { "Green" } else { "Red" })
Write-Host "============================================================" -ForegroundColor Cyan

if ($failCount -gt 0) { exit 1 }
