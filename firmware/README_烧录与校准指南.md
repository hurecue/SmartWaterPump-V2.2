# SmartWaterPump V2.2 生产级固件 — 烧录与校准指南

本固件专为 **智能抽水器极客屏显版 V2.1 / V2.2** 硬件打造，主控采用 **ESP32-C3 SuperMini**（原生 USB-CDC，无外部串口芯片），原生兼容 **ESP32 Arduino Core 2.x 与 3.x**。

---

## 1. 硬件引脚契约（严格锁定 V2.1 / V2.2 原理图）

| 功能网络 | ESP32-C3 引脚 | 方向 / 电平 | 硬件说明 |
| :--- | :---: | :--- | :--- |
| `BAT_ADC` | **GPIO0** | 模拟输入 (ADC1) | 100kΩ / 100kΩ + 100nF (1:1 分压) 采样 `VBAT_SW` |
| `NIGHT_LED` | **GPIO1** | LEDC PWM (高有效) | 经 `Q2` 驱动暖白起夜灯，256 级 10-bit Gamma 缓亮缓灭 |
| `PUMP_CTRL` | **GPIO3** | 数字输出 (高有效) | 经 100Ω + 10kΩ 下拉驱动 `AO3400` N-MOS 控 5V 水泵（上电首行硬拉低） |
| `OLED_SDA` | **GPIO4** | I2C 数据 | 0.96 寸 SSD1306 128×64 OLED（地址 `0x3C`，4.7kΩ 上拉） |
| `EC_SW` | **GPIO5** | 输入上拉 (低有效) | EC11 按键（外部 RC 防抖）+ **Deep Sleep 低电平唤醒脚** |
| `EC_A` | **GPIO6** | 中断输入上拉 | EC11 编码器 A 相（30 定位 15 脉冲，外部 RC 防抖） |
| `EC_B` | **GPIO7** | 中断输入上拉 | EC11 编码器 B 相（30 定位 15 脉冲，外部 RC 防抖） |
| `OLED_SCL` | **GPIO10** | I2C 时钟 | 0.96 寸 SSD1306 128×64 OLED I2C SCL |
| `BUZZ_PWM` | **GPIO20** | LEDC PWM (高有效) | 经 `Q3` 驱动贴片无源蜂鸣器 `MLT-8540H`（谐振 ~2.7 kHz） |
| 保留脚 (NC) | **GPIO2 / GPIO8 / GPIO9** | 严禁使用 | ESP32-C3 Boot Strapping 敏感引脚，硬件全部悬空 |

> **安全机制一览**：上电 `setup()` 第一行强制拉低 `GPIO3` 严防误喷水；单次抽水超过 **60 秒** 干转超时强制断电；空载 `< 3.30V` 锁止抽水、带载 `< 3.15V` 持续 1.5 秒紧急停泵报警；30 秒无操作自动熄灯关屏并进入 ESP32-C3 真 Deep Sleep（仅消耗微安级电流，按下旋钮秒醒且吞掉本次唤醒按键防误出水）。

---

## 2. 烧录步骤

### 方式一：PlatformIO（推荐，一键拉取依赖）

1. 安装 **VS Code** 与 **PlatformIO IDE** 插件。
2. 在 VS Code 中选择 `File -> Open Folder`，直接打开本目录 `SmartWaterPump_V2.2_Firmware`。
3. 使用 Type-C 数据线连接 `ESP32-C3 SuperMini`（注意：需使用支持数据传输的线缆，而非纯充电线）。
4. 点击底部状态栏 **Upload（→ 箭头）** 或在终端执行：
   ```bash
   # 默认使用稳定版 Arduino Core 2.x (espressif32@^6.9.0)
   pio run -t upload

   # 如需使用 Arduino Core 3.x 构建：
   pio run -e esp32c3_supermini_core3 -t upload
   ```
5. 查看串口调试日志（波特率 `115200`）：
   ```bash
   pio device monitor
   ```

> **提示**：`platformio.ini` 已自动配置 `-DARDUINO_USB_MODE=1`、`-DARDUINO_USB_CDC_ON_BOOT=1` 以及依赖库 `olikraus/U8g2@^2.35.30`，无需手动安装任何库。

---

### 方式二：Arduino IDE（2.x）

1. 在 Arduino IDE 的 **开发板管理器（Boards Manager）** 中安装 **esp32 by Espressif Systems**（2.0.14+ 或 3.0.x 均可，本固件已做全版本兼容条件编译）。
2. 在 **库管理器（Library Manager）** 中搜索并安装 **`U8g2`**（作者 olikraus）。
3. 双击运行本目录下的 **`tools\export_arduino_sketch.bat`**（或在终端执行），一键生成平铺的 Arduino IDE 工程（避免手工拷贝遗漏文件）：
   ```cmd
   tools\export_arduino_sketch.bat
   ```
   然后用 Arduino IDE 打开生成的 `arduino_sketch\SmartWaterPump_V2_2\SmartWaterPump_V2_2.ino`。
