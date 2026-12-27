#pragma once

#include <Arduino.h>

enum class PumpMode : uint8_t {
    IDLE = 0,
    DISPENSING,     // 定量抽水模式
    CALIBRATING     // 10 秒定点流量校准抽水模式
};

enum class PumpStopReason : uint8_t {
    NONE = 0,
    COMPLETED,          // 正常完成定量目标或 10 秒校准
    USER_CANCELLED,     // 用户手动短按急停
    SAFETY_TIMEOUT,     // 干转 / 单次 60 秒安全超时强制停机
    LOW_BATTERY         // 电池欠压保护强制停机
};

struct PumpResult {
    bool           justStopped = false;
    PumpMode       finishedMode = PumpMode::IDLE;
    PumpStopReason reason       = PumpStopReason::NONE;
    uint32_t       dispensedMl  = 0;
    uint32_t       elapsedMs    = 0;
};

class PumpController {
public:
    PumpController() = default;

    // 静态硬拉低保护（应在 setup() 第一行立即调用，严防上电误喷水）
    static void forceSafeOffImmediate();

    void begin();

    // 启动定量抽水（受冷却与 60s 安全上限约束）
    bool startDispense(uint16_t targetMl, float flowRateMlPerSec, uint32_t nowMs);

    // 启动 10 秒标准流量校准抽水
    bool startCalibration(uint32_t nowMs);

    // 立即停止水泵并记录停止原因
    PumpResult stop(PumpStopReason reason, uint32_t nowMs);

    // 主循环周期更新：实时计算进度与安全超时保护
    PumpResult update(uint32_t nowMs);

    bool     isRunning() const { return _mode != PumpMode::IDLE; }
    PumpMode mode() const { return _mode; }

    uint16_t targetMl() const { return _targetMl; }
    float    dispensedMlFloat() const { return _dispensedMl; }
    uint32_t elapsedMs(uint32_t nowMs) const;
    uint32_t plannedDurationMs() const { return _plannedDurationMs; }
    float    remainingSec(uint32_t nowMs) const;
    float    progressRatio(uint32_t nowMs) const; // 0.0 ~ 1.0

private:
    void setHardwareOutput(bool on);

    PumpMode _mode              = PumpMode::IDLE;
    uint32_t _startMs           = 0;
    uint32_t _lastStopMs        = 0;
    uint32_t _plannedDurationMs = 0;
    uint16_t _targetMl          = 0;
    float    _flowRateMlPerSec  = 22.0f;
    float    _dispensedMl       = 0.0f;
};
