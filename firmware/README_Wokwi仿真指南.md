# SmartWaterPump V2.2 — Wokwi 交互式仿真与业务逻辑验证指南

本目录已内置完整的 **Wokwi 仿真配置文件**（`diagram.json`、`wokwi.toml`、`libraries.txt`），并配套了一套免外部依赖的 **自动化业务逻辑仿真测试脚本**（`tests/run_logic_sim.ps1`），可在打板焊接前完整验证 OLED 交互、EC11 编码器、水泵定量/干转保护、低电报警与 Deep Sleep 休眠唤醒。

---

## 1. Wokwi 仿真接线与硬件引脚严格对照表

`diagram.json` 与 `include/pins.h` 逐针 100% 一致，未触碰任何启动敏感脚（`GPIO2 / GPIO8 / GPIO9` 全部悬空）：

| Wokwi 元件 | 元件 ID | Wokwi 引脚 | ESP32-C3 引脚 (`board-esp32-c3-devkitm-1`) | 对应 `pins.h` 契约 |
| :--- | :--- | :--- | :---: | :--- |
| 0.96 寸 SSD1306 OLED (`board-ssd1306`, `0x3C`) | `oled1` | `SDA` / `SCL` | `esp:4` / `esp:10` | `PIN_OLED_SDA=4`, `PIN_OLED_SCL=10` |
| EC11 编码器 (`wokwi-ky-040`) | `ec1` | `SW` / `CLK` / `DT` | `esp:5` / `esp:6` / `esp:7` | `PIN_EC_SW=5`, `PIN_EC_A=6`, `PIN_EC_B=7` |
| 蓝色水泵指示灯 (`wokwi-led` + 220Ω) | `led_pump` | `A` (经 `r_pump`) | `esp:3` | `PIN_PUMP_CTRL=3` (高电平抽水) |
| 暖黄起夜呼吸灯 (`wokwi-led` + 220Ω) | `led_night` | `A` (经 `r_night`) | `esp:1` | `PIN_NIGHT_LED=1` (10-bit Gamma PWM) |
| 无源蜂鸣器 (`wokwi-buzzer`) | `bz1` | `2` (+) / `1` (GND) | `esp:RX` (**即 GPIO20**) | `PIN_BUZZ_PWM=20` (~2.7 kHz PWM) |
| 电池分压电位器 (`wokwi-potentiometer`) | `bat_pot` | `SIG` | `esp:0` | `PIN_BAT_ADC=0` (1:1 分压模拟) |

> **关键说明**：
> 1. `board-esp32-c3-devkitm-1` 丝印上的 **`RX`** 引脚物理对应芯片 **`GPIO20`**；因本固件开启原生 USB-CDC 调试，`GPIO20` 专供无源蜂鸣器驱动，`diagram.json` 仅将未占用的 `esp:TX (GPIO21)` 接入串口监视器，零冲突。
> 2. 真实硬件中 18650 电池（`3.0V ~ 4.2V`）经 100kΩ/100kΩ 1:1 分压进入 `GPIO0`（`1.50V ~ 2.10V`）。Wokwi 电位器接在 `0 ~ 3.3V` 之间，拖动刻度与模拟电池电压对照如下：
>    - **64%** (`2.10V`) ≈ **4.20V (100% 满电)**
>    - **56%** (`1.85V`) ≈ **3.70V (标称电量)**
>    - **50%** (`1.65V`) ≈ **3.30V (待机低电锁止阈值)**
>    - **45%** (`1.50V`) ≈ **3.00V (抽水带载严重欠压急停)**
> 3. 注：Wokwi 中 `wokwi-ky-040` 每点击一次旋转发出 4 次正交边沿（即每点击 1 下相当于 2 格），若希望在 Wokwi 网页版中「点 1 下正好步进 1 格」，可临时把 `EC11_STEPS_PER_DETENT` 改为 `4`（实体机 30 定位 15 脉冲编码器保持默认 `2`）。

---

## 2. 两种运行 Wokwi 交互式仿真的方式

### 方式 A：VS Code + PlatformIO + Wokwi 插件（推荐，免复制代码）
1. 在 VS Code 中安装 **PlatformIO IDE** 与 **Wokwi Simulator** 插件（首次使用按提示免费获取 Wokwi 个人 License）。
2. 打开 `SmartWaterPump_V2.2_Firmware` 目录，点击底部 **Build（✓）** 编译生成 `.pio/build/esp32c3_supermini/firmware.bin` 与 `.elf`。
3. 按 `F1` 输入并运行 **`Wokwi: Start Simulator`**，即可自动加载根目录的 `wokwi.toml` 与 `diagram.json` 开始完整交互仿真！

