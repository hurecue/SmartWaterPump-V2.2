#include "audio_led.h"
#include "pins.h"
#include "config.h"

#include <cmath>

namespace {

// 256 级人眼视觉 Gamma (gamma = 2.2) 查表，映射到 10-bit LEDC (0..1023)
// 相比 8-bit 查表，极低亮度区无阶梯跳跃，实现丝滑起夜呼吸缓亮缓灭
static const uint16_t kGamma10Bit[256] PROGMEM = {
       0,    1,    1,    1,    1,    1,    1,    1,    1,    1,    1,    1,    1,    1,    2,    2,
       2,    3,    3,    3,    4,    4,    5,    5,    6,    6,    7,    7,    8,    9,    9,   10,
      11,   11,   12,   13,   14,   15,   16,   16,   17,   18,   19,   20,   21,   23,   24,   25,
      26,   27,   28,   30,   31,   32,   34,   35,   36,   38,   39,   41,   42,   44,   46,   47,
      49,   51,   52,   54,   56,   58,   60,   61,   63,   65,   67,   69,   71,   73,   76,   78,
      80,   82,   84,   87,   89,   91,   94,   96,   98,  101,  103,  106,  109,  111,  114,  117,
     119,  122,  125,  128,  130,  133,  136,  139,  142,  145,  148,  151,  155,  158,  161,  164,
     167,  171,  174,  177,  181,  184,  188,  191,  195,  198,  202,  206,  209,  213,  217,  221,
     225,  228,  232,  236,  240,  244,  248,  252,  257,  261,  265,  269,  274,  278,  282,  287,
     291,  295,  300,  304,  309,  314,  318,  323,  328,  333,  337,  342,  347,  352,  357,  362,
     367,  372,  377,  382,  387,  393,  398,  403,  408,  414,  419,  425,  430,  436,  441,  447,
     452,  458,  464,  470,  475,  481,  487,  493,  499,  505,  511,  517,  523,  529,  535,  542,
     548,  554,  561,  567,  573,  580,  586,  593,  599,  606,  613,  619,  626,  633,  640,  647,
     653,  660,  667,  674,  681,  689,  696,  703,  710,  717,  725,  732,  739,  747,  754,  762,
     769,  777,  784,  792,  800,  807,  815,  823,  831,  839,  847,  855,  863,  871,  879,  887,
     895,  903,  912,  920,  928,  937,  945,  954,  962,  971,  979,  988,  997, 1005, 1014, 1023
};

} // namespace

void AudioLedController::begin(bool muted) {
    _muted        = muted;
    _ledCurrent   = 0;
    _ledStart     = 0;
    _ledTarget    = 0;
    _fading       = false;
    _playingAudio = false;
    _queueLen     = 0;
    _queueIdx     = 0;

    // 预拉低 GPIO，确保三极管 Q2 (暖白灯) 与 Q3 (蜂鸣器) 初始化瞬间无毛刺
    digitalWrite(PIN_NIGHT_LED, LOW);
    pinMode(PIN_NIGHT_LED, OUTPUT);
    digitalWrite(PIN_BUZZ_PWM, LOW);
    pinMode(PIN_BUZZ_PWM, OUTPUT);

    // 兼容 ESP32 Arduino Core 3.x 与 2.x LEDC API
    // 夜灯绑定 Channel 0 (Timer0)，蜂鸣器绑定 Channel 2 (Timer1)，彻底隔离防互相变调干扰
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttachChannel(PIN_NIGHT_LED, NIGHT_LED_PWM_FREQ_HZ, NIGHT_LED_PWM_RES_BITS, LEDC_CH_NIGHT_LED);
    ledcWrite(PIN_NIGHT_LED, 0);

    ledcAttachChannel(PIN_BUZZ_PWM, BUZZ_RESONANT_HZ, BUZZ_PWM_RES_BITS, LEDC_CH_BUZZER);
    ledcWrite(PIN_BUZZ_PWM, 0);
#else
    ledcSetup(LEDC_CH_NIGHT_LED, NIGHT_LED_PWM_FREQ_HZ, NIGHT_LED_PWM_RES_BITS);
    ledcAttachPin(PIN_NIGHT_LED, LEDC_CH_NIGHT_LED);
    ledcWrite(LEDC_CH_NIGHT_LED, 0);

    ledcSetup(LEDC_CH_BUZZER, BUZZ_RESONANT_HZ, BUZZ_PWM_RES_BITS);
    ledcAttachPin(PIN_BUZZ_PWM, LEDC_CH_BUZZER);
    ledcWrite(LEDC_CH_BUZZER, 0);
#endif

    _initialized = true;
}

void AudioLedController::setMuted(bool muted) {
    _muted = muted;
    if (_muted) {
        stopAudio();
    }
}

void AudioLedController::applyNightLedRawLevel(uint8_t level) {
    _ledCurrent = level;
    if (!_initialized) {
        return;
    }
    const uint16_t duty = pgm_read_word(&kGamma10Bit[level]);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(PIN_NIGHT_LED, duty);
#else
    ledcWrite(LEDC_CH_NIGHT_LED, duty);
#endif
}

void AudioLedController::applyBuzzerTone(uint16_t freqHz) {
    if (!_initialized) {
        return;
    }
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    if (freqHz == 0) {
        ledcWriteTone(PIN_BUZZ_PWM, 0);
        ledcWrite(PIN_BUZZ_PWM, 0);
    } else {
        ledcWriteTone(PIN_BUZZ_PWM, freqHz);
    }
#else
    if (freqHz == 0) {
        ledcWriteTone(LEDC_CH_BUZZER, 0);
        ledcWrite(LEDC_CH_BUZZER, 0);
    } else {
        ledcWriteTone(LEDC_CH_BUZZER, freqHz);
    }
#endif
}

