#pragma once

#include <Arduino.h>

enum class AppState : uint8_t {
    IDLE = 0,
    PUMPING,
    MENU,
    CALIB_READY,
    CALIB_RUNNING,
    CALIB_ADJUST,
    ALERT
};

enum class MenuItem : uint8_t {
    NIGHT_LED = 0,
    SOUND_MUTE,
    FLOW_CALIB,
    RESET_TODAY,
    TOTAL_WATER,
    BATTERY_INFO,
    EXIT_SAVE,
    COUNT
};

struct UiViewModel {
    AppState state              = AppState::IDLE;
    uint32_t nowMs              = 0;

    // 核心业务数据
    uint16_t targetMl           = 250;
    float    dispensedMl        = 0.0f;
    float    progressRatio      = 0.0f;
    float    remainingSec       = 0.0f;
    uint32_t todayMl            = 0;
    uint32_t totalMl            = 0;
    float    flowRateMlPerSec   = 22.0f;

    // 状态标志与电池信息
    bool     nightLedEnabled    = true;
    bool     muted              = false;
    float    batteryVoltageV    = 3.80f;
    uint8_t  batteryPercent     = 50;
    bool     lowBatteryLocked   = false;

    // 菜单与校准视图数据
    uint8_t  menuCursor         = 0;
    uint16_t calibMeasuredMl    = 220;
    float    calibRemainingSec  = 10.0f;
    float    calibProgress      = 0.0f;

    // 告警/提示浮层文案
    const char* alertTitle      = nullptr;
    const char* alertLine1      = nullptr;
    const char* alertLine2      = nullptr;
};

class OledUi {
public:
    OledUi() = default;

    bool begin();

    // 按帧率节流刷新整个 UI（force=true 立即重绘）
    void render(const UiViewModel& vm, bool force = false);

    // 进入 Deep Sleep 前显示短暂告别画面并关闭 OLED 内部电荷泵
    void showSleepSplash();
    void enterPowerSave();

private:
    void drawTopBar(const UiViewModel& vm, const char* badge);
    void drawBatteryIcon(int16_t x, int16_t y, uint8_t pct, bool lowAlert, uint32_t nowMs);
    void drawNightLedIcon(int16_t x, int16_t y, bool on);
    void drawMuteIcon(int16_t x, int16_t y, bool muted);

    void drawIdleScreen(const UiViewModel& vm);
    void drawPumpingScreen(const UiViewModel& vm);
    void drawMenuScreen(const UiViewModel& vm);
    void drawCalibReadyScreen(const UiViewModel& vm);
    void drawCalibRunningScreen(const UiViewModel& vm);
    void drawCalibAdjustScreen(const UiViewModel& vm);
    void drawAlertScreen(const UiViewModel& vm);

    uint32_t _lastRenderMs = 0;
    bool     _begun        = false;
};
