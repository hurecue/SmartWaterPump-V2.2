#pragma once

#include <Arduino.h>

/**
 * 持久化用户数据与系统配置结构体
 * 仅在停泵、菜单保存或休眠前写入 NVS Flash，实现写磨损保护。
 */
struct PumpSettings {
    uint16_t targetMl;         // 上次设定水量 (ml)
    uint32_t todayMl;          // 今日饮水总量 (ml)
    uint32_t totalMl;          // 历史累计饮水量 (ml)
    float    flowRateMlPerSec; // 水泵流量系数 (ml/s)
    bool     nightLedEnabled;  // 起夜暖白灯开关
    bool     muted;            // 静音模式开关
    float    batCalFactor;     // 电池 ADC 校准系数
};

class StorageManager {
public:
    StorageManager() = default;

    // 初始化 NVS 并加载已存配置（自动校验合法性并回退安全默认值）
    bool begin();

    // 获取当前内存中的配置（只读引用）
    const PumpSettings& get() const { return _current; }

    // 更新各项配置（仅标记脏数据，不立即擦写 Flash）
    void setTargetMl(uint16_t ml);
    void addDispensedWater(uint32_t ml);
    void resetTodayWater();
    void setFlowRate(float mlPerSec);
    void setNightLedEnabled(bool enabled);
    void setMuted(bool muted);
    void setBatCalFactor(float factor);

    // 恢复出厂设置（仅标记脏，需调用 saveIfDirty 落盘）
    void resetFactoryDefaults();

    // 写磨损保护落盘：仅对比上次落盘快照，逐字段按需写入实际变化项
    bool saveIfDirty();

    bool isDirty() const { return _dirty; }

private:
    static PumpSettings makeDefaults();
    static void sanitize(PumpSettings& cfg);

    PumpSettings _current{};
    PumpSettings _persisted{};
    bool         _initialized = false;
    bool         _dirty       = false;
};
