#pragma once

#include <Arduino.h>
#include "config.h"

class BatteryMonitor {
public:
    BatteryMonitor() = default;

    // 初始化 ESP32-C3 ADC1 (GPIO0) 并预填充滤波窗口
    void begin(float calFactor);

    void setCalibrationFactor(float calFactor);

    // 周期更新电池电压、百分比与低电锁止状态
    // pumpRunning: 当前是否处于水泵大电流带载状态（启用抗瞬态压降保护策略）
    void update(uint32_t nowMs, bool pumpRunning);

    float   voltageV() const { return _filteredVoltageV; }
    uint8_t percent() const { return _percent; }

    // 待机低电锁止（< 3.30V，禁止启动新抽水；迟滞恢复至 3.42V）
    bool isLowBatteryLocked() const { return _idleLowLocked; }

    // 抽水带载严重欠压（< 3.15V 持续 1.5s，要求立即停泵保护电池与升压芯片）
    bool shouldAbortPump() const { return _loadAbortTriggered; }

    // 清除带载急停标志（停泵处理完成后调用）
    void clearAbortFlag() { _loadAbortTriggered = false; _loadLowSinceMs = 0; }

private:
    float   sampleOnceVoltageV() const;
    static uint8_t voltageToSocPercent(float v);

    float    _calFactor          = BAT_CAL_DEFAULT;
    float    _window[BAT_FILTER_WINDOW]{};
    uint8_t  _windowIdx          = 0;
    float    _filteredVoltageV   = 3.80f;
    uint8_t  _percent            = 50;

    uint32_t _lastSampleMs       = 0;
    bool     _idleLowLocked      = false;
    uint32_t _loadLowSinceMs     = 0;
    bool     _loadAbortTriggered = false;
    bool     _wasPumpRunning     = false;
    uint32_t _pumpStoppedAtMs    = 0;
};
