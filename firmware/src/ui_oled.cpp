#include "ui_oled.h"
#include "pins.h"
#include "config.h"

#include <Wire.h>
#include <U8g2lib.h>
#include <cstdio>
#include <cmath>

namespace {

// 重要：ESP32-C3 使用硬件 I2C 时，必须在 U8g2 构造函数显式传入 (SCL=GPIO10, SDA=GPIO4)，
// 否则 U8g2 内部调用无参 Wire.begin() 会将引脚重置为板卡默认 GPIO8/9！
U8G2_SSD1306_128X64_NONAME_F_HW_I2C s_u8g2(
    OLED_ROTATION,
    U8X8_PIN_NONE,
    PIN_OLED_SCL,
    PIN_OLED_SDA
);

void formatVolumeShort(uint32_t ml, char* buf, size_t len) {
    if (ml >= 10000UL) {
        std::snprintf(buf, len, "%.1fL", static_cast<double>(ml) * 0.001);
    } else {
        std::snprintf(buf, len, "%lu ml", static_cast<unsigned long>(ml));
    }
}

void formatVolumeCompact(uint32_t ml, char* buf, size_t len) {
    if (ml >= 10000UL) {
        std::snprintf(buf, len, "%.1fL", static_cast<double>(ml) * 0.001);
    } else {
        std::snprintf(buf, len, "%luml", static_cast<unsigned long>(ml));
    }
}

} // namespace

bool OledUi::begin() {
    Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
    Wire.setClock(OLED_I2C_FREQ_HZ);

    s_u8g2.setI2CAddress(static_cast<uint8_t>(OLED_I2C_ADDR << 1));
    s_u8g2.setBusClock(OLED_I2C_FREQ_HZ);
    s_u8g2.begin();
    s_u8g2.setPowerSave(0);
    s_u8g2.setContrast(220);
    s_u8g2.setFontMode(1);
    s_u8g2.setDrawColor(1);

    _begun        = true;
    _lastRenderMs = 0;
    return true;
}

void OledUi::drawNightLedIcon(int16_t x, int16_t y, bool on) {
    // 7x9 迷你太阳/起夜灯矢量图标
    const int16_t cx = x + 3;
    const int16_t cy = y + 4;
    if (on) {
        s_u8g2.drawDisc(cx, cy, 2, U8G2_DRAW_ALL);
        s_u8g2.drawPixel(cx, cy - 4);
        s_u8g2.drawPixel(cx, cy + 4);
        s_u8g2.drawPixel(cx - 4, cy);
        s_u8g2.drawPixel(cx + 4, cy);
        s_u8g2.drawPixel(cx - 3, cy - 3);
        s_u8g2.drawPixel(cx + 3, cy - 3);
        s_u8g2.drawPixel(cx - 3, cy + 3);
        s_u8g2.drawPixel(cx + 3, cy + 3);
    } else {
        s_u8g2.drawCircle(cx, cy, 2, U8G2_DRAW_ALL);
    }
}

void OledUi::drawMuteIcon(int16_t x, int16_t y, bool muted) {
    // 迷你喇叭矢量图标 (x..x+7, y..y+8)
    s_u8g2.drawBox(x, y + 3, 2, 3);
    s_u8g2.drawVLine(x + 2, y + 2, 5);
    s_u8g2.drawVLine(x + 3, y + 1, 7);
    if (muted) {
        // 静音斜叉
        s_u8g2.drawLine(x + 5, y + 2, x + 8, y + 6);
        s_u8g2.drawLine(x + 8, y + 2, x + 5, y + 6);
    } else {
        // 声波纹
        s_u8g2.drawVLine(x + 5, y + 3, 3);
        s_u8g2.drawVLine(x + 7, y + 2, 5);
    }
}

void OledUi::drawBatteryIcon(int16_t x, int16_t y, uint8_t pct, bool lowAlert, uint32_t nowMs) {
    // 外框 16x9 + 右侧正极触点 2x5
    const bool blinkHide = lowAlert && (((nowMs / 350) % 2) == 0);
    s_u8g2.drawFrame(x, y, 16, 9);
    s_u8g2.drawBox(x + 16, y + 2, 2, 5);

    if (lowAlert) {
        if (!blinkHide) {
            // 低电内部绘制感叹号
            s_u8g2.drawVLine(x + 7, y + 2, 3);
            s_u8g2.drawPixel(x + 7, y + 6);
        }
        return;
    }

    int16_t fillW = static_cast<int16_t>((static_cast<uint16_t>(pct) * 12U + 50U) / 100U);
    if (fillW > 12) fillW = 12;
    if (pct > 0 && fillW < 1) fillW = 1;
    if (fillW > 0) {
        s_u8g2.drawBox(x + 2, y + 2, fillW, 5);
    }
}