### 方式 B：Wokwi 网页版在线零安装仿真（一键合并单文件）
1. 双击运行 **`tools\export_wokwi_single_ino.bat`**，脚本会在 `wokwi_web\` 下生成可直接粘贴的三件套：
   - `wokwi_web\wokwi_sketch.ino`（全模块按依赖顺序自动内联的单文件源码）
   - `wokwi_web\diagram.json`
   - `wokwi_web\libraries.txt`
2. 打开 [https://wokwi.com/projects/new/esp32-c3-devkitm-1](https://wokwi.com/projects/new/esp32-c3-devkitm-1) 新建 ESP32-C3 Arduino 仿真工程。
3. 依次操作：
   - 将 `wokwi_sketch.ino` 全部内容粘贴覆盖网页中的 `sketch.ino`；
   - 切换到 `diagram.json` 标签页，粘贴覆盖 `diagram.json`；
   - 在 `Library Manager` 标签页点击 `+` 添加 **`U8g2`** 库；
   - 点击绿色 **▶ Start the simulation** 按钮即可实时体验！

---

## 3. 6 大标准交互验收用例（操作步骤与预期结果）

| 用例编号 | 验收场景 | Wokwi 仿真操作步骤 | 预期现象（通过标准） |
| :---: | :--- | :--- | :--- |
| **TC-01** | **上电零误喷与默认主界面** | 确认 `bat_pot` 在 ~58%（约 3.8V），点击开始仿真 | 蓝色 `led_pump` 全程熄灭（上电零毛刺）；暖黄 `led_night` 平滑缓亮；蜂鸣器短促滴一声；OLED 显示 `READY`、大号 `250 ml`、`DAY:0ml`、电池百分比与电压 |
| **TC-02** | **旋钮慢旋/快旋步进调节** | 慢速点击 `ec1` 顺/逆时针；再快速连续点击旋转 | 慢旋步进 ±10 ml（快旋自动按 ±50 ml 对齐加速），范围严格限制在 `50 ~ 1500 ml`，每次转动蜂鸣器发出清脆极短 `TICK` 音 |
| **TC-03** | **短按定量抽水、动态进度条与零延迟急停** | 短按 `ec1` 旋钮启动抽水；观察进度条与时间；再测一次中途短按急停 | 启动发出上扬双音，`led_pump` 点亮，`led_night` 升至高亮照明，OLED 展示 `PUMP>>>` 动画、实时已抽水量、动态斜纹进度条与 `ETA`；完成后自动停泵并响完成双音、`DAY:` 累加；中途短按立即停泵零延迟并按实际出水量入账 |
| **TC-04** | **双击切夜灯、长按二级菜单与 10s 流量校准** | 待机双击 `ec1`；随后长按 `ec1` (>0.75s) 进入菜单，选中 `Flow Cal` 短按执行 10s 校准并调实测水量保存 | 双击立刻缓灭/缓亮 `led_night` 并同步顶部太阳图标；长按弹出 7 项滚动菜单（反白高亮）；执行 `Flow Cal` 后 `led_pump` 精确亮 10.0s，随后旋转输入实测 ml 数实时预览新 `ml/s` 并保存 |
| **TC-05** | **低电报警、禁启动与带载急停保护** | ① 待机拖动 `bat_pot` 至 48% (<3.30V) 后短按抽水；② 调回 58% 启动抽水，抽水中拖低至 44% (<3.15V) 保持 ≥1.5s | ① 顶栏闪烁 `LOW!` 与 `!` 电池图标，按抽水拒绝启动并响三连鸣弹窗 `LOW BATTERY`；② 带载持续欠压 ≥1.5s 强制熄灭 `led_pump` 停泵报警（瞬时低于 3.15V <1.5s 则不误停） |
| **TC-06** | **30 秒自动休眠与 `EC_SW` 唤醒吞键防误喷** | 待机状态下静置 30 秒不做操作；待熄屏休眠后按压 `ec1` 旋钮（按住约 0.2s 后松开） | 30s 到点后 OLED 短显 `SLEEPING...`、`led_night` 平滑缓灭、屏幕完全熄灭进入真 Deep Sleep；按 `EC_SW (GPIO5)` 瞬间唤醒亮屏且**吞掉本次唤醒按键，`led_pump` 保持熄灭不误喷水**，松手后再次短按才正常抽水 |

---

## 4. 一键运行本机自动化业务逻辑仿真测试

无需安装 PlatformIO 或 Wokwi，直接在 Windows 上双击或终端运行：

```cmd
tests\run_logic_sim.bat
```

测试脚本将直接从 `include/pins.h`、`include/config.h`、`src/encoder.cpp`、`src/battery.cpp`、`src/audio_led.cpp` 等真实源码提取查找表与配置参数，通过内嵌 C# 仿真引擎闭环跑完 **8 大测试套件** 并将完整定量断言报告输出至 **`tests/logic_sim_report.md`**。