void AudioLedController::stopAudio() {
    _playingAudio = false;
    _queueLen     = 0;
    _queueIdx     = 0;
    applyBuzzerTone(0);
}

void AudioLedController::play(SoundEffect sfx, bool forceBypassMute) {
    if (!_initialized || sfx == SoundEffect::NONE) {
        return;
    }
    if (_muted && !forceBypassMute) {
        return;
    }

    _queueLen = 0;
    _queueIdx = 0;

    // 围绕 MLT-8540H 谐振点 (~2700 Hz) 调校的清晰非阻塞音符序列
    switch (sfx) {
        case SoundEffect::TICK:
            _queue[0] = { 2700, 8 };
            _queueLen = 1;
            break;

        case SoundEffect::CLICK:
            _queue[0] = { 2700, 26 };
            _queueLen = 1;
            break;

        case SoundEffect::START_PUMP:
            _queue[0] = { 2400, 32 };
            _queue[1] = { 0,    15 };
            _queue[2] = { 2900, 45 };
            _queueLen = 3;
            break;

        case SoundEffect::PUMP_DONE:
            // 完成悦耳双音
            _queue[0] = { 2450, 75 };
            _queue[1] = { 0,    45 };
            _queue[2] = { 3100, 140 };
            _queueLen = 3;
            break;

        case SoundEffect::CANCEL:
            _queue[0] = { 2050, 55 };
            _queueLen = 1;
            break;

        case SoundEffect::LOW_BATTERY:
            // 低电三连鸣急促警报
            _queue[0] = { 2700, 85 };
            _queue[1] = { 0,    70 };
            _queue[2] = { 2700, 85 };
            _queue[3] = { 0,    70 };
            _queue[4] = { 2700, 120 };
            _queueLen = 5;
            break;

        case SoundEffect::TIMEOUT_ALARM:
            // 干转超时长双鸣
            _queue[0] = { 2700, 180 };
            _queue[1] = { 0,    90 };
            _queue[2] = { 2700, 220 };
            _queueLen = 3;
            break;

        default:
            return;
    }

    _playingAudio = (_queueLen > 0);
    _stepStartMs  = millis();
    if (_playingAudio) {
        applyBuzzerTone(_queue[0].freqHz);
    }
}

void AudioLedController::setNightLedTarget(uint8_t level, uint32_t fadeDurationMs) {
    if (level == _ledTarget && (_fading || _ledCurrent == level)) {
        if (fadeDurationMs > 0 || _ledCurrent == level) {
            return;
        }
    }

    _ledTarget = level;
    if (fadeDurationMs == 0 || _ledCurrent == _ledTarget) {
        _fading = false;
        applyNightLedRawLevel(level);
        return;
    }

    _ledStart       = _ledCurrent;
    _fadeStartMs    = millis();
    _fadeDurationMs = fadeDurationMs;
    _fading         = true;
}

void AudioLedController::update(uint32_t nowMs) {
    // 1. 推进非阻塞蜂鸣器序列
    if (_playingAudio && _queueIdx < _queueLen) {
        if ((nowMs - _stepStartMs) >= _queue[_queueIdx].durationMs) {
            ++_queueIdx;
            if (_queueIdx < _queueLen) {
                _stepStartMs = nowMs;
                applyBuzzerTone(_queue[_queueIdx].freqHz);
            } else {
                stopAudio();
            }
        }
    }

    // 2. 推进 256 级 Gamma 暖白夜灯缓亮/缓灭
    if (_fading) {
        const uint32_t elapsed = nowMs - _fadeStartMs;
        if (elapsed >= _fadeDurationMs) {
            _fading = false;
            applyNightLedRawLevel(_ledTarget);
        } else {
            const float progress = static_cast<float>(elapsed) / static_cast<float>(_fadeDurationMs);
            const float interpolated =
                static_cast<float>(_ledStart) +
                progress * (static_cast<float>(_ledTarget) - static_cast<float>(_ledStart));
            int lvl = static_cast<int>(std::lround(interpolated));
            if (lvl < 0)   lvl = 0;
            if (lvl > 255) lvl = 255;
            if (static_cast<uint8_t>(lvl) != _ledCurrent) {
                applyNightLedRawLevel(static_cast<uint8_t>(lvl));
            }
        }
    }
}

void AudioLedController::prepareForDeepSleep(uint32_t fadeOutMs) {
    stopAudio();

    // 休眠前优雅缓灭暖白夜灯
    if (_initialized && _ledCurrent > 0 && fadeOutMs > 0) {
        setNightLedTarget(0, fadeOutMs);
        const uint32_t start = millis();
        while (_fading && (millis() - start) <= (fadeOutMs + 20)) {
            update(millis());
            delay(5);
        }
    }

    applyNightLedRawLevel(0);

    // 卸载 LEDC 通道并将 GPIO1 / GPIO20 显式拉低，确保休眠期间三极管彻底截止零漏电
    if (_initialized) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
        ledcDetach(PIN_NIGHT_LED);
        ledcDetach(PIN_BUZZ_PWM);
#else
        ledcDetachPin(PIN_NIGHT_LED);
        ledcDetachPin(PIN_BUZZ_PWM);
#endif
        _initialized = false;
    }

    digitalWrite(PIN_NIGHT_LED, LOW);
    pinMode(PIN_NIGHT_LED, OUTPUT);
    digitalWrite(PIN_BUZZ_PWM, LOW);
    pinMode(PIN_BUZZ_PWM, OUTPUT);
}
