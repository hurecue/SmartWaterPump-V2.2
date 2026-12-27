#include <Arduino.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <cmath>
#include <cstdio>

#include "pins.h"
#include "config.h"
#include "storage.h"
#include "encoder.h"
#include "pump_ctrl.h"
#include "battery.h"
#include "audio_led.h"
#include "ui_oled.h"

namespace {

StorageManager     g_storage;
RotaryEncoder      g_encoder;
PumpController     g_pump;
BatteryMonitor     g_battery;
AudioLedController g_audioLed;
OledUi             g_ui;

AppState g_state         = AppState::IDLE;
AppState g_alertReturn   = AppState::IDLE;
uint8_t  g_menuCursor    = 0;
uint16_t g_calibMeasured = 220;

uint32_t g_lastActivityMs = 0;
uint32_t g_alertStartMs   = 0;
bool     g_forceRedraw    = true;

char g_alertTitle[24]{};
char g_alertLine1[28]{};
char g_alertLine2[28]{};

void showAlert(const char* title, const char* line1, const char* line2,
               AppState returnState, uint32_t nowMs) {
    std::snprintf(g_alertTitle, sizeof(g_alertTitle), "%s", title ? title : "");
    std::snprintf(g_alertLine1, sizeof(g_alertLine1), "%s", line1 ? line1 : "");
    std::snprintf(g_alertLine2, sizeof(g_alertLine2), "%s", line2 ? line2 : "");
    g_alertReturn  = returnState;
    g_alertStartMs = nowMs;
    g_state        = AppState::ALERT;
    g_forceRedraw  = true;
}

void syncNightLedForState() {
    const PumpSettings& cfg = g_storage.get();
    if (!cfg.nightLedEnabled) {
        g_audioLed.setNightLedTarget(0, NIGHT_LED_FADE_MS);
        return;
    }

    if (g_state == AppState::PUMPING || g_state == AppState::CALIB_RUNNING) {
        g_audioLed.setNightLedTarget(NIGHT_LED_PUMP_LEVEL, 300);
    } else {
        g_audioLed.setNightLedTarget(NIGHT_LED_IDLE_LEVEL, NIGHT_LED_FADE_MS);
    }
}

void adjustTargetWater(int16_t detents, bool fastSpin) {
    if (detents == 0) {
        return;
    }

    const int32_t step = fastSpin ? static_cast<int32_t>(WATER_STEP_FAST_ML)
                                  : static_cast<int32_t>(WATER_STEP_SLOW_ML);
    int32_t nextMl = static_cast<int32_t>(g_storage.get().targetMl) +
                     static_cast<int32_t>(detents) * step;

    // 快旋时按 50ml 对齐，手感更利落
    if (fastSpin) {
        nextMl = ((nextMl + (WATER_STEP_FAST_ML / 2)) / WATER_STEP_FAST_ML) * WATER_STEP_FAST_ML;
    }

    if (nextMl < static_cast<int32_t>(WATER_MIN_ML)) nextMl = WATER_MIN_ML;
    if (nextMl > static_cast<int32_t>(WATER_MAX_ML)) nextMl = WATER_MAX_ML;

    g_storage.setTargetMl(static_cast<uint16_t>(nextMl));
    g_audioLed.play(SoundEffect::TICK);
    g_forceRedraw = true;
}

void handlePumpFinished(const PumpResult& res, uint32_t nowMs) {
    g_encoder.setImmediateClickMode(false);
    g_lastActivityMs = nowMs;

    if (res.finishedMode == PumpMode::DISPENSING) {
        if (res.dispensedMl > 0) {
            g_storage.addDispensedWater(res.dispensedMl);
        }
        // 停泵统一落盘，满足写磨损保护策略
        g_storage.saveIfDirty();

        switch (res.reason) {
            case PumpStopReason::COMPLETED:
                g_state = AppState::IDLE;
                g_audioLed.play(SoundEffect::PUMP_DONE);
                break;

            case PumpStopReason::USER_CANCELLED:
                g_state = AppState::IDLE;
                g_audioLed.play(SoundEffect::CANCEL);
                break;

            case PumpStopReason::SAFETY_TIMEOUT:
                g_audioLed.play(SoundEffect::TIMEOUT_ALARM, true);
                showAlert("DRY-RUN STOP", "Max 60s reached", "Check water supply",
                          AppState::IDLE, nowMs);
                break;

            case PumpStopReason::LOW_BATTERY: {
                g_audioLed.play(SoundEffect::LOW_BATTERY, true);
                char vBuf[24];
                std::snprintf(vBuf, sizeof(vBuf), "Voltage: %.2fV",
                              static_cast<double>(g_battery.voltageV()));
                showAlert("LOW BATTERY", vBuf, "Please recharge USB",
                          AppState::IDLE, nowMs);
                break;
            }

            default:
                g_state = AppState::IDLE;
                break;
        }
    } else if (res.finishedMode == PumpMode::CALIBRATING) {
        if (res.reason == PumpStopReason::COMPLETED) {
            // 默认预置当前流量估算出的 10 秒水量，方便用户微调
            int32_t estMl = static_cast<int32_t>(std::lround(g_storage.get().flowRateMlPerSec * 10.0f));
            if (estMl < static_cast<int32_t>(CALIB_MEASURED_MIN_ML)) estMl = CALIB_MEASURED_MIN_ML;
            if (estMl > static_cast<int32_t>(CALIB_MEASURED_MAX_ML)) estMl = CALIB_MEASURED_MAX_ML;
            g_calibMeasured = static_cast<uint16_t>(estMl);
            g_state         = AppState::CALIB_ADJUST;
            g_audioLed.play(SoundEffect::PUMP_DONE);
        } else if (res.reason == PumpStopReason::LOW_BATTERY) {
            g_audioLed.play(SoundEffect::LOW_BATTERY, true);
            showAlert("LOW BATTERY", "Calib aborted", "Recharge first",
                      AppState::MENU, nowMs);
        } else {
            g_state = AppState::CALIB_READY;
            g_audioLed.play(SoundEffect::CANCEL);
        }
    }

    syncNightLedForState();
    g_forceRedraw = true;
}

void enterDeepSleepNow() {
    // 1. 绝对保证水泵处于关闭状态
    PumpController::forceSafeOffImmediate();

    // 2. 如有悬而未决的数据修改，休眠前统一落盘至 NVS
    g_storage.saveIfDirty();

    // 3. 显示短暂休眠提示，并柔和熄灭暖白夜灯
    g_ui.showSleepSplash();
    g_audioLed.prepareForDeepSleep(350);

    // 4. 关闭 OLED 内部电荷泵进入最低功耗
    g_ui.enterPowerSave();

    // 5. 卸载编码器中断
    g_encoder.end();

    // 6. 锁定关键输出脚为低电平，严防 Deep Sleep 期间 MOS/三极管浮空误导通
    digitalWrite(PIN_PUMP_CTRL, LOW);
    pinMode(PIN_PUMP_CTRL, OUTPUT);
    digitalWrite(PIN_NIGHT_LED, LOW);
    pinMode(PIN_NIGHT_LED, OUTPUT);
    digitalWrite(PIN_BUZZ_PWM, LOW);
    pinMode(PIN_BUZZ_PWM, OUTPUT);

    gpio_hold_en(GPIO_PUMP_CTRL);
    gpio_hold_en(GPIO_NIGHT_LED);
    gpio_hold_en(GPIO_BUZZ_PWM);
    gpio_deep_sleep_hold_en();

    // 7. 配置 ESP32-C3 唯一硬件约定唤醒脚：GPIO5 (EC_SW) 低电平唤醒
    //    ESP32-C3 仅 GPIO0-GPIO5 支持 Deep Sleep GPIO 唤醒！
    pinMode(PIN_EC_SW, INPUT_PULLUP);
    gpio_pullup_en(GPIO_NUM_5);
    gpio_pulldown_dis(GPIO_NUM_5);
    esp_deep_sleep_enable_gpio_wakeup(1ULL << GPIO_NUM_5, ESP_GPIO_WAKEUP_GPIO_LOW);

    Serial.flush();
    delay(20);
    esp_deep_sleep_start();
}

void processIdleInput(const EncoderUpdate& ev, uint32_t nowMs) {
    if (ev.detents != 0) {
        adjustTargetWater(ev.detents, ev.fastSpin);
    }

    switch (ev.button) {
        case ButtonEvent::CLICK: {
            if (g_battery.isLowBatteryLocked()) {
                g_audioLed.play(SoundEffect::LOW_BATTERY, true);
                char vBuf[24];
                std::snprintf(vBuf, sizeof(vBuf), "Bat: %.2fV (<3.3V)",
                              static_cast<double>(g_battery.voltageV()));
                showAlert("LOW BATTERY", vBuf, "Recharge to pump",
                          AppState::IDLE, nowMs);
                return;
            }

            const PumpSettings& cfg = g_storage.get();
            if (g_pump.startDispense(cfg.targetMl, cfg.flowRateMlPerSec, nowMs)) {
                g_state = AppState::PUMPING;
                g_encoder.setImmediateClickMode(true); // 抽水期间短按零延迟急停
                g_audioLed.play(SoundEffect::START_PUMP);
                syncNightLedForState();
                g_forceRedraw = true;
            }
            break;
        }

        case ButtonEvent::DOUBLE_CLICK: {
            // 双击快捷切换起夜暖白灯
            const bool nextLed = !g_storage.get().nightLedEnabled;
            g_storage.setNightLedEnabled(nextLed);
            g_audioLed.play(SoundEffect::CLICK);
            syncNightLedForState();
            g_forceRedraw = true;
            break;
        }

        case ButtonEvent::LONG_PRESS:
            g_menuCursor  = 0;
            g_state       = AppState::MENU;
            g_audioLed.play(SoundEffect::CLICK);
            g_forceRedraw = true;
            break;

        default:
            break;
    }
}

void processMenuInput(const EncoderUpdate& ev, uint32_t nowMs) {
    constexpr uint8_t kCount = static_cast<uint8_t>(MenuItem::COUNT);

    if (ev.detents != 0) {
        int32_t next = static_cast<int32_t>(g_menuCursor) + static_cast<int32_t>(ev.detents);
        while (next < 0) next += kCount;
        next %= kCount;
        g_menuCursor = static_cast<uint8_t>(next);
        g_audioLed.play(SoundEffect::TICK);
        g_forceRedraw = true;
    }

    if (ev.button == ButtonEvent::LONG_PRESS) {
        g_storage.saveIfDirty();
        g_state = AppState::IDLE;
        g_audioLed.play(SoundEffect::CLICK);
        syncNightLedForState();
        g_forceRedraw = true;
        return;
    }

    if (ev.button == ButtonEvent::CLICK) {
        switch (static_cast<MenuItem>(g_menuCursor)) {
            case MenuItem::NIGHT_LED:
                g_storage.setNightLedEnabled(!g_storage.get().nightLedEnabled);
                g_audioLed.play(SoundEffect::CLICK);
                syncNightLedForState();
                break;

            case MenuItem::SOUND_MUTE: {
                const bool nextMute = !g_storage.get().muted;
                g_storage.setMuted(nextMute);
                g_audioLed.setMuted(nextMute);
                if (!nextMute) {
                    g_audioLed.play(SoundEffect::CLICK);
                }
                break;
            }

            case MenuItem::FLOW_CALIB:
                g_state = AppState::CALIB_READY;
                g_audioLed.play(SoundEffect::CLICK);
                break;

            case MenuItem::RESET_TODAY:
                g_storage.resetTodayWater();
                g_storage.saveIfDirty();
                g_audioLed.play(SoundEffect::PUMP_DONE);
                showAlert("TODAY RESET", "Today counter = 0", "Total kept safely",
                          AppState::MENU, nowMs);
                break;

            case MenuItem::TOTAL_WATER:
            case MenuItem::BATTERY_INFO:
                g_audioLed.play(SoundEffect::TICK);
                break;

            case MenuItem::EXIT_SAVE:
                g_storage.saveIfDirty();
                g_state = AppState::IDLE;
                g_audioLed.play(SoundEffect::CLICK);
                syncNightLedForState();
                break;

            default:
                break;
        }
        g_forceRedraw = true;
    }
}

void processCalibInput(const EncoderUpdate& ev, uint32_t nowMs) {
    if (g_state == AppState::CALIB_READY) {
        if (ev.button == ButtonEvent::LONG_PRESS) {
            g_state = AppState::MENU;
            g_audioLed.play(SoundEffect::CANCEL);
            g_forceRedraw = true;
        } else if (ev.button == ButtonEvent::CLICK) {
            if (g_battery.isLowBatteryLocked()) {
                g_audioLed.play(SoundEffect::LOW_BATTERY, true);
                showAlert("LOW BATTERY", "Cannot calibrate", "Recharge battery",
                          AppState::MENU, nowMs);
                return;
            }
            if (g_pump.startCalibration(nowMs)) {
                g_state = AppState::CALIB_RUNNING;
                g_encoder.setImmediateClickMode(true);
                g_audioLed.play(SoundEffect::START_PUMP);
                syncNightLedForState();
                g_forceRedraw = true;
            }
        }
        return;
    }

    if (g_state == AppState::CALIB_ADJUST) {
        if (ev.detents != 0) {
            const int32_t step = ev.fastSpin ? 10 : 1;
            int32_t next = static_cast<int32_t>(g_calibMeasured) +
                           static_cast<int32_t>(ev.detents) * step;
            if (next < static_cast<int32_t>(CALIB_MEASURED_MIN_ML)) next = CALIB_MEASURED_MIN_ML;
            if (next > static_cast<int32_t>(CALIB_MEASURED_MAX_ML)) next = CALIB_MEASURED_MAX_ML;
            g_calibMeasured = static_cast<uint16_t>(next);
            g_audioLed.play(SoundEffect::TICK);
            g_forceRedraw = true;
        }

        if (ev.button == ButtonEvent::CLICK) {
            const float newRate = static_cast<float>(g_calibMeasured) /
                                  (static_cast<float>(CALIB_PUMP_DURATION_MS) * 0.001f);
            g_storage.setFlowRate(newRate);
            g_storage.saveIfDirty();
            g_audioLed.play(SoundEffect::PUMP_DONE);

            char msg[24];
            std::snprintf(msg, sizeof(msg), "Saved: %.1f ml/s",
                          static_cast<double>(g_storage.get().flowRateMlPerSec));
            showAlert("CALIB SAVED", msg, "Ready to dispense",
                      AppState::IDLE, nowMs);
        } else if (ev.button == ButtonEvent::LONG_PRESS) {
            g_state = AppState::MENU;
            g_audioLed.play(SoundEffect::CANCEL);
            g_forceRedraw = true;
        }
    }
}

} // namespace

