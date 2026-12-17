#ifndef __TOUCH_CONTROL_H__
#define __TOUCH_CONTROL_H__

#include <Arduino.h>
#include "AppConfig.h"

enum TouchEvent {
    TOUCH_EVT_NONE = 0,
    TOUCH_EVT_SINGLE_TAP,
    TOUCH_EVT_LONG_PRESS,
    TOUCH_EVT_SUPER_LONG
};

// 触摸自动探测状态
static bool g_touch_detect_active = false;
static uint32_t g_touch_detect_start_ms = 0;
static int8_t g_detected_touch_pin = -1;
static bool g_detected_active_high = true;

static const uint8_t CANDIDATE_PINS[5] = { 4, 12, 15, 16, 5 };
static uint8_t g_baseline_levels[5] = { 0, 0, 0, 0, 0 };
static int g_baseline_a0 = 0;

// 按键手势状态机变量（取消双击等待窗口，松手立即响应单击，零延迟！）
static int8_t g_inited_touch_pin = -2;
static bool g_inited_pullup = false;
static bool g_raw_last = false;
static bool g_stable_pressed = false;
static uint32_t g_last_debounce_ms = 0;
static uint32_t g_press_start_ms = 0;
static bool g_long_fired = false;
static bool g_super_long_fired = false;
static uint32_t g_total_touch_count = 0;

// 应用新的触摸配置或重新开始自动识别时，复位手势状态机并强制下一次读取重新初始化引脚
inline void resetTouchGestureState() {
    g_inited_touch_pin = -2;
    g_raw_last = false;
    g_stable_pressed = false;
    g_last_debounce_ms = 0;
    g_press_start_ms = 0;
    g_long_fired = false;
    g_super_long_fired = false;
}

inline bool isSafeCandidatePin(uint8_t pin) {
    if (pin == g_cfg.bl_pin) return false;
    return (pin == 4 || pin == 12 || pin == 15 || pin == 16 || pin == 5);
}

inline void startTouchAutoDetect() {
    resetTouchGestureState();
    g_detected_touch_pin = -1;
    g_detected_active_high = true;
    g_touch_detect_active = true;
    g_touch_detect_start_ms = millis();

    for (int i = 0; i < 5; i++) {
        uint8_t p = CANDIDATE_PINS[i];
        if (!isSafeCandidatePin(p)) continue;
        if (p == 16 || p == 15) {
            pinMode(p, INPUT);
        } else {
            pinMode(p, g_cfg.touch_pullup ? INPUT_PULLUP : INPUT);
        }
        delay(2);
        g_baseline_levels[i] = (uint8_t)digitalRead(p);
    }
    g_baseline_a0 = analogRead(A0);
}

inline void pollTouchAutoDetect() {
    if (!g_touch_detect_active) return;
    if (millis() - g_touch_detect_start_ms > 20000) {
        g_touch_detect_active = false;
        g_inited_touch_pin = -2;
        return;
    }

    for (int i = 0; i < 5; i++) {
        uint8_t p = CANDIDATE_PINS[i];
        if (!isSafeCandidatePin(p)) continue;
        uint8_t lv = (uint8_t)digitalRead(p);
        if (lv != g_baseline_levels[i]) {
            delay(8);
            if ((uint8_t)digitalRead(p) == lv) {
                g_detected_touch_pin = (int8_t)p;
                g_detected_active_high = (lv == HIGH);
                g_touch_detect_active = false;
                g_inited_touch_pin = -2;
                return;
            }
        }
    }

    int a0 = analogRead(A0);
    if (abs(a0 - g_baseline_a0) > 380) {
        delay(8);
        int a0_2 = analogRead(A0);
        if (abs(a0_2 - g_baseline_a0) > 380) {
            g_detected_touch_pin = 17;
            g_detected_active_high = (a0_2 > 512);
            g_touch_detect_active = false;
            g_inited_touch_pin = -2;
            return;
        }
    }
}

inline bool readConfiguredTouchPressed() {
    if (g_cfg.touch_pin < 0) return false;
    if ((uint8_t)g_cfg.touch_pin == g_cfg.bl_pin) return false;

    if (g_cfg.touch_pin == 17) {
        int v = analogRead(A0);
        return g_cfg.touch_active_high ? (v > 600) : (v < 350);
    }

    uint8_t pin = (uint8_t)g_cfg.touch_pin;
    if (pin != 4 && pin != 12 && pin != 15 && pin != 16 && pin != 5) return false;

    if (g_inited_touch_pin != g_cfg.touch_pin || g_inited_pullup != g_cfg.touch_pullup) {
        if (pin == 16 || pin == 15) {
            pinMode(pin, INPUT);
        } else {
            pinMode(pin, g_cfg.touch_pullup ? INPUT_PULLUP : INPUT);
        }
        g_inited_touch_pin = g_cfg.touch_pin;
        g_inited_pullup = g_cfg.touch_pullup;
    }

    int lv = digitalRead(pin);
    return g_cfg.touch_active_high ? (lv == HIGH) : (lv == LOW);
}

inline TouchEvent pollTouchGesture() {
    if (g_touch_detect_active) {
        pollTouchAutoDetect();
        return TOUCH_EVT_NONE;
    }
    if (g_cfg.touch_pin < 0) return TOUCH_EVT_NONE;

    uint32_t now = millis();
    bool raw = readConfiguredTouchPressed();

    if (raw != g_raw_last) {
        g_raw_last = raw;
        g_last_debounce_ms = now;
    }

    if ((now - g_last_debounce_ms) >= 30) {
        if (raw != g_stable_pressed) {
            g_stable_pressed = raw;
            if (g_stable_pressed) {
                g_press_start_ms = now;
                g_long_fired = false;
                g_super_long_fired = false;
            } else {
                // 松开按键：若未触发过长按，立即触发单击（无需再等 270ms 双击窗口！）
                uint32_t held = now - g_press_start_ms;
                if (!g_long_fired && !g_super_long_fired && held >= 25 && held < 950) {
                    g_total_touch_count++;
                    return TOUCH_EVT_SINGLE_TAP;
                }
            }
        }
    }

    // 长按判定
    if (g_stable_pressed) {
        uint32_t held = now - g_press_start_ms;
        if (!g_long_fired && held >= 950) {
            g_long_fired = true;
            g_total_touch_count++;
            return TOUCH_EVT_LONG_PRESS;
        }
        if (!g_super_long_fired && held >= 6000) {
            g_super_long_fired = true;
            return TOUCH_EVT_SUPER_LONG;
        }
    }

    return TOUCH_EVT_NONE;
}

#endif /* __TOUCH_CONTROL_H__ */
