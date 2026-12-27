#include "pump_ctrl.h"
#include "pins.h"
#include "config.h"

#include <cmath>

void PumpController::forceSafeOffImmediate() {
    digitalWrite(PIN_PUMP_CTRL, LOW);
    pinMode(PIN_PUMP_CTRL, OUTPUT);
    digitalWrite(PIN_PUMP_CTRL, LOW);
}

void PumpController::begin() {
    forceSafeOffImmediate();
    _mode              = PumpMode::IDLE;
    _startMs           = 0;
    _lastStopMs        = 0;
    _plannedDurationMs = 0;
    _targetMl          = 0;
    _dispensedMl       = 0.0f;
}

void PumpController::setHardwareOutput(bool on) {
    digitalWrite(PIN_PUMP_CTRL, on ? HIGH : LOW);
}

bool PumpController::startDispense(uint16_t targetMl, float flowRateMlPerSec, uint32_t nowMs) {
    if (_mode != PumpMode::IDLE) {
        return false;
    }
    if (_lastStopMs != 0 && (nowMs - _lastStopMs) < PUMP_RESTART_COOLDOWN_MS) {
        return false;
    }

    if (targetMl < WATER_MIN_ML) targetMl = WATER_MIN_ML;
    if (targetMl > WATER_MAX_ML) targetMl = WATER_MAX_ML;

    if (!std::isfinite(flowRateMlPerSec) || flowRateMlPerSec < FLOW_RATE_MIN_ML_S) {
        flowRateMlPerSec = FLOW_RATE_DEFAULT_ML_S;
    } else if (flowRateMlPerSec > FLOW_RATE_MAX_ML_S) {
        flowRateMlPerSec = FLOW_RATE_MAX_ML_S;
    }

    const float rawDurationMs = (static_cast<float>(targetMl) / flowRateMlPerSec) * 1000.0f;
    uint32_t durationMs = static_cast<uint32_t>(std::lround(rawDurationMs));
    if (durationMs < 500) {
        durationMs = 500;
    }

    _mode              = PumpMode::DISPENSING;
    _startMs           = nowMs;
    _targetMl          = targetMl;
    _flowRateMlPerSec  = flowRateMlPerSec;
    _plannedDurationMs = durationMs;
    _dispensedMl       = 0.0f;

    setHardwareOutput(true);
    return true;
}

bool PumpController::startCalibration(uint32_t nowMs) {
    if (_mode != PumpMode::IDLE) {
        return false;
    }
    if (_lastStopMs != 0 && (nowMs - _lastStopMs) < PUMP_RESTART_COOLDOWN_MS) {
        return false;
    }

    _mode              = PumpMode::CALIBRATING;
    _startMs           = nowMs;
    _targetMl          = 0;
    _plannedDurationMs = CALIB_PUMP_DURATION_MS;
    _dispensedMl       = 0.0f;

    setHardwareOutput(true);
    return true;
}

PumpResult PumpController::stop(PumpStopReason reason, uint32_t nowMs) {
    PumpResult res{};
    setHardwareOutput(false);

    if (_mode == PumpMode::IDLE) {
        return res;
    }

    const uint32_t elapsed = nowMs - _startMs;
    res.justStopped        = true;
    res.finishedMode       = _mode;
    res.reason             = reason;
    res.elapsedMs          = elapsed;

    if (_mode == PumpMode::DISPENSING) {
        if (reason == PumpStopReason::COMPLETED) {
            _dispensedMl = static_cast<float>(_targetMl);
        } else {
            _dispensedMl = (static_cast<float>(elapsed) * 0.001f) * _flowRateMlPerSec;
            if (_dispensedMl > static_cast<float>(_targetMl)) {
                _dispensedMl = static_cast<float>(_targetMl);
            }
        }
        res.dispensedMl = static_cast<uint32_t>(std::lround(_dispensedMl));
    } else {
        res.dispensedMl = 0;
    }

    _mode       = PumpMode::IDLE;
    _lastStopMs = nowMs;
    return res;
}

PumpResult PumpController::update(uint32_t nowMs) {
    PumpResult res{};
    if (_mode == PumpMode::IDLE) {
        return res;
    }

    const uint32_t elapsed = nowMs - _startMs;

    // 1. 最高优先级安全保护：单次运行超过 60 秒（干转/超时保护）强制硬断电
    if (elapsed >= PUMP_MAX_RUN_MS) {
        return stop(PumpStopReason::SAFETY_TIMEOUT, nowMs);
    }

    // 2. 实时更新已抽水量
    if (_mode == PumpMode::DISPENSING) {
        _dispensedMl = (static_cast<float>(elapsed) * 0.001f) * _flowRateMlPerSec;
        if (_dispensedMl > static_cast<float>(_targetMl)) {
            _dispensedMl = static_cast<float>(_targetMl);
        }
    }

    // 3. 到达目标时长自动正常停泵
    if (elapsed >= _plannedDurationMs) {
        return stop(PumpStopReason::COMPLETED, nowMs);
    }

    return res;
}

uint32_t PumpController::elapsedMs(uint32_t nowMs) const {
    if (_mode == PumpMode::IDLE) {
        return 0;
    }
    return nowMs - _startMs;
}

float PumpController::remainingSec(uint32_t nowMs) const {
    if (_mode == PumpMode::IDLE) {
        return 0.0f;
    }
    const uint32_t effectiveLimit =
        (_plannedDurationMs < PUMP_MAX_RUN_MS) ? _plannedDurationMs : PUMP_MAX_RUN_MS;
    const uint32_t elapsed = nowMs - _startMs;
    if (elapsed >= effectiveLimit) {
        return 0.0f;
    }
    return static_cast<float>(effectiveLimit - elapsed) * 0.001f;
}

float PumpController::progressRatio(uint32_t nowMs) const {
    if (_mode == PumpMode::IDLE || _plannedDurationMs == 0) {
        return 0.0f;
    }
    const uint32_t effectiveLimit =
        (_plannedDurationMs < PUMP_MAX_RUN_MS) ? _plannedDurationMs : PUMP_MAX_RUN_MS;
    const uint32_t elapsed = nowMs - _startMs;
    if (elapsed >= effectiveLimit) {
        return 1.0f;
    }
    return static_cast<float>(elapsed) / static_cast<float>(effectiveLimit);
}
