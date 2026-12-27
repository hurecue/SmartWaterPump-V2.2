# 智能抽水器「极客屏显版 V2.2」（Smart Water Pump V2.2）

一套面向 **家用 17L 桶装水（实测桶口外径 60 mm / 中心伸管孔内径 20 mm）** 的全栈开源软硬件一体化设计：包含 **嘉立创 EDA 专业版双层 PCB 源工程与生产包**、**全 3D 打印 5 件套饮水机外壳（含食品级硅胶管穿心式出水臂）**、**ESP32-C3 SuperMini 生产级固件 + Wokwi 交互仿真**，以及 **真实 Ngspice-44.2 电路瞬态仿真验证**。

---

## 项目全景预览

| PCB V2.2 最终布线与丝印（0 DRC / 0 飞线） | V2.2 全 3D 打印 5 件套与真实装配剖面 |
| :---: | :---: |
| ![PCB V2.2](hardware/manufacturing/pcb_v22_final.png) | ![Enclosure V2.2](enclosure/previews/enclosure_v22_views.png) |

![Enclosure Cross Section](enclosure/previews/enclosure_v22_cross_section_2d.png)

---

## 目录结构（软硬件一体化）

```text
SmartWaterPump-V2.2/
├── hardware/
│   ├── lceda-project/       # 嘉立创 EDA 专业版源工程（.eprj3 / 原理图 / PCB）
│   └── manufacturing/       # 嘉立创一键打样/SMT 生产包（Gerber ZIP、BOM、贴片坐标、下单指南、网表审计 JSON）
├── enclosure/               # 全 3D 打印 5 件套（底壳、上盖、滚花旋钮、60/20mm 桶口底座、穿心出水弯管臂 + 工程图）
├── firmware/                # ESP32-C3 SuperMini PlatformIO/Arduino 固件 + Wokwi 仿真工程 + 39/39 自动化逻辑测试
└── simulation/              # 真实 Ngspice-44.2 电路仿真网表、求解日志与电源级核算报告
```

---

## 核心技术规格与验收指标

### 1. 硬件与 PCB（`hardware/`，✅ 独立验收通过）
- **核心架构**：`Type-C 6P 宽距母座 (C283540)` → `TP4056`（500 mA 充电）→ `18650 锂电池` → `Q4 (AO3401A 4A 高边 P-MOS) + 侧拨总开关 SW1` → `ME6211 (3.3V 超低静态 LDO)` + `MT3608 (5.10V 升压)` → `AO3400 + SS34` 驱动 5V 370 食品级隔膜泵。
- **主控与交互**：`ESP32-C3 SuperMini` + `0.96" I2C OLED` + `EC11 编码器（三路 RC 硬件消抖）` + 起夜暖白 LED + `MLT-8540H` 贴片无源蜂鸣器。
- **DRC 与制造指标**：原理图 **0 错误 0 警告**；PCB（`76.2 × 52.07 mm`，10×10 cm 免费打样券内）**0 违规、0 飞线**；6 条大电流功率主干 **30 mil**，15/15 颗功率换层过孔 **16/28 mil**；全套 Gerber（15 层文件）、BOM（59 颗全含立创 C 编号）与 SMT 坐标已导出。

### 2. 全 3D 打印 17L 桶装水外壳（`enclosure/`）
- **精准桶口适配**：`bucket_base_60x20mm.stl` 按实测 **外径 60 mm 大卡裙 + 内径 20 mm 定位插柱** 双重锁定防倾翻，并集成 **1.5 mm 补气微槽** 防止 17L 水桶抽真空憋扁。
- **食品安全穿心出水臂**：`spout_arm.stl` 内部贯穿 `Ø8.8 mm (R=24 mm)` 光滑圆弧通道，食品级硅胶管直接穿心通到出口剪齐——省掉外购不锈钢弯管的同时，保证**饮用水 100% 不接触 3D 打印树脂/耗材**。
- **工业级细节**：底壳 45° 自支撑牛腿（零内部平底悬空）、干湿分离 45° 挡水檐与 14 mm 加高立管、3× 应急排液孔、4× 硅胶脚垫凹槽、上盖 45° OLED 导光框与防串光遮光筒、24 齿防滑旋钮。详细打印与装配步骤见 [enclosure/README_打印与装配说明_V2.2.md](enclosure/README_打印与装配说明_V2.2.md)。

### 3. ESP32-C3 固件与 Wokwi 交互仿真（`firmware/`，✅ 独立验收通过）
- **引脚 1:1 锁定**：`GPIO0 (BAT_ADC)`、`GPIO1 (NIGHT_LED PWM)`、`GPIO3 (PUMP_CTRL 上电首行硬拉低)`、`GPIO4/10 (OLED SDA/SCL)`、`GPIO5 (EC_SW RTC 深度休眠唤醒)`、`GPIO6/7 (EC11 A/B 原子读 GPIO_IN_REG 防 NVS Flash Cache 崩溃)`、`GPIO20 (BUZZ_PWM 2.7 kHz)`，避开全部启动敏感脚 `GPIO2/8/9`。
- **完整功能**：50 ml 步进定量与连续模式、10 秒量杯流量校准、60 秒干转超时硬停、12 点 Li-ion 电量曲线 + 欠压保护、NVS 掉电记忆今日/累计饮水（防写磨损）、256 级 Gamma 呼吸夜灯、30 秒无操作自动真 Deep Sleep 与唤醒吞键防误喷。
- **仿真验证**：配套完整 Wokwi 仿真工程（`diagram.json` + `wokwi.toml` + 网页版单文件导出脚本），自动化状态机测试实跑 **39 / 39 全部 PASS**（见 [firmware/tests/logic_sim_report.md](firmware/tests/logic_sim_report.md)）。

### 4. 真实 Ngspice-44.2 电路仿真（`simulation/`）
- 全部 4 组关键电路均通过真实 `ngspice-44.2` 收敛验证：MT3608 稳态 `5.100 V`（效率 83.4%）、上电高阻水泵电流 `6.12 pA`（零误喷）、`SS34` 将关断尖峰从 `283.1 V` 钳位至 `5.58 V`、`C8 (470 µF)` 将启动压降从 `712 mV` 压至 `230 mV`、`SW1` 开关仅流过 `37~42 µA` 控制电流、EC11 RC 滤波与蜂鸣器续流全部实测通过。详见 [simulation/README_电路仿真验证摘要.md](simulation/README_电路仿真验证摘要.md)。