void OledUi::drawTopBar(const UiViewModel& vm, const char* badge) {
    // 左侧状态图标
    drawNightLedIcon(1, 2, vm.nightLedEnabled);
    drawMuteIcon(12, 2, vm.muted);

    // 模式微标
    if (badge != nullptr && badge[0] != '\0') {
        s_u8g2.setFont(u8g2_font_5x8_tr);
        s_u8g2.drawStr(25, 9, badge);
    }

    // 右侧精准电量百分比 + 电池图形
    char pctBuf[8];
    std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(vm.batteryPercent));
    s_u8g2.setFont(u8g2_font_5x8_tr);
    const int16_t pctW = s_u8g2.getStrWidth(pctBuf);
    s_u8g2.drawStr(107 - pctW, 9, pctBuf);
    drawBatteryIcon(109, 2, vm.batteryPercent, vm.lowBatteryLocked, vm.nowMs);

    // 顶栏分割线
    s_u8g2.drawHLine(0, 12, 128);
}

void OledUi::drawIdleScreen(const UiViewModel& vm) {
    drawTopBar(vm, vm.lowBatteryLocked ? "LOW!" : "READY");

    // 中央大号设定水量读数 + 单位 ml
    char numBuf[12];
    std::snprintf(numBuf, sizeof(numBuf), "%u", static_cast<unsigned>(vm.targetMl));

    s_u8g2.setFont(u8g2_font_logisoso28_tn);
    const int16_t numW = s_u8g2.getStrWidth(numBuf);
    s_u8g2.setFont(u8g2_font_7x14B_tr);
    const int16_t unitW = s_u8g2.getStrWidth("ml");

    const int16_t totalW = numW + 4 + unitW;
    int16_t startX = (128 - totalW) / 2;
    if (startX < 2) startX = 2;

    s_u8g2.setFont(u8g2_font_logisoso28_tn);
    s_u8g2.drawStr(startX, 46, numBuf);

    s_u8g2.setFont(u8g2_font_7x14B_tr);
    s_u8g2.drawStr(startX + numW + 4, 46, "ml");

    // 底部信息分割点线
    for (int16_t x = 0; x < 128; x += 4) {
        s_u8g2.drawPixel(x, 52);
    }

    // 底部左侧：今日饮水累计；右侧：实时电压 / 低电警告
    char todayBuf[20];
    char volCompact[12];
    formatVolumeCompact(vm.todayMl, volCompact, sizeof(volCompact));
    std::snprintf(todayBuf, sizeof(todayBuf), "DAY:%s", volCompact);

    s_u8g2.setFont(u8g2_font_5x8_tr);
    s_u8g2.drawStr(1, 62, todayBuf);

    char rightBuf[16];
    if (vm.lowBatteryLocked) {
        std::snprintf(rightBuf, sizeof(rightBuf), "CHARGE!");
    } else {
        std::snprintf(rightBuf, sizeof(rightBuf), "%.2fV", static_cast<double>(vm.batteryVoltageV));
    }
    const int16_t rightW = s_u8g2.getStrWidth(rightBuf);
    s_u8g2.drawStr(127 - rightW, 62, rightBuf);
}