void setup() {
    // ========================================================================
    // 安全第一条：上电第一行必须先拉低 PIN_PUMP_CTRL 并设为输出，严防上电误喷水！
    // ========================================================================
    digitalWrite(PIN_PUMP, LOW);
    pinMode(PIN_PUMP, OUTPUT);
    digitalWrite(PIN_NIGHT_LED, LOW);
    pinMode(PIN_NIGHT_LED, OUTPUT);
    digitalWrite(PIN_BUZZ_PWM, LOW);
    pinMode(PIN_BUZZ_PWM, OUTPUT);

    // 解除 Deep Sleep 期间的引脚电平保持锁（电平寄存器已预置 LOW，解除零毛刺）
    gpio_deep_sleep_hold_dis();
    gpio_hold_dis(GPIO_PUMP_CTRL);
    gpio_hold_dis(GPIO_NIGHT_LED);
    gpio_hold_dis(GPIO_BUZZ_PWM);

    // 原生 USB-CDC 串口调试（不阻塞等待上位机连接，确保脱机纯电池供电秒启动）
    Serial.begin(115200);

    const esp_sleep_wakeup_cause_t wakeCause = esp_sleep_get_wakeup_cause();
    const bool wokeFromDeepSleep = (wakeCause == ESP_SLEEP_WAKEUP_GPIO);

    // 1. 加载 NVS 持久化配置
    g_storage.begin();
    const PumpSettings& cfg = g_storage.get();

    // 2. 初始化水泵、电池采样、蜂鸣器/暖白夜灯、OLED 与编码器
    g_pump.begin();
    g_battery.begin(cfg.batCalFactor);
    g_audioLed.begin(cfg.muted);
    g_ui.begin();

    // 若为 Deep Sleep 按键唤醒，吞掉当前按压直至松手，避免唤醒瞬间误触发抽水
    g_encoder.begin(wokeFromDeepSleep);

    g_state          = AppState::IDLE;
    g_lastActivityMs = millis();
    g_forceRedraw    = true;

    syncNightLedForState();
    if (!wokeFromDeepSleep) {
        g_audioLed.play(SoundEffect::CLICK);
    }

    Serial.printf("[SmartWaterPump %s] Boot OK (wakeCause=%d, target=%uml, flow=%.1fml/s, bat=%.2fV)\n",
                  FW_VERSION,
                  static_cast<int>(wakeCause),
                  static_cast<unsigned>(cfg.targetMl),
                  static_cast<double>(cfg.flowRateMlPerSec),
                  static_cast<double>(g_battery.voltageV()));
}

