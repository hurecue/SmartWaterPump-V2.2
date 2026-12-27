#pragma once

#include <Arduino.h>
#include <driver/gpio.h>

/**
 * ============================================================================
 * SmartWaterPump V2.2 硬件引脚契约 (严格锁定 V2.1/V2.2 原理图实测网络)
 * 主控: ESP32-C3 SuperMini (USB-CDC 原生下载与调试，无外部串口芯片)
 * 严禁修改以下引脚定义！修改硬件前必须同步更新原理图与本文件。
 * ============================================================================
 */

// -------------------- 电池电压采样 (ADC1) --------------------
// 1:1 电阻分压 (100kΩ / 100kΩ + 100nF) 采样 VBAT_SW
// 4.2V 满电 -> 2.1V, 3.0V 欠压 -> 1.5V
constexpr uint8_t    PIN_BAT_ADC       = 0;
constexpr gpio_num_t GPIO_BAT_ADC      = GPIO_NUM_0;

// -------------------- 起夜暖白 LED (LEDC PWM) --------------------
// 高电平有效，经三极管 Q2 驱动暖白 LED (LED3)，支持 256 级 Gamma 缓亮缓灭
constexpr uint8_t    PIN_NIGHT_LED     = 1;
constexpr gpio_num_t GPIO_NIGHT_LED    = GPIO_NUM_1;

// -------------------- 5V 水泵控制 (AO3400 N-MOS) --------------------
// 高电平有效，经 100Ω 限流 + 10kΩ 下拉驱动 AO3400 N-MOS 控 5V 水泵
// 上电 setup() 第一行必须强制拉低并设为输出，严防上电误喷水！
constexpr uint8_t    PIN_PUMP_CTRL     = 3;
constexpr uint8_t    PIN_PUMP          = PIN_PUMP_CTRL;  // 兼容别名
constexpr gpio_num_t GPIO_PUMP_CTRL    = GPIO_NUM_3;

// -------------------- 0.96 寸 SSD1306 I2C OLED --------------------
// I2C 地址 0x3C，板载 4.7kΩ 上拉至 3.3V
constexpr uint8_t    PIN_OLED_SDA      = 4;
constexpr uint8_t    PIN_OLED_SCL      = 10;
constexpr gpio_num_t GPIO_OLED_SDA     = GPIO_NUM_4;
constexpr gpio_num_t GPIO_OLED_SCL     = GPIO_NUM_10;

// -------------------- EC11 旋转编码器 + 按键 --------------------
// EC_SW: 内部上拉 / 低电平有效，外部已做 RC 防抖
// 注意：ESP32-C3 仅 GPIO0-GPIO5 支持 Deep Sleep GPIO 唤醒，必须用 GPIO5 低电平唤醒！
constexpr uint8_t    PIN_EC_SW         = 5;
constexpr gpio_num_t GPIO_EC_SW        = GPIO_NUM_5;

// EC_A / EC_B: 30 定位 15 脉冲，外部已做 RC 硬件防抖
constexpr uint8_t    PIN_EC_A          = 6;
constexpr uint8_t    PIN_EC_B          = 7;
constexpr gpio_num_t GPIO_EC_A         = GPIO_NUM_6;
constexpr gpio_num_t GPIO_EC_B         = GPIO_NUM_7;

// -------------------- 无源蜂鸣器 MLT-8540H (LEDC PWM) --------------------
// 高电平有效，经三极管 Q3 驱动贴片无源蜂鸣器 (3.6V / 谐振频率 ~2.7 kHz)
constexpr uint8_t    PIN_BUZZ_PWM      = 20;
constexpr gpio_num_t GPIO_BUZZ_PWM     = GPIO_NUM_20;

// -------------------- 启动敏感脚保护说明 --------------------
// GPIO2、GPIO8、GPIO9 为 ESP32-C3 Boot Strapping 引脚，硬件全部悬空 NC。
// 固件严禁占用或驱动以上引脚！

// -------------------- 编译期硬件契约静态断言 --------------------
static_assert(PIN_BAT_ADC == 0 && PIN_BAT_ADC <= 4,
              "BAT_ADC must be GPIO0 (ESP32-C3 ADC1 channel 0)");
static_assert(PIN_EC_SW == 5 && PIN_EC_SW <= 5,
              "ESP32-C3 Deep Sleep GPIO wakeup strictly requires GPIO0-GPIO5 (EC_SW = GPIO5)");
static_assert(PIN_PUMP_CTRL == 3 && PIN_PUMP_CTRL != 2 && PIN_PUMP_CTRL != 8 && PIN_PUMP_CTRL != 9,
              "PUMP_CTRL must be GPIO3 and never use ESP32-C3 strapping pins (GPIO2/8/9)");
static_assert(PIN_NIGHT_LED == 1, "NIGHT_LED must be GPIO1");
static_assert(PIN_OLED_SDA == 4 && PIN_OLED_SCL == 10, "OLED I2C must be SDA=GPIO4, SCL=GPIO10");
static_assert(PIN_EC_A == 6 && PIN_EC_B == 7, "EC11 quadrature must be A=GPIO6, B=GPIO7");
static_assert(PIN_BUZZ_PWM == 20, "BUZZ_PWM must be GPIO20");
