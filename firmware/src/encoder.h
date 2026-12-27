#pragma once

#include <Arduino.h>

enum class ButtonEvent : uint8_t {
    NONE = 0,
    CLICK,          // 短按确认
    DOUBLE_CLICK,   // 双击快捷操作（如开关夜灯）
    LONG_PRESS      // 长按进入/退出菜单
};

struct EncoderUpdate {
    int16_t     detents = 0;                // 本周期旋转定位格数（正=顺时针，负=逆时针）
    bool        fastSpin = false;           // 是否触发快速旋转加速档
    ButtonEvent button   = ButtonEvent::NONE;
    bool        anyActivity = false;        // 是否有任何旋转或按键动作（用于刷新休眠计时）
};

class RotaryEncoder {
public:
    RotaryEncoder() = default;

    // 初始化 EC_A/EC_B 中断与 EC_SW 输入
    // ignoreInitialPress: 从 Deep Sleep 唤醒时传 true，吞掉本次唤醒按键直至松手，严防误喷水
    void begin(bool ignoreInitialPress = false);

    // 进入 Deep Sleep 前卸载中断
    void end();

    // 紧急单按直出模式（抽水进行中开启，按下即刻返回 CLICK 实现零延迟急停，不等双击窗口）
    void setImmediateClickMode(bool enabled);

    // 周期调用（在 loop() 中高速轮询）
    EncoderUpdate poll(uint32_t nowMs);

    // 查询按键当前物理电平是否处于按下状态（用于休眠前确认松手）
    bool isButtonPhysicallyPressed() const;

private:
    static void IRAM_ATTR isrAB();

    bool     _begun                 = false;
    bool     _immediateClickMode    = false;
    bool     _swallowUntilRelease   = false;

    // 旋转解码残余步数与加速检测
    int32_t  _stepRemainder         = 0;
    uint32_t _lastDetentMs          = 0;

    // 按键消抖与多击/长按状态机
    bool     _rawPressed            = false;
    bool     _stablePressed         = false;
    uint32_t _rawChangeMs           = 0;
    uint32_t _pressStartMs          = 0;
    bool     _longPressFired        = false;
    bool     _pendingSingleClick    = false;
    uint32_t _firstReleaseMs        = 0;
};