void OledUi::drawPumpingScreen(const UiViewModel& vm) {
    // 顶部流动动画徽章
    static const char* const kFlowAnim[4] = { "PUMP>", "PUMP>>", "PUMP>>>", "PUMP >>" };
    const uint8_t phase = static_cast<uint8_t>((vm.nowMs / 180) % 4);
    drawTopBar(vm, kFlowAnim[phase]);

    // 实时已出水量大字 + 目标水量
    const uint32_t dispRounded = static_cast<uint32_t>(std::lround(vm.dispensedMl));
    char curBuf[12];
    char tgtBuf[16];
    std::snprintf(curBuf, sizeof(curBuf), "%lu", static_cast<unsigned long>(dispRounded));
    std::snprintf(tgtBuf, sizeof(tgtBuf), "/%uml", static_cast<unsigned>(vm.targetMl));

    s_u8g2.setFont(u8g2_font_logisoso22_tn);
    const int16_t curW = s_u8g2.getStrWidth(curBuf);
    s_u8g2.setFont(u8g2_font_6x12_tr);
    const int16_t tgtW = s_u8g2.getStrWidth(tgtBuf);

    int16_t startX = (128 - (curW + 3 + tgtW)) / 2;
    if (startX < 2) startX = 2;

    s_u8g2.setFont(u8g2_font_logisoso22_tn);
    s_u8g2.drawStr(startX, 39, curBuf);
    s_u8g2.setFont(u8g2_font_6x12_tr);
    s_u8g2.drawStr(startX + curW + 3, 38, tgtBuf);

    // 动态条纹进度条 (x=2, y=44, w=124, h=9)
    float ratio = vm.progressRatio;
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;

    s_u8g2.drawRFrame(2, 44, 124, 9, 2);
    const int16_t innerMaxW = 120;
    const int16_t fillW     = static_cast<int16_t>(std::lround(ratio * static_cast<float>(innerMaxW)));
    if (fillW > 0) {
        s_u8g2.drawBox(4, 46, fillW, 5);
        // 动态斜纹流光镂空（在已填充区域内移动）
        const int16_t shift = static_cast<int16_t>((vm.nowMs / 65) % 8);
        s_u8g2.setDrawColor(0);
        for (int16_t px = 4 + shift; px < 4 + fillW; px += 8) {
            for (int16_t dy = 0; dy < 5; ++dy) {
                const int16_t sx = px - dy;
                if (sx >= 4 && sx < 4 + fillW) {
                    s_u8g2.drawPixel(sx, 46 + dy);
                }
            }
        }
        s_u8g2.setDrawColor(1);
    }

    // 底部：剩余时间 ETA 与急停提示
    char etaBuf[16];
    std::snprintf(etaBuf, sizeof(etaBuf), "ETA %.1fs", static_cast<double>(vm.remainingSec));
    s_u8g2.setFont(u8g2_font_5x8_tr);
    s_u8g2.drawStr(2, 62, etaBuf);

    const char* stopHint = "[PRESS:STOP]";
    s_u8g2.drawStr(126 - s_u8g2.getStrWidth(stopHint), 62, stopHint);
}

void OledUi::drawMenuScreen(const UiViewModel& vm) {
    drawTopBar(vm, "MENU");

    constexpr uint8_t kItemCount   = static_cast<uint8_t>(MenuItem::COUNT);
    constexpr uint8_t kVisibleRows = 4;

    uint8_t cursor = vm.menuCursor;
    if (cursor >= kItemCount) cursor = kItemCount - 1;

    // 计算平滑滚动窗口起始行
    uint8_t topIdx = 0;
    if (cursor >= kVisibleRows) {
        topIdx = static_cast<uint8_t>(cursor - kVisibleRows + 1);
    }
    if (topIdx + kVisibleRows > kItemCount) {
        topIdx = static_cast<uint8_t>(kItemCount - kVisibleRows);
    }

    s_u8g2.setFont(u8g2_font_6x12_tr);

    for (uint8_t row = 0; row < kVisibleRows; ++row) {
        const uint8_t idx = static_cast<uint8_t>(topIdx + row);
        if (idx >= kItemCount) break;

        const int16_t yTop      = static_cast<int16_t>(15 + row * 12);
        const int16_t yBaseline = static_cast<int16_t>(yTop + 9);
        const bool    selected  = (idx == cursor);

        const char* label = "";
        char valBuf[16]   = "";

        switch (static_cast<MenuItem>(idx)) {
            case MenuItem::NIGHT_LED:
                label = "Night LED";
                std::snprintf(valBuf, sizeof(valBuf), "%s", vm.nightLedEnabled ? "ON" : "OFF");
                break;
            case MenuItem::SOUND_MUTE:
                label = "Mute Mode";
                std::snprintf(valBuf, sizeof(valBuf), "%s", vm.muted ? "ON" : "OFF");
                break;
            case MenuItem::FLOW_CALIB:
                label = "Flow Cal";
                std::snprintf(valBuf, sizeof(valBuf), "%.1f/s", static_cast<double>(vm.flowRateMlPerSec));
                break;
            case MenuItem::RESET_TODAY:
                label = "Clr Today";
                formatVolumeCompact(vm.todayMl, valBuf, sizeof(valBuf));
                break;
            case MenuItem::TOTAL_WATER:
                label = "Total";
                formatVolumeShort(vm.totalMl, valBuf, sizeof(valBuf));
                break;
            case MenuItem::BATTERY_INFO:
                label = "Battery";
                std::snprintf(valBuf, sizeof(valBuf), "%.2fV", static_cast<double>(vm.batteryVoltageV));
                break;
            case MenuItem::EXIT_SAVE:
                label = "Exit & Save";
                std::snprintf(valBuf, sizeof(valBuf), ">>");
                break;
            default:
                break;
        }

        if (selected) {
            s_u8g2.drawRBox(1, yTop, 121, 11, 2);
            s_u8g2.setDrawColor(0);
        }

        s_u8g2.drawStr(4, yBaseline, label);
        const int16_t valW = s_u8g2.getStrWidth(valBuf);
        s_u8g2.drawStr(119 - valW, yBaseline, valBuf);

        if (selected) {
            s_u8g2.setDrawColor(1);
        }
    }

    // 右侧滚动条轨道 (x = 125..126, y = 15..62)
    constexpr int16_t trackY = 15;
    constexpr int16_t trackH = 47;
    s_u8g2.drawVLine(126, trackY, trackH);
    const int16_t thumbH = static_cast<int16_t>((trackH * kVisibleRows) / kItemCount);
    const int16_t thumbY = static_cast<int16_t>(
        trackY + ((trackH - thumbH) * cursor) / (kItemCount - 1)
    );
    s_u8g2.drawBox(124, thumbY, 3, thumbH);
}

