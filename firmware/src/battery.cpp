#include "battery.h"
#include "pins.h"

#include <cmath>

namespace {

// 典型单节 18650 锂离子电池 (轻载开路) 非线性放电电压-电量查找表 (降序)
struct SocPoint {
    float   voltageV;
    uint8_t percent;
};

constexpr SocPoint kLiIonSocLut[] = {
    { 4.20f, 100 },
    { 4.12f,  95 },
    { 4.05f,  88 },
    { 3.96f,  78 },
    { 3.88f,  66 },
    { 3.81f,  55 },
    { 3.76f,  45 },
    { 3.71f,  35 },
    { 3.65f,  25 },
    { 3.57f,  15 },
    { 3.45f,   7 },
    { 3.30f,   0 }
};

constexpr size_t kSocLutLen = sizeof(kLiIonSocLut) / sizeof(kLiIonSocLut[0]);

} // namespace

void BatteryMonitor::begin(float calFactor) {
    setCalibrationFactor(calFactor);

    pinMode(PIN_BAT_ADC, INPUT);
    analogReadResolution(12);
    // ESP32-C3 ADC_11db 有效线性量程约 0~2500mV，完美覆盖 1:1 分压后的 1.5V~2.1V
    analogSetPinAttenuation(PIN_BAT_ADC, ADC_11db);

    // 预采样一次丢弃 ADC 首次启动稳定误差
    (void)analogReadMilliVolts(PIN_BAT_ADC);

    // 预填满滑动均值滤波窗口，避免开机从 0V 爬坡误触发低电保护
    const float initialV = sampleOnceVoltageV();
    for (uint8_t i = 0; i < BAT_FILTER_WINDOW; ++i) {
        _window[i] = initialV;
    }
    _windowIdx          = 0;
    _filteredVoltageV   = initialV;
    _percent            = voltageToSocPercent(_filteredVoltageV);
    _idleLowLocked      = (_filteredVoltageV < BAT_LOW_IDLE_CUTOFF_V);
    _loadLowSinceMs     = 0;
    _loadAbortTriggered = false;
    _wasPumpRunning     = false;
    _pumpStoppedAtMs    = 0;
    _lastSampleMs       = millis();
}

void BatteryMonitor::setCalibrationFactor(float calFactor) {
    if (!std::isfinite(calFactor)) {
        _calFactor = BAT_CAL_DEFAULT;
        return;
    }
    if (calFactor < BAT_CAL_MIN) calFactor = BAT_CAL_MIN;
    if (calFactor > BAT_CAL_MAX) calFactor = BAT_CAL_MAX;
    _calFactor = calFactor;
}

float BatteryMonitor::sampleOnceVoltageV() const {
    uint32_t sumMv = 0;
    uint32_t minMv = 0xFFFFFFFFUL;
    uint32_t maxMv = 0;

    for (uint8_t i = 0; i < BAT_BURST_SAMPLES; ++i) {
        const uint32_t mv = analogReadMilliVolts(PIN_BAT_ADC);
        sumMv += mv;
        if (mv < minMv) minMv = mv;
        if (mv > maxMv) maxMv = mv;
    }

    // 突发采样去极大极小后求均值，消除开关升压纹波毛刺
    float avgPinMv = 0.0f;
    if (BAT_BURST_SAMPLES > 2) {
        avgPinMv = static_cast<float>(sumMv - minMv - maxMv) /
                   static_cast<float>(BAT_BURST_SAMPLES - 2);
    } else {
        avgPinMv = static_cast<float>(sumMv) / static_cast<float>(BAT_BURST_SAMPLES);
    }

    return (avgPinMv * 0.001f) * BAT_DIVIDER_RATIO * _calFactor;
}

uint8_t BatteryMonitor::voltageToSocPercent(float v) {
    if (v >= kLiIonSocLut[0].voltageV) {
        return 100;
    }
    if (v <= kLiIonSocLut[kSocLutLen - 1].voltageV) {
        return 0;
    }

    for (size_t i = 0; i + 1 < kSocLutLen; ++i) {
        const SocPoint& hi = kLiIonSocLut[i];
        const SocPoint& lo = kLiIonSocLut[i + 1];
        if (v <= hi.voltageV && v >= lo.voltageV) {
            const float spanV = hi.voltageV - lo.voltageV;
            if (spanV <= 0.0001f) {
                return hi.percent;
            }
            const float ratio = (v - lo.voltageV) / spanV;
            const float pct   = static_cast<float>(lo.percent) +
                                ratio * static_cast<float>(hi.percent - lo.percent);
            int rounded = static_cast<int>(std::lround(pct));
            if (rounded < 0)   rounded = 0;
            if (rounded > 100) rounded = 100;
            return static_cast<uint8_t>(rounded);
        }
    }
    return 0;
}

void BatteryMonitor::update(uint32_t nowMs, bool pumpRunning) {
    if (_wasPumpRunning && !pumpRunning) {
        _pumpStoppedAtMs = nowMs;
        _loadLowSinceMs  = 0;
    }
    _wasPumpRunning = pumpRunning;

    if ((nowMs - _lastSampleMs) < BAT_SAMPLE_INTERVAL_MS) {
        return;
    }
    _lastSampleMs = nowMs;

    // 写入滑动窗口并求均值
    const float v = sampleOnceVoltageV();
    _window[_windowIdx] = v;
    _windowIdx = static_cast<uint8_t>((_windowIdx + 1) % BAT_FILTER_WINDOW);

    float sum = 0.0f;
    for (uint8_t i = 0; i < BAT_FILTER_WINDOW; ++i) {
        sum += _window[i];
    }
    _filteredVoltageV = sum / static_cast<float>(BAT_FILTER_WINDOW);

    // 抽水期间电池内阻会产生暂时压降：
    // - 百分比显示仅允许单调缓慢反映，避免停泵瞬间剧烈回跳干扰视觉
    // - 停泵稳定 2 秒后平滑恢复真实空载 SOC
    const uint8_t rawPct = voltageToSocPercent(_filteredVoltageV);
    if (pumpRunning) {
        // 带载期间暂缓刷新显示 SOC 向下剧跌（仅在严重低电时更新）
        if (_filteredVoltageV < BAT_LOW_LOAD_CUTOFF_V && rawPct < _percent) {
            _percent = rawPct;
        }
    } else if (_pumpStoppedAtMs == 0 || (nowMs - _pumpStoppedAtMs) >= 2000) {
        _percent = rawPct;
    }

    // 低电保护状态判定
    if (pumpRunning) {
        // 带载严重欠压持续确认（避开水泵启动瞬间浪涌）
        if (_filteredVoltageV < BAT_LOW_LOAD_CUTOFF_V) {
            if (_loadLowSinceMs == 0) {
                _loadLowSinceMs = nowMs;
            } else if ((nowMs - _loadLowSinceMs) >= BAT_LOAD_LOW_CONFIRM_MS) {
                _loadAbortTriggered = true;
                _idleLowLocked      = true;
            }
        } else {
            _loadLowSinceMs = 0;
        }
    } else {
        _loadLowSinceMs = 0;
        // 停泵 1.5 秒后电压回稳再更新空载锁止状态
        if (_pumpStoppedAtMs == 0 || (nowMs - _pumpStoppedAtMs) >= 1500) {
            if (_idleLowLocked) {
                if (_filteredVoltageV >= BAT_LOW_RECOVER_V) {
                    _idleLowLocked = false;
                }
            } else {
                if (_filteredVoltageV < BAT_LOW_IDLE_CUTOFF_V) {
                    _idleLowLocked = true;
                }
            }
        }
    }
}
