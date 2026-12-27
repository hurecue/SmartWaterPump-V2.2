#pragma once

#include <Arduino.h>

enum class SoundEffect : uint8_t {
    NONE = 0,
    TICK,           // 编码器旋转极短微声
    CLICK,          // 按键短促确认音
    START_PUMP,     // 开始抽水上扬双音
    PUMP_DONE,      // 定量完成悦耳双音
    CANCEL,         // 手动急停短促提示音
    LOW_BATTERY,    // 低电三连鸣警报
    TIMEOUT_ALARM   // 60 秒干转超时长双鸣警报
};

class AudioLedController {
public:
    AudioLedController() = default;

    void begin(bool muted);

    // 静音模式开关（true 时屏蔽所有非关键或常规提示音）
    void setMuted(bool muted);
    bool isMuted() const { return _muted; }

    // 播放无源蜂鸣器非阻塞音效（MLT-8540H 谐振 ~2.7 kHz）
    // critical: true 表示安全级告警，可按需选择是否无视静音（默认遵循静音设置，低电视觉必报）
    void play(SoundEffect sfx, bool forceBypassMute = false);
    void stopAudio();

    // 设定暖白夜灯目标亮度 (0..255，自动通过 256 级 Gamma 曲线缓亮/缓灭)
    void setNightLedTarget(uint8_t level, uint32_t fadeDurationMs = 550);
    uint8_t nightLedCurrentLevel() const { return _ledCurrent; }

    // 非阻塞周期更新（推进蜂鸣器音符队列与夜灯 Gamma 淡入淡出）
    void update(uint32_t nowMs);

    // 休眠前优雅缓灭夜灯并彻底释放 LEDC / 拉低 GPIO1 与 GPIO20
    void prepareForDeepSleep(uint32_t fadeOutMs = 350);

private:
    struct ToneStep {
        uint16_t freqHz;      // 0 表示静默间隔
        uint16_t durationMs;
    };

    static constexpr uint8_t MAX_TONE_STEPS = 8;

    void applyNightLedRawLevel(uint8_t level);
    void applyBuzzerTone(uint16_t freqHz);

    bool     _initialized      = false;
    bool     _muted            = false;

    // 蜂鸣器非阻塞序列状态
    ToneStep _queue[MAX_TONE_STEPS]{};
    uint8_t  _queueLen         = 0;
    uint8_t  _queueIdx         = 0;
    bool     _playingAudio     = false;
    uint32_t _stepStartMs      = 0;

    // 暖白夜灯 Gamma 缓亮缓灭状态
    uint8_t  _ledCurrent       = 0;
    uint8_t  _ledStart         = 0;
    uint8_t  _ledTarget        = 0;
    uint32_t _fadeStartMs      = 0;
    uint32_t _fadeDurationMs   = 0;
    bool     _fading           = false;
};
