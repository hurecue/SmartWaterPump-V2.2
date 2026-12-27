#pragma once

#include <Arduino.h>

// 兼容 ESP32 Arduino Core 2.x 与 3.x 版本检测宏
#ifdef __has_include
#  if __has_include(<esp_arduino_version.h>)
#    include <esp_arduino_version.h>
#  endif
#endif
#ifndef ESP_ARDUINO_VERSION_MAJOR
#define ESP_ARDUINO_VERSION_MAJOR 2
#endif

constexpr char FW_VERSION[] = "V2.2.0";

/**
 * ============================================================================
 * SmartWaterPump V2.2 系统全局参数配置
 * 可根据实际水泵批次、OLED 模组安装方向与使用习惯在此微调
 * ============================================================================
 */

// -------------------- OLED 显示屏配置 --------------------
constexpr uint8_t  OLED_I2C_ADDR            = 0x3C;     // 7-bit I2C 地址
constexpr uint32_t OLED_I2C_FREQ_HZ         = 400000;   // 400 kHz 快速 I2C
constexpr uint32_t UI_REFRESH_INTERVAL_MS   = 33;       // ~30 FPS 流畅动画刷新

// 屏幕方向选择: U8G2_R0 (正常 0°), U8G2_R2 (倒装 180°)
#ifndef OLED_ROTATION
#define OLED_ROTATION U8G2_R0
#endif

// -------------------- 编码器 EC11 参数 --------------------
// 30 定位 15 脉冲编码器: 每转动 1 个机械定位格产生 2 次正交状态跳变
// 若更换为 20 定位 20 脉冲编码器，请将此值改为 4
constexpr int8_t   EC11_STEPS_PER_DETENT    = 2;
constexpr bool     EC11_INVERT_DIR          = false;    // 旋转方向反向开关
constexpr uint32_t ENC_DEBOUNCE_MS          = 25;       // 按键软件二次防抖 (配合外部 RC)
constexpr uint32_t ENC_LONG_PRESS_MS        = 750;      // 长按判定阈值 (进入设置菜单)
constexpr uint32_t ENC_DOUBLE_CLICK_MS      = 260;      // 双击判定窗口 (快捷开关夜灯)
constexpr uint32_t ENC_ACCEL_WINDOW_MS      = 95;       // 两次旋转间隔小于此值触发加速步进

// -------------------- 水量设定与水泵安全参数 --------------------
constexpr uint16_t WATER_MIN_ML             = 50;       // 最小可设定水量 (ml)
constexpr uint16_t WATER_MAX_ML             = 1500;     // 最大可设定水量 (ml)
constexpr uint16_t WATER_DEFAULT_ML         = 250;      // 出厂默认杯量 (ml)
constexpr uint16_t WATER_STEP_SLOW_ML       = 10;       // 慢旋微调步进 (ml)
constexpr uint16_t WATER_STEP_FAST_ML       = 50;       // 快旋加速步进 (ml)

constexpr float    FLOW_RATE_DEFAULT_ML_S   = 22.0f;    // 5V 370 泵默认流量 (~1.32 L/min)
constexpr float    FLOW_RATE_MIN_ML_S       = 5.0f;     // 允许校准的最小流量 (ml/s)
constexpr float    FLOW_RATE_MAX_ML_S       = 60.0f;    // 允许校准的最大流量 (ml/s)
constexpr uint32_t CALIB_PUMP_DURATION_MS   = 10000;    // 流量校准标准抽水时长: 10.0 秒
constexpr uint16_t CALIB_MEASURED_MIN_ML    = 50;       // 校准可调最小实测值 (ml)
constexpr uint16_t CALIB_MEASURED_MAX_ML    = 600;      // 校准可调最大实测值 (ml)

constexpr uint32_t PUMP_MAX_RUN_MS          = 60000;    // 干转/超时安全保护: 单次最长 60 秒强制停机!
constexpr uint32_t PUMP_RESTART_COOLDOWN_MS = 300;      // 启停冷却保护，降低升压冲击

// -------------------- 电池 ADC 与低电保护参数 --------------------
constexpr float    BAT_DIVIDER_RATIO        = 2.00f;    // 100kΩ / 100kΩ 1:1 分压还原倍数
constexpr float    BAT_CAL_DEFAULT          = 1.00f;    // 出厂默认 ADC 微调系数
constexpr float    BAT_CAL_MIN              = 0.85f;
constexpr float    BAT_CAL_MAX              = 1.15f;

constexpr float    BAT_LOW_IDLE_CUTOFF_V    = 3.30f;    // 待机低电锁止阈值 (< 3.30V 禁止启动抽水)
constexpr float    BAT_LOW_LOAD_CUTOFF_V    = 3.15f;    // 抽水带载严重欠压停机阈值 (抗瞬间启动压降)
constexpr float    BAT_LOW_RECOVER_V        = 3.42f;    // 低电解除迟滞恢复阈值
constexpr uint32_t BAT_LOAD_LOW_CONFIRM_MS  = 1500;     // 抽水中欠压持续确认时长 (ms)
constexpr uint32_t BAT_SAMPLE_INTERVAL_MS   = 250;      // ADC 采样周期 (ms)
constexpr uint8_t  BAT_BURST_SAMPLES        = 8;        // 单次采样突发次数 (去极值平均)
constexpr uint8_t  BAT_FILTER_WINDOW        = 8;        // 滑动均值滤波窗口长度

// -------------------- 暖白夜灯 & 无源蜂鸣器 LEDC 参数 --------------------
// 重要：ESP32-C3 LEDC 通道 0/1 共享 Timer0，通道 2/3 共享 Timer1。
// 将夜灯分配至通道 0，蜂鸣器分配至通道 2，彻底隔离两个 Timer，防止蜂鸣变调引起夜灯闪烁！
constexpr uint8_t  LEDC_CH_NIGHT_LED        = 0;        // Timer 0
constexpr uint8_t  LEDC_CH_BUZZER           = 2;        // Timer 1

constexpr uint32_t NIGHT_LED_PWM_FREQ_HZ    = 5000;     // 5 kHz 无频闪 PWM
constexpr uint8_t  NIGHT_LED_PWM_RES_BITS   = 10;       // 10-bit (0..1023) 实现极低亮平滑 Gamma 呼吸
constexpr uint8_t  NIGHT_LED_IDLE_LEVEL     = 115;      // 待机起夜柔和亮度 (0..255)
constexpr uint8_t  NIGHT_LED_PUMP_LEVEL     = 245;      // 抽水照明高亮亮度 (0..255)
constexpr uint32_t NIGHT_LED_FADE_MS        = 550;      // 缓亮/缓灭过渡时间 (ms)

constexpr uint32_t BUZZ_RESONANT_HZ         = 2700;     // MLT-8540H 谐振频率 ~2.7 kHz
constexpr uint8_t  BUZZ_PWM_RES_BITS        = 8;        // 蜂鸣器 LEDC 分辨率

// -------------------- 电源管理与 Deep Sleep 参数 --------------------
constexpr uint32_t SLEEP_TIMEOUT_MS         = 30000;    // 30 秒无操作自动关屏并进入 ESP32-C3 真 Deep Sleep
constexpr uint32_t ALERT_DISPLAY_MS         = 2600;     // 告警弹窗自动返回时间 (ms)

// -------------------- NVS 存储配置 --------------------
constexpr char     NVS_NAMESPACE[]          = "swpump_v22";
constexpr uint32_t NVS_SCHEMA_VERSION       = 0x00020200;