4. 在顶部菜单 `工具 (Tools)` 中严格确认以下参数：
   - **开发板 (Board)**：`ESP32C3 Dev Module`
   - **USB CDC On Boot**：**`Enabled`**（必须开启，否则无法输出串口日志！）
   - **Flash Mode**：`DIO`（SuperMini 通用最稳妥模式）
   - **Flash Size**：`4MB (32Mb)`
   - **Partition Scheme**：`Default 4MB with spiffs`
   - **端口 (Port)**：选择新出现的 ESP32-C3 COM 口
5. 点击 **上传（Upload）** 即可完成烧录。

> **首次烧录 / 休眠态无法识别端口？**
> 按住 ESP32-C3 SuperMini 板载 **`BOOT`** 键不放 → 短按一次 **`RST`** 键（或直接按住 `BOOT` 插上 USB 线）→ 松开 `BOOT` 键，芯片即强制进入 USB 下载模式，重新选择端口点击烧录即可；烧录完成后按一次 `RST` 运行。

---

## 3. 旋钮交互手势速查

| 当前界面 | 顺/逆时针旋转 | 短按旋钮 | 双击旋钮 | 长按旋钮 (> 0.75s) |
| :--- | :--- | :--- | :--- | :--- |
| **待机主界面** | 调节目标水量（慢旋 ±10ml / 快旋 ±50ml） | **开始定量抽水** | 快捷开/关 **起夜暖白灯** | 进入 **二级设置菜单** |
| **抽水中** | 忽略 | **零延迟立即急停** | — | 立即急停 |
| **二级设置菜单** | 上下滚动选项 | 切换开关 / 进入子项 | — | **保存并退回主界面** |
| **流量校准输入** | 调节 10s 实测水量（慢 ±1ml / 快 ±10ml） | **计算并保存新流速** | — | 放弃返回菜单 |
| **Deep Sleep 休眠** | 不唤醒（省电） | **按一下立刻唤醒亮屏**（自动防误喷水） | — | — |

---

## 4. 首次实测流量校准流程（强烈建议装机后执行一次）

不同批次的 5V 370 隔膜水泵、硅胶管长度与吸程扬程都会影响实际出水量（出厂默认 `22.0 ml/s`）。完成以下 3 步即可将定量误差控制在 **±3% 以内**：

1. **排空空气**：先在主界面短按抽水 2~3 秒，确保进出水管路完全充满水，倒掉水杯中的水。
2. **进入 10 秒校准模式**：
   - 待机状态下 **长按旋钮** 进入二级菜单；
   - 旋转选中 **`Flow Cal`**，短按进入校准准备界面；
   - 将带刻度的量杯（或放在电子秤上归零的杯子，1g ≈ 1ml）放在出水嘴正下方；
   - **短按旋钮**，水泵将精确运行 **10.0 秒** 后自动停止并提示完成双音。
3. **输入实测水量并保存**：
   - 屏幕自动跳转到 `SET ML` 界面；
   - 读取量杯刻度（例如实测接水 `235 ml`），旋转旋钮调至 `235`（屏幕实时预览 `Flow => 23.5 ml/s`）；
   - **短按旋钮**，固件自动将新流速系数写入 NVS Flash 并提示 `CALIB SAVED`！

> **提示**：NVS 具备写磨损保护，平时旋转调节水量不会频繁擦写 Flash，仅在停泵、菜单保存或进入休眠前统一落盘。

---

## 5. 常见问题与排错

1. **OLED 屏幕不亮或花屏**
   - 检查硬件供电 `3.3V`、`GND` 是否接牢，以及 `OLED_SDA = GPIO4`、`OLED_SCL = GPIO10` 顺序是否反接。
   - 若部分 OLED 模块地址为 `0x3D` 而非 `0x3C`，修改 `include/config.h` 中的 `OLED_I2C_ADDR`。
   - 若屏幕显示上下颠倒，将 `include/config.h` 中的 `OLED_ROTATION` 改为 `U8G2_R2` 重新编译即可。
2. **旋钮旋转方向相反，或转一格跳两档**
   - 方向相反：将 `include/config.h` 中的 `EC11_INVERT_DIR` 改为 `true`。
   - 若更换了 20 定位 20 脉冲编码器导致一格跳两档：将 `EC11_STEPS_PER_DETENT` 从 `2` 改为 `4`。
3. **电池电压读数与万用表有 0.05V 左右偏差**
   - 100kΩ 分压电阻本身存在 ±1% 公差，可在二级菜单 `Battery` 查看当前读数，并按 `新系数 = 万用表实测电压 / 屏幕显示电压` 修改 `include/config.h` 中的 `BAT_CAL_DEFAULT` 后重烧。
4. **刚满电但一按抽水就报 `LOW BATTERY`**
   - 检查 18650 电池是否老化导致大电流内阻过大，或检查供电导线 / 电池盒弹片接触电阻是否过大，造成水泵启动瞬间 `VBAT_SW` 被拉低至 `3.15V` 以下超过 1.5 秒。
5. **休眠后无法唤醒**
   - 确认唤醒只能按压 EC11 旋钮按键（`GPIO5 / EC_SW` 拉低唤醒）；旋转编码器 A/B 相（`GPIO6/7`）不在 ESP32-C3 RTC 唤醒域内，属正常低功耗设计。
