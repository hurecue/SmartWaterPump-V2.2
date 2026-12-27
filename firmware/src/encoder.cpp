#include "encoder.h"
#include "pins.h"
#include "config.h"

#include <soc/soc.h>
#include <soc/gpio_reg.h>

static_assert(PIN_EC_A < 32 && PIN_EC_B < 32,
              "EC_A and EC_B must reside in GPIO0-31 to use GPIO_IN_REG atomic read");

namespace {

// Gray-Code 4x4 正交状态转移表，置于非 const DRAM 段：
// 1. NVS 写入关闭 Flash Cache 时 ISR 安全访问；
// 2. 避免 RISC-V GCC / Core 3.x 下 DRAM_ATTR 与 const 混用导致 section type conflict
DRAM_ATTR static int8_t s_qemLut[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};

portMUX_TYPE          s_encMux    = portMUX_INITIALIZER_UNLOCKED;
volatile int32_t      s_rawDelta  = 0;
volatile uint8_t      s_prevAB    = 0;

} // namespace

void IRAM_ATTR RotaryEncoder::isrAB() {
    // 直接单指令原子读取 GPIO_IN_REG，避免默认 Core 未开启 CONFIG_ARDUINO_ISR_IRAM 时
    // digitalRead() 位于 Flash 而在写 NVS 关闭 Flash Cache 期间触发 Cache-Disabled Panic
    const uint32_t gpioIn = REG_READ(GPIO_IN_REG);
    const uint8_t currAB =
        (static_cast<uint8_t>((gpioIn >> PIN_EC_A) & 0x01U) << 1) |
        static_cast<uint8_t>((gpioIn >> PIN_EC_B) & 0x01U);

    portENTER_CRITICAL_ISR(&s_encMux);
    const uint8_t idx = ((s_prevAB & 0x03U) << 2) | (currAB & 0x03U);
    s_rawDelta += s_qemLut[idx];
    s_prevAB = currAB;
    portEXIT_CRITICAL_ISR(&s_encMux);
}

void RotaryEncoder::begin(bool ignoreInitialPress) {
    pinMode(PIN_EC_A, INPUT_PULLUP);
    pinMode(PIN_EC_B, INPUT_PULLUP);
    pinMode(PIN_EC_SW, INPUT_PULLUP);

    const uint8_t initAB =
        (static_cast<uint8_t>(digitalRead(PIN_EC_A)) << 1) |
        static_cast<uint8_t>(digitalRead(PIN_EC_B));

    portENTER_CRITICAL(&s_encMux);
    s_prevAB   = initAB;
    s_rawDelta = 0;
    portEXIT_CRITICAL(&s_encMux);

    _stepRemainder       = 0;
    _lastDetentMs        = 0;
    _immediateClickMode  = false;
    _longPressFired      = false;
    _pendingSingleClick  = false;

    const bool pressedNow = isButtonPhysicallyPressed();
    _rawPressed           = pressedNow;
    _stablePressed        = pressedNow;
    _rawChangeMs          = millis();
    _pressStartMs         = _rawChangeMs;
    _swallowUntilRelease  = ignoreInitialPress && pressedNow;

    attachInterrupt(digitalPinToInterrupt(PIN_EC_A), RotaryEncoder::isrAB, CHANGE);
    attachInterrupt(digitalPinToInterrupt(PIN_EC_B), RotaryEncoder::isrAB, CHANGE);
    _begun = true;
}

void RotaryEncoder::end() {
    if (_begun) {
        detachInterrupt(digitalPinToInterrupt(PIN_EC_A));
        detachInterrupt(digitalPinToInterrupt(PIN_EC_B));
        _begun = false;
    }
}

void RotaryEncoder::setImmediateClickMode(bool enabled) {
    if (_immediateClickMode != enabled) {
        _immediateClickMode = enabled;
        if (enabled) {
            _pendingSingleClick = false;
        }
    }
}

bool RotaryEncoder::isButtonPhysicallyPressed() const {
    return digitalRead(PIN_EC_SW) == LOW;
}

EncoderUpdate RotaryEncoder::poll(uint32_t nowMs) {
    EncoderUpdate out{};

    // 1. 原子读取正交增量并换算为机械定位格 (Detents)
    int32_t delta = 0;
    portENTER_CRITICAL(&s_encMux);
    delta      = s_rawDelta;
    s_rawDelta = 0;
    portEXIT_CRITICAL(&s_encMux);

    if (delta != 0) {
        _stepRemainder += delta;
        const int32_t stepDiv = (EC11_STEPS_PER_DETENT > 0) ? EC11_STEPS_PER_DETENT : 2;
        int32_t detents = _stepRemainder / stepDiv;
        if (detents != 0) {
            _stepRemainder %= stepDiv;
            if (EC11_INVERT_DIR) {
                detents = -detents;
            }
            if (detents > 32)  detents = 32;
            if (detents < -32) detents = -32;

            out.detents     = static_cast<int16_t>(detents);
            out.anyActivity = true;

            if (_lastDetentMs != 0 && (nowMs - _lastDetentMs) <= ENC_ACCEL_WINDOW_MS) {
                out.fastSpin = true;
            }
            _lastDetentMs = nowMs;

            // 旋转时取消悬而未决的双击等待，防止误判
            if (_pendingSingleClick) {
                _pendingSingleClick = false;
            }
        }
    }

    // 2. 按键软件消抖
    const bool physPressed = isButtonPhysicallyPressed();
    if (physPressed != _rawPressed) {
        _rawPressed  = physPressed;
        _rawChangeMs = nowMs;
    }

    if ((nowMs - _rawChangeMs) >= ENC_DEBOUNCE_MS && _stablePressed != _rawPressed) {
        _stablePressed = _rawPressed;
        out.anyActivity = true;

        if (_swallowUntilRelease) {
            // Deep Sleep 唤醒按键：等松手才恢复正常响应
            if (!_stablePressed) {
                _swallowUntilRelease = false;
            }
            return out;
        }

        if (_stablePressed) {
            // 按下沿
            _pressStartMs   = nowMs;
            _longPressFired = false;

            // 抽水急停模式：按下瞬间立刻发出 CLICK，零延迟停泵
            if (_immediateClickMode) {
                out.button          = ButtonEvent::CLICK;
                _longPressFired     = true; // 吞掉本次按压后续的松开与长按事件
                _pendingSingleClick = false;
                return out;
            }
        } else {
            // 松开沿
            if (!_longPressFired) {
                if (_pendingSingleClick && (nowMs - _firstReleaseMs) <= ENC_DOUBLE_CLICK_MS) {
                    _pendingSingleClick = false;
                    out.button          = ButtonEvent::DOUBLE_CLICK;
                } else {
                    _pendingSingleClick = true;
                    _firstReleaseMs     = nowMs;
                }
            }
        }
    }

    if (_swallowUntilRelease) {
        return out;
    }

    // 3. 长按检测（按住超过阈值立即触发，无需等到松手）
    if (_stablePressed && !_longPressFired && (nowMs - _pressStartMs) >= ENC_LONG_PRESS_MS) {
        _longPressFired     = true;
        _pendingSingleClick = false;
        out.button          = ButtonEvent::LONG_PRESS;
        out.anyActivity     = true;
        return out;
    }

    // 4. 单击超时派发（双击窗口结束且无第二次按下）
    if (_pendingSingleClick && !_stablePressed && (nowMs - _firstReleaseMs) > ENC_DOUBLE_CLICK_MS) {
        _pendingSingleClick = false;
        out.button          = ButtonEvent::CLICK;
    }

    return out;
}