void OledUi::drawCalibReadyScreen(const UiViewModel& vm) {
    drawTopBar(vm, "CALIB");

    s_u8g2.setFont(u8g2_font_6x12_tr);
    s_u8g2.drawStr(4, 27, "1.Put measuring cup");
    s_u8g2.drawStr(4, 40, "2.Pump runs 10.0s");

    char curFlow[24];
    std::snprintf(curFlow, sizeof(curFlow), "Now: %.1f ml/s", static_cast<double>(vm.flowRateMlPerSec));
    s_u8g2.setFont(u8g2_font_5x8_tr);
    s_u8g2.drawStr(4, 52, curFlow);
    s_u8g2.drawStr(4, 62, "[CLICK:GO] [HOLD:BACK]");
}

void OledUi::drawCalibRunningScreen(const UiViewModel& vm) {
    drawTopBar(vm, "CAL 10S");

    char secBuf[16];
    std::snprintf(secBuf, sizeof(secBuf), "%.1f", static_cast<double>(vm.calibRemainingSec));

    s_u8g2.setFont(u8g2_font_logisoso22_tn);
    const int16_t w = s_u8g2.getStrWidth(secBuf);
    s_u8g2.setFont(u8g2_font_7x14B_tr);
    const int16_t sw = s_u8g2.getStrWidth("s");

    const int16_t sx = (128 - (w + 3 + sw)) / 2;
    s_u8g2.setFont(u8g2_font_logisoso22_tn);
    s_u8g2.drawStr(sx, 39, secBuf);
    s_u8g2.setFont(u8g2_font_7x14B_tr);
    s_u8g2.drawStr(sx + w + 3, 39, "s");

    float ratio = vm.calibProgress;
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;

    s_u8g2.drawRFrame(4, 44, 120, 8, 2);
    const int16_t fillW = static_cast<int16_t>(std::lround(ratio * 116.0f));
    if (fillW > 0) {
        s_u8g2.drawBox(6, 46, fillW, 4);
    }

    s_u8g2.setFont(u8g2_font_5x8_tr);
    const char* hint = "[PRESS:CANCEL]";
    s_u8g2.drawStr((128 - s_u8g2.getStrWidth(hint)) / 2, 62, hint);
}

