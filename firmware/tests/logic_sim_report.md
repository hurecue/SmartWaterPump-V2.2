# SmartWaterPump V2.2 自动化业务逻辑仿真测试报告

- **执行时间**：2026-12-27 22:42:56
- **运行引擎**：Windows PowerShell 5.1 + 内嵌 .NET C# 1:1 固件状态机仿真引擎（参数与 LUT 全部实时解析自固件源码）
- **总验收结论**：**ALL PASS (39 / 39)**
- **统计**：通过 **39** 项 / 失败 **0** 项 / 共计 **39** 项断言

## 逐项断言明细

| 套件 | 测试项 | 结果 | 实测观测值 |
| :--- | :--- | :---: | :--- |
| `S1-PinContract` | pins.h 9 引脚严格锁定 | PASS | GPIO0/1/3/4/5/6/7/10/20 全数精确匹配 |
| `S1-PinContract` | Wokwi OLED I2C 接线 (SDA=4, SCL=10) | PASS | oled1:SDA->esp:4, oled1:SCL->esp:10 |
| `S1-PinContract` | Wokwi EC11 接线 (SW=5, CLK=6, DT=7) | PASS | SW=GPIO5, A=GPIO6, B=GPIO7 |
| `S1-PinContract` | Wokwi 电池电位器接线 (GPIO0) | PASS | bat_pot:SIG->esp:0 |
| `S1-PinContract` | Wokwi 水泵与夜灯指示接线 (GPIO3/GPIO1) | PASS | PUMP=GPIO3, NIGHT_LED=GPIO1 |
| `S1-PinContract` | Wokwi 无源蜂鸣器接线 (esp:RX=GPIO20) | PASS | esp:RX(GPIO20)->bz1:2, 且未与 serialMonitor RX 冲突 |
| `S1-PinContract` | Wokwi 3.3V/GND 供电引脚带官方序号 (3V3.1/3V3.2, GND.1/GND.2) | PASS | oled1/bat_pot->esp:3V3.1, ec1->esp:3V3.2, 无裸 esp:3V3/esp:GND |
| `S1-PinContract` | Wokwi 与固件均避开启动敏感脚 GPIO2/8/9 | PASS | GPIO2/8/9 100% 悬空 NC |
| `S1-PinContract` | setup() 第一行强制拉低 PIN_PUMP 防误喷 | PASS | 上电首两行即硬拉低并设输出 |
| `S2-Encoder` | 顺时针正交 6 步精准解码为 +3 格 | PASS | detents=3, fastSpin=False |
| `S2-Encoder` | 逆时针 4 步解码 -2 格且 60ms 内触发快旋加速 | PASS | detents=-2, fastSpin=True (<=95ms) |
| `S2-Encoder` | 高频机械抖动 20 次 Gray-Code 净误差为 0 | PASS | bounces=20 -> detents=0 |
| `S2-Encoder` | 短按经防抖与双击窗口后精确派发 CLICK | PASS | beforeWindow=None, afterWindow=Click |
| `S2-Encoder` | 双击精确识别为 DOUBLE_CLICK（快捷开关夜灯） | PASS | event=DoubleClick |
| `S2-Encoder` | 长按 >=750ms 即时触发 LONG_PRESS 且松手不重发 CLICK | PASS | hold=LongPress, afterRelease=None |
| `S2-Encoder` | 抽水急停模式按下瞬间 0 延迟派发 CLICK 且退出后无残留误触发 | PASS | estop=Click, postRelease=None |
| `S3-Battery` | Li-ion LUT 12 节点完整且端点 4.20V=100% / 3.30V=0% | PASS | nodes=12, 4.20V->100%, 3.30V->0% |
| `S3-Battery` | LUT 中点插值与越界钳位精确 | PASS | 4.005V=83%, 3.76V=45% |
| `S3-Battery` | 8 次突发去极大极小滤波完全剔除升压开关毛刺 | PASS | trimmedPinMv=1900 mV -> 3.8V |
| `S3-Battery` | 开机 3.80V 窗口预填满无低电误报 | PASS | V=3.8, pct=53% |
| `S3-Battery` | 空载降至 3.25V (<3.30V) 触发低电锁止 | PASS | filteredV=3.25V, locked=True |
| `S3-Battery` | 电压回升至 3.38V (<3.42V 迟滞上限) 维持锁止防抖动 | PASS | filteredV=3.38V, locked=True |
| `S3-Battery` | 电压回升至 3.45V (>=3.42V) 正常解除低电锁止 | PASS | filteredV=3.45V, locked=False |
| `S3-Battery` | 抽水瞬态浪涌压降 (<1.5s) 不误触发急停 | PASS | loadAbort=False |
| `S3-Battery` | 抽水带载持续欠压 (<3.15V >=1.5s) 触发强制停泵 | PASS | filteredV=3V, abort=True |
| `S4-PumpSafety` | 定量 250ml@22ml/s 精确 11364ms 自动停泵 | PASS | stop=Completed, ml=250, hw=False |
| `S4-PumpSafety` | 启停冷却保护拦截 136ms 内重启并放行 336ms 后重启 | PASS | 136ms=False, 336ms=True |
| `S4-PumpSafety` | 抽水 5.0s 手动急停立即断电并按实测记账 110ml | PASS | dispensed=110 ml |
| `S4-PumpSafety` | 1500ml@15ml/s(100s) 在 60000ms 触发干转安全硬停 | PASS | 59.999s=None, 60.000s=SafetyTimeout, disp=900ml, hw=False |
| `S4-PumpSafety` | 10 秒流量校准精准停机并由量杯 235ml 换算 23.5 ml/s | PASS | cal10s=Completed, newFlow=23.5 ml/s |
| `S5-GammaLED` | kGamma10Bit 长度 256、端点 0..1023、严格单调、最大误差 0 LSB | PASS | len=256, [0]=0, [128]=225, [255]=1023, maxErr=0 |
| `S5-GammaLED` | LEDC 通道隔离：夜灯 Ch0(Timer0) 与蜂鸣器 Ch2(Timer1) | PASS | NIGHT_LED=Ch0, BUZZER=Ch2 物理隔离不同 Timer |
| `S6-NVSWear` | 连续旋转 20 次期间 Flash 写入为 0，停泵合并落盘 1 次，无变化休眠 0 写入 | PASS | spinWrites=0, postPump=1 (3 changed fields), idleSleep=1 |
| `S7-DeepSleep` | 空闲 29999ms 保持在线，30000ms 精确进入 Deep Sleep | PASS | 29.999s=False, 30.000s=True |
| `S7-DeepSleep` | Deep Sleep 使用 ESP32-C3 合法 GPIO5 低电平唤醒 | PASS | 1ULL << GPIO_NUM_5, ESP_GPIO_WAKEUP_GPIO_LOW |
| `S7-DeepSleep` | Deep Sleep 唤醒吞键防误喷，松手后二次短按恢复正常抽水 | PASS | wakeSpurious=False, nextClick=Click |
| `S8-AudioCompat` | 静音时常规提示音静默，低电/超时安全告警通过 forceBypassMute=true 强制发声 | PASS | LOW_BATTERY & TIMEOUT_ALARM bypass mute |
| `S8-AudioCompat` | audio_led.cpp 全 LEDC 调用覆盖 Core 3.x / 2.x 条件编译分支 | PASS | 4/4 LEDC 代码块均受 #if ESP_ARDUINO_VERSION_MAJOR >= 3 保护 |
| `S8-AudioCompat` | encoder.cpp ISR 使用 REG_READ(GPIO_IN_REG) 原子读取且无 const DRAM 冲突 | PASS | IRAM_ATTR + REG_READ + non-const DRAM_ATTR 验证通过 |

## 源码参数提取快照

- **引脚映射 (`include/pins.h`)**：`BAT_ADC=GPIO0`, `NIGHT_LED=GPIO1`, `PUMP_CTRL=GPIO3`, `OLED_SDA=GPIO4`, `EC_SW=GPIO5`, `EC_A=GPIO6`, `EC_B=GPIO7`, `OLED_SCL=GPIO10`, `BUZZ_PWM=GPIO20`
- **保护阈值 (`include/config.h`)**：干转硬停 `60000 ms`、待机低电锁止 `< 3.3 V`、迟滞恢复 `>= 3.42 V`、带载急停 `< 3.15 V` 持续 `1500 ms`、自动休眠 `30000 ms`
- **查表提取验证**：`s_qemLut[16]` (16 项)、`kLiIonSocLut` (12 节点)、`kGamma10Bit[256]` (256 级, `0..1023`)