void loop() {
    const uint32_t nowMs = millis();

    // 1. 高速轮询编码器旋转与按键状态机
    const EncoderUpdate ev = g_encoder.poll(nowMs);
    if (ev.anyActivity) {
        g_lastActivityMs = nowMs;
    }

    // 2. 周期更新电池 ADC 采样、滤波与低电保护
    g_battery.update(nowMs, g_pump.isRunning());

    // 3. 推进非阻塞蜂鸣器与暖白夜灯 Gamma 淡入淡出
    g_audioLed.update(nowMs);

    // 4. 水泵控制与安全保护（干转 60s 超时 / 带载欠压急停 / 用户手动急停）
    if (g_pump.isRunning()) {
        g_lastActivityMs = nowMs;

        if (g_battery.shouldAbortPump()) {
            g_battery.clearAbortFlag();
            const PumpResult res = g_pump.stop(PumpStopReason::LOW_BATTERY, nowMs);
            handlePumpFinished(res, nowMs);
        } else if (ev.button == ButtonEvent::CLICK || ev.button == ButtonEvent::LONG_PRESS) {
            const PumpResult res = g_pump.stop(PumpStopReason::USER_CANCELLED, nowMs);
            handlePumpFinished(res, nowMs);
        } else {
            const PumpResult res = g_pump.update(nowMs);
            if (res.justStopped) {
                handlePumpFinished(res, nowMs);
            }
        }
    } else {
        // 非抽水状态下处理各界面交互
        switch (g_state) {
            case AppState::IDLE:
                processIdleInput(ev, nowMs);
                break;

            case AppState::MENU:
                processMenuInput(ev, nowMs);
                break;

            case AppState::CALIB_READY:
            case AppState::CALIB_ADJUST:
                processCalibInput(ev, nowMs);
                break;

            case AppState::ALERT:
                if (ev.button != ButtonEvent::NONE || ev.detents != 0 ||
                    (nowMs - g_alertStartMs) >= ALERT_DISPLAY_MS) {
                    g_state       = g_alertReturn;
                    g_forceRedraw = true;
                }
                break;

            default:
                g_state = AppState::IDLE;
                break;
        }
    }

    // 5. 30 秒无操作自动关屏并进入 ESP32-C3 真 Deep Sleep
    //    若按键仍被按住，延后休眠避免立即被低电平秒唤醒
    if (!g_pump.isRunning()) {
        if (g_encoder.isButtonPhysicallyPressed()) {
            g_lastActivityMs = nowMs;
        } else if ((nowMs - g_lastActivityMs) >= SLEEP_TIMEOUT_MS) {
            enterDeepSleepNow();
        }
    }

    // 6. 构建视图模型并按帧率刷新 OLED
    const PumpSettings& cfg = g_storage.get();
    UiViewModel vm{};
    vm.state             = g_state;
    vm.nowMs             = nowMs;
    vm.targetMl          = cfg.targetMl;
    vm.dispensedMl       = g_pump.dispensedMlFloat();
    vm.progressRatio     = g_pump.progressRatio(nowMs);
    vm.remainingSec      = g_pump.remainingSec(nowMs);
    vm.todayMl           = cfg.todayMl;
    vm.totalMl           = cfg.totalMl;
    vm.flowRateMlPerSec  = cfg.flowRateMlPerSec;
    vm.nightLedEnabled   = cfg.nightLedEnabled;
    vm.muted             = cfg.muted;
    vm.batteryVoltageV   = g_battery.voltageV();
    vm.batteryPercent    = g_battery.percent();
    vm.lowBatteryLocked  = g_battery.isLowBatteryLocked();
    vm.menuCursor        = g_menuCursor;
    vm.calibMeasuredMl   = g_calibMeasured;
    vm.calibRemainingSec = g_pump.remainingSec(nowMs);
    vm.calibProgress     = g_pump.progressRatio(nowMs);
    vm.alertTitle        = g_alertTitle;
    vm.alertLine1        = g_alertLine1;
    vm.alertLine2        = g_alertLine2;

    g_ui.render(vm, g_forceRedraw);
    g_forceRedraw = false;

    // 轻微让出 CPU（1ms）保持极低待机功耗与看门狗喂狗，同时按键/动画保持毫秒级响应
    delay(1);
}