void OledUi::drawCalibAdjustScreen(const UiViewModel& vm) {
    drawTopBar(vm, "SET ML");

    char mlBuf[12];
    std::snprintf(mlBuf, sizeof(mlBuf), "%u", static_cast<unsigned>(vm.calibMeasuredMl));

    s_u8g2.setFont(u8g2_font_logisoso22_tn);
    const int16_t w = s_u8g2.getStrWidth(mlBuf);
    s_u8g2.setFont(u8g2_font_6x12_tr);
    const int16_t uw = s_u8g2.getStrWidth("ml (10s)");

    int16_t sx = (128 - (w + 4 + uw)) / 2;
    if (sx < 2) sx = 2;

    s_u8g2.setFont(u8g2_font_logisoso22_tn);
    s_u8g2.drawStr(sx, 39, mlBuf);
    s_u8g2.setFont(u8g2_font_6x12_tr);
    s_u8g2.drawStr(sx + w + 4, 38, "ml (10s)");

    const float previewRate = static_cast<float>(vm.calibMeasuredMl) / 10.0f;
    char rateBuf[24];
    std::snprintf(rateBuf, sizeof(rateBuf), "Flow => %.1f ml/s", static_cast<double>(previewRate));
    s_u8g2.drawStr((128 - s_u8g2.getStrWidth(rateBuf)) / 2, 51, rateBuf);

    s_u8g2.setFont(u8g2_font_5x8_tr);
    const char* hint = "[TURN:ADJ] [CLICK:SAVE]";
    s_u8g2.drawStr((128 - static_cast<int16_t>(s_u8g2.getStrWidth(hint))) / 2, 62, hint);
}

void OledUi::drawAlertScreen(const UiViewModel& vm) {
    drawTopBar(vm, "ALERT");

    s_u8g2.drawRFrame(2, 16, 124, 46, 4);

    if (vm.alertTitle != nullptr) {
        s_u8g2.setFont(u8g2_font_7x14B_tr);
        const int16_t w = s_u8g2.getStrWidth(vm.alertTitle);
        s_u8g2.drawStr((128 - w) / 2, 32, vm.alertTitle);
    }

    s_u8g2.setFont(u8g2_font_6x12_tr);
    if (vm.alertLine1 != nullptr) {
        const int16_t w = s_u8g2.getStrWidth(vm.alertLine1);
        s_u8g2.drawStr((128 - w) / 2, 46, vm.alertLine1);
    }
    if (vm.alertLine2 != nullptr) {
        s_u8g2.setFont(u8g2_font_5x8_tr);
        const int16_t w = s_u8g2.getStrWidth(vm.alertLine2);
        s_u8g2.drawStr((128 - w) / 2, 57, vm.alertLine2);
    }
}

void OledUi::render(const UiViewModel& vm, bool force) {
    if (!_begun) {
        return;
    }
    if (!force && (vm.nowMs - _lastRenderMs) < UI_REFRESH_INTERVAL_MS) {
        return;
    }
    _lastRenderMs = vm.nowMs;

    s_u8g2.clearBuffer();
    switch (vm.state) {
        case AppState::IDLE:
            drawIdleScreen(vm);
            break;
        case AppState::PUMPING:
            drawPumpingScreen(vm);
            break;
        case AppState::MENU:
            drawMenuScreen(vm);
            break;
        case AppState::CALIB_READY:
            drawCalibReadyScreen(vm);
            break;
        case AppState::CALIB_RUNNING:
            drawCalibRunningScreen(vm);
            break;
        case AppState::CALIB_ADJUST:
            drawCalibAdjustScreen(vm);
            break;
        case AppState::ALERT:
            drawAlertScreen(vm);
            break;
    }
    s_u8g2.sendBuffer();
}

void OledUi::showSleepSplash() {
    if (!_begun) {
        return;
    }
    s_u8g2.clearBuffer();
    s_u8g2.setFont(u8g2_font_7x14B_tr);
    const char* msg = "SLEEPING...";
    s_u8g2.drawStr((128 - s_u8g2.getStrWidth(msg)) / 2, 34, msg);
    s_u8g2.setFont(u8g2_font_5x8_tr);
    const char* sub = "Press knob to wake";
    s_u8g2.drawStr((128 - s_u8g2.getStrWidth(sub)) / 2, 49, sub);
    s_u8g2.sendBuffer();
}

void OledUi::enterPowerSave() {
    if (!_begun) {
        return;
    }
    s_u8g2.clearBuffer();
    s_u8g2.sendBuffer();
    s_u8g2.setPowerSave(1);
}
