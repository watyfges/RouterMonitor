#ifndef __APP_CONFIG_H__
#define __APP_CONFIG_H__

#include <Arduino.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <ESP8266WiFi.h>
#include <time.h>

#ifndef TFT_BL
#define TFT_BL PIN_D1
#endif

enum TouchActionType : uint8_t {
    TOUCH_ACT_NEXT_PAGE = 0,
    TOUCH_ACT_CYCLE_BRIGHT = 1,
    TOUCH_ACT_REFRESH_NOW = 2,
    TOUCH_ACT_TOGGLE_CAROUSEL = 3,
    TOUCH_ACT_NONE = 4,
    TOUCH_ACT_ENTER_AP = 5,
    TOUCH_ACT_REBOOT = 6
};

struct AppConfig {
    // Wi-Fi 与网络配置
    char wifi_ssid[64];
    char wifi_pass[64];
    bool use_static_ip;
    char static_ip[20];
    char static_gw[20];
    char static_mask[20];
    char static_dns[20];

    // NetData 软路由与代理转发配置
    char netdata_host[64];
    uint16_t netdata_port;
    char proxy_host[64];     // 可选局域网 HTTP 代理 (例如 192.168.1.101 用于访问 EasyTier/异地组网 IP)
    uint16_t proxy_port;     // 代理端口 (例如 7890, 0 表示直连)
    char net_chart[48];
    bool swap_up_down;
    bool speed_unit_bytes;
    char temp_chart[80];
    uint8_t temp_warn;
    uint8_t mem_mode;
    uint32_t total_ram_mb;
    uint16_t refresh_ms;

    // 屏幕背光与动态亮度配置
    uint8_t rotation;
    uint8_t bl_pin;          // 背光 GPIO 引脚 (默认 5 = D1; 可切换 4=D2, 12=D6, 16=D0, 15=D8)
    bool bl_invert;          // true: 低电平点亮(LOW=100%最亮); false: 高电平点亮(HIGH=100%最亮)
    bool auto_bright;
    uint8_t day_bright;      // 默认 100% 满功率最亮
    uint8_t night_bright;    // 默认 8%
    uint16_t wake_min;       // 06:00
    uint16_t weekday_dim_min;// 22:30
    uint16_t weekend_dim_min;// 23:30
    uint8_t late_nights_mask;// 默认周五晚+周六晚 = 96

    // 顶部电容触摸与交互配置
    int8_t touch_pin;          // -1: 未启用/待识别; >=0: GPIO 引脚号 (4, 12, 15, 16, 5, 或 17 代表 A0)
    bool touch_active_high;    // true: 触摸时高电平(TTP223默认); false: 触摸时低电平
    bool touch_pullup;         // 是否启用内部上拉 INPUT_PULLUP
    uint8_t tap_action;        // 单击动作: 0=切页, 1=切亮度, 2=刷新, 3=开关轮播, 4=无功能
    uint8_t hold_action;       // 长按1秒动作: 0=切页, 1=切亮度, 2=刷新, 3=开关轮播, 4=无功能
    uint8_t super_hold_action; // 超长按6秒动作: 4=无功能(默认防误触), 5=进入AP配网, 6=重启设备
    uint16_t carousel_sec;     // 自动轮播间隔秒数 (0 = 不轮播)

    // NTP 授时
    char ntp_server[64];
    int16_t tz_offset_min;
};

static AppConfig g_cfg;
static bool g_fs_mounted = false;
static bool g_ntp_configured = false;
static bool g_is_night_mode = false;
static uint8_t g_current_bright_pct = 255;
static int16_t g_manual_bright_override = -1; // -1: 跟随自动计划; 0..100: 手动锁定亮度
static uint32_t g_temp_wake_until_ms = 0;     // 息屏状态下轻触临时唤醒计时

// 自动清洗用户粘贴的完整 URL (如 http://10.246.239.183:19999/#after=-480...)
inline void sanitizeHostAndPort(String raw, uint16_t &io_port, char *out_host, size_t max_len) {
    raw.trim();
    if (raw.startsWith("http://")) raw.remove(0, 7);
    else if (raw.startsWith("https://")) raw.remove(0, 8);

    int slash = raw.indexOf('/');
    if (slash >= 0) raw = raw.substring(0, slash);
    int hash = raw.indexOf('#');
    if (hash >= 0) raw = raw.substring(0, hash);
    int qmark = raw.indexOf('?');
    if (qmark >= 0) raw = raw.substring(0, qmark);

    int colon = raw.indexOf(':');
    if (colon >= 0) {
        int p = raw.substring(colon + 1).toInt();
        if (p > 0 && p <= 65535) {
            io_port = (uint16_t)p;
        }
        raw = raw.substring(0, colon);
    }
    raw.trim();
    strlcpy(out_host, raw.c_str(), max_len);
}

inline void setDefaultConfig(AppConfig &c) {
    memset(&c, 0, sizeof(AppConfig));

    strlcpy(c.wifi_ssid, "", sizeof(c.wifi_ssid));
    strlcpy(c.wifi_pass, "", sizeof(c.wifi_pass));
    c.use_static_ip = false;
    strlcpy(c.static_ip, "", sizeof(c.static_ip));
    strlcpy(c.static_gw, "", sizeof(c.static_gw));
    strlcpy(c.static_mask, "255.255.255.0", sizeof(c.static_mask));
    strlcpy(c.static_dns, "223.5.5.5", sizeof(c.static_dns));

    strlcpy(c.netdata_host, "192.168.10.1", sizeof(c.netdata_host));
    c.netdata_port = 19999;
    strlcpy(c.proxy_host, "", sizeof(c.proxy_host));
    c.proxy_port = 7890;
    strlcpy(c.net_chart, "net.wan", sizeof(c.net_chart));
    c.swap_up_down = false;
    c.speed_unit_bytes = false;
    strlcpy(c.temp_chart, "sensors.cpu_thermal-virtual-0_temperature", sizeof(c.temp_chart));
    c.temp_warn = 75;
    c.mem_mode = 0;
    c.total_ram_mb = 1024;
    c.refresh_ms = 1000;

    c.rotation = 0;
    c.bl_pin = 5;            // PIN_D1 (GPIO5)
    c.bl_invert = true;      // 默认低电平满功率点亮
    c.auto_bright = true;
    c.day_bright = 100;      // 默认 100% 满亮度直驱，不再折损亮度
    c.night_bright = 8;
    c.wake_min = 6 * 60;
    c.weekday_dim_min = 22 * 60 + 30;
    c.weekend_dim_min = 23 * 60 + 30;
    c.late_nights_mask = (1 << 5) | (1 << 6);

    c.touch_pin = -1;        // 待用户在网页一键触摸识别或选择
    c.touch_active_high = true;
    c.touch_pullup = false;
    c.tap_action = TOUCH_ACT_NEXT_PAGE;        // 默认单击切页
    c.hold_action = TOUCH_ACT_CYCLE_BRIGHT;    // 默认长按1秒切亮度
    c.super_hold_action = TOUCH_ACT_NONE;      // 默认超长按无功能(防止干扰误触掉线)
    c.carousel_sec = 0;

    strlcpy(c.ntp_server, "ntp.aliyun.com", sizeof(c.ntp_server));
    c.tz_offset_min = 480;
}

inline String minutesToHHMM(uint16_t mins) {
    uint16_t h = (mins / 60) % 24;
    uint16_t m = mins % 60;
    char buf[8];
    snprintf(buf, sizeof(buf), "%02u:%02u", h, m);
    return String(buf);
}

inline uint16_t parseHHMMToMinutes(const String &s, uint16_t fallback) {
    int colon = s.indexOf(':');
    if (colon < 0) return fallback;
    int h = s.substring(0, colon).toInt();
    int m = s.substring(colon + 1).toInt();
    if (h < 0 || h > 23 || m < 0 || m > 59) return fallback;
    return (uint16_t)(h * 60 + m);
}

inline bool ensureFS() {
    if (!g_fs_mounted) {
        g_fs_mounted = LittleFS.begin();
        if (!g_fs_mounted) {
            LittleFS.format();
            g_fs_mounted = LittleFS.begin();
        }
    }
    return g_fs_mounted;
}

inline bool saveConfig() {
    if (!ensureFS()) return false;

    // 配置 JSON 放在堆上，避免和 HTTP 处理函数里的 JSON 文档叠加占用
    // ESP8266 只有 4KB 的 loop 栈，两个 1.5KB 的对象同时入栈会导致保存时栈溢出重启
    DynamicJsonDocument doc(2048);
    if (doc.capacity() == 0) return false; // 堆分配失败时不触碰现有配置文件
    doc["wifi_ssid"] = g_cfg.wifi_ssid;
    doc["wifi_pass"] = g_cfg.wifi_pass;
    doc["use_static_ip"] = g_cfg.use_static_ip;
    doc["static_ip"] = g_cfg.static_ip;
    doc["static_gw"] = g_cfg.static_gw;
    doc["static_mask"] = g_cfg.static_mask;
    doc["static_dns"] = g_cfg.static_dns;

    doc["netdata_host"] = g_cfg.netdata_host;
    doc["netdata_port"] = g_cfg.netdata_port;
    doc["proxy_host"] = g_cfg.proxy_host;
    doc["proxy_port"] = g_cfg.proxy_port;
    doc["net_chart"] = g_cfg.net_chart;
    doc["swap_up_down"] = g_cfg.swap_up_down;
    doc["speed_unit_bytes"] = g_cfg.speed_unit_bytes;
    doc["temp_chart"] = g_cfg.temp_chart;
    doc["temp_warn"] = g_cfg.temp_warn;
    doc["mem_mode"] = g_cfg.mem_mode;
    doc["total_ram_mb"] = g_cfg.total_ram_mb;
    doc["refresh_ms"] = g_cfg.refresh_ms;

    doc["rotation"] = g_cfg.rotation;
    doc["bl_pin"] = g_cfg.bl_pin;
    doc["bl_invert"] = g_cfg.bl_invert;
    doc["auto_bright"] = g_cfg.auto_bright;
    doc["day_bright"] = g_cfg.day_bright;
    doc["night_bright"] = g_cfg.night_bright;
    doc["wake_min"] = g_cfg.wake_min;
    doc["weekday_dim_min"] = g_cfg.weekday_dim_min;
    doc["weekend_dim_min"] = g_cfg.weekend_dim_min;
    doc["late_nights_mask"] = g_cfg.late_nights_mask;

    doc["touch_pin"] = g_cfg.touch_pin;
    doc["touch_active_high"] = g_cfg.touch_active_high;
    doc["touch_pullup"] = g_cfg.touch_pullup;
    doc["tap_action"] = g_cfg.tap_action;
    doc["hold_action"] = g_cfg.hold_action;
    doc["super_hold_action"] = g_cfg.super_hold_action;
    doc["carousel_sec"] = g_cfg.carousel_sec;

    doc["ntp_server"] = g_cfg.ntp_server;
    doc["tz_offset_min"] = g_cfg.tz_offset_min;

    if (doc.overflowed()) return false;
    File f = LittleFS.open("/config.json", "w");
    if (!f) return false;
    bool ok = (serializeJson(doc, f) > 0);
    f.close();
    return ok;
}

inline void loadConfig() {
    setDefaultConfig(g_cfg);

    if (ensureFS() && LittleFS.exists("/config.json")) {
        File f = LittleFS.open("/config.json", "r");
        if (f) {
            // 同样放堆上，避免占用本就紧张的 ESP8266 栈空间
            DynamicJsonDocument doc(2048);
            DeserializationError err = deserializeJson(doc, f);
            f.close();
            if (!err) {
                if (doc.containsKey("wifi_ssid")) strlcpy(g_cfg.wifi_ssid, doc["wifi_ssid"] | "", sizeof(g_cfg.wifi_ssid));
                if (doc.containsKey("wifi_pass")) strlcpy(g_cfg.wifi_pass, doc["wifi_pass"] | "", sizeof(g_cfg.wifi_pass));
                g_cfg.use_static_ip = doc["use_static_ip"] | false;
                if (doc.containsKey("static_ip")) strlcpy(g_cfg.static_ip, doc["static_ip"] | "", sizeof(g_cfg.static_ip));
                if (doc.containsKey("static_gw")) strlcpy(g_cfg.static_gw, doc["static_gw"] | "", sizeof(g_cfg.static_gw));
                if (doc.containsKey("static_mask")) strlcpy(g_cfg.static_mask, doc["static_mask"] | "255.255.255.0", sizeof(g_cfg.static_mask));
                if (doc.containsKey("static_dns")) strlcpy(g_cfg.static_dns, doc["static_dns"] | "223.5.5.5", sizeof(g_cfg.static_dns));

                g_cfg.netdata_port = doc["netdata_port"] | 19999;
                if (doc.containsKey("netdata_host")) {
                    sanitizeHostAndPort(doc["netdata_host"].as<String>(), g_cfg.netdata_port, g_cfg.netdata_host, sizeof(g_cfg.netdata_host));
                }
                g_cfg.proxy_port = doc["proxy_port"] | 7890;
                if (doc.containsKey("proxy_host")) {
                    sanitizeHostAndPort(doc["proxy_host"].as<String>(), g_cfg.proxy_port, g_cfg.proxy_host, sizeof(g_cfg.proxy_host));
                }

                if (doc.containsKey("net_chart")) strlcpy(g_cfg.net_chart, doc["net_chart"] | "net.wan", sizeof(g_cfg.net_chart));
                g_cfg.swap_up_down = doc["swap_up_down"] | false;
                g_cfg.speed_unit_bytes = doc["speed_unit_bytes"] | false;
                if (doc.containsKey("temp_chart")) strlcpy(g_cfg.temp_chart, doc["temp_chart"] | "sensors.cpu_thermal-virtual-0_temperature", sizeof(g_cfg.temp_chart));
                g_cfg.temp_warn = doc["temp_warn"] | 75;
                g_cfg.mem_mode = doc["mem_mode"] | 0;
                g_cfg.total_ram_mb = doc["total_ram_mb"] | 1024;
                g_cfg.refresh_ms = constrain((int)(doc["refresh_ms"] | 1000), 500, 10000);

                g_cfg.rotation = (doc["rotation"] | 0) % 4;
                g_cfg.bl_pin = doc.containsKey("bl_pin") ? (uint8_t)doc["bl_pin"].as<uint8_t>() : 5;
                g_cfg.bl_invert = doc.containsKey("bl_invert") ? doc["bl_invert"].as<bool>() : true;
                g_cfg.auto_bright = doc.containsKey("auto_bright") ? doc["auto_bright"].as<bool>() : true;
                g_cfg.day_bright = constrain((int)(doc["day_bright"] | 100), 0, 100);
                g_cfg.night_bright = constrain((int)(doc["night_bright"] | 8), 0, 100);
                g_cfg.wake_min = doc["wake_min"] | (6 * 60);
                g_cfg.weekday_dim_min = doc["weekday_dim_min"] | (22 * 60 + 30);
                g_cfg.weekend_dim_min = doc["weekend_dim_min"] | (23 * 60 + 30);
                g_cfg.late_nights_mask = doc.containsKey("late_nights_mask") ? doc["late_nights_mask"].as<uint8_t>() : ((1 << 5) | (1 << 6));

                g_cfg.touch_pin = doc.containsKey("touch_pin") ? doc["touch_pin"].as<int8_t>() : -1;
                g_cfg.touch_active_high = doc.containsKey("touch_active_high") ? doc["touch_active_high"].as<bool>() : true;
                g_cfg.touch_pullup = doc.containsKey("touch_pullup") ? doc["touch_pullup"].as<bool>() : false;
                g_cfg.tap_action = doc.containsKey("tap_action") ? doc["tap_action"].as<uint8_t>() : (uint8_t)TOUCH_ACT_NEXT_PAGE;
                g_cfg.hold_action = doc.containsKey("hold_action") ? doc["hold_action"].as<uint8_t>() : (uint8_t)TOUCH_ACT_CYCLE_BRIGHT;
                g_cfg.super_hold_action = doc.containsKey("super_hold_action") ? doc["super_hold_action"].as<uint8_t>() : (uint8_t)TOUCH_ACT_NONE;
                g_cfg.carousel_sec = doc["carousel_sec"] | 0;

                if (doc.containsKey("ntp_server")) strlcpy(g_cfg.ntp_server, doc["ntp_server"] | "ntp.aliyun.com", sizeof(g_cfg.ntp_server));
                g_cfg.tz_offset_min = doc["tz_offset_min"] | 480;
            }
        }
    }

    if (strlen(g_cfg.wifi_ssid) == 0 && WiFi.SSID().length() > 0) {
        strlcpy(g_cfg.wifi_ssid, WiFi.SSID().c_str(), sizeof(g_cfg.wifi_ssid));
        strlcpy(g_cfg.wifi_pass, WiFi.psk().c_str(), sizeof(g_cfg.wifi_pass));
    }
}

// 满功率线性背光驱动 (100% 时直接纯直流电平拉满三极管导通电流，无任何伽马折损或 PWM 开关损耗)
inline void applyBrightnessPercent(uint8_t pct) {
    if (pct > 100) pct = 100;
    g_current_bright_pct = pct;

    uint8_t pin = g_cfg.bl_pin;
    // 安全保护：绝不误操作屏幕 SPI 核心脚 (0, 2, 13, 14)
    if (pin != 5 && pin != 4 && pin != 12 && pin != 15 && pin != 16) {
        pin = 5;
    }

    analogWriteFreq(1000);
    analogWriteRange(1000);
    pinMode(pin, OUTPUT);

    if (pct >= 100) {
        // 100% 满亮度：纯直流硬拉到完全导通电平
        digitalWrite(pin, g_cfg.bl_invert ? LOW : HIGH);
        return;
    }
    if (pct == 0) {
        // 0% 息屏：纯直流彻底关断背光
        digitalWrite(pin, g_cfg.bl_invert ? HIGH : LOW);
        return;
    }

    // 1% ~ 99% 采用高保真线性映射（低段保留柔和微光，中高段保持高亮度）
    uint32_t duty = (uint32_t)pct * 10U; // 10 .. 990
    uint32_t pwm = g_cfg.bl_invert ? (1000U - duty) : duty;
    analogWrite(pin, pwm);
}

inline void setupTimeSync() {
    long tz_sec = (long)g_cfg.tz_offset_min * 60L;
    configTime(tz_sec, 0, g_cfg.ntp_server, "cn.pool.ntp.org", "ntp.tencent.com");
    g_ntp_configured = true;
}

inline bool isTimeSynced(struct tm &timeinfo) {
    time_t now = time(nullptr);
    if (now < 1672531200) return false;
    localtime_r(&now, &timeinfo);
    return true;
}

inline uint16_t getDimMinuteForNight(int night_wday) {
    if (night_wday < 0 || night_wday > 6) night_wday = 0;
    bool is_late = (g_cfg.late_nights_mask & (1 << night_wday)) != 0;
    return is_late ? g_cfg.weekend_dim_min : g_cfg.weekday_dim_min;
}

inline bool checkShouldDimNow(const struct tm &ti) {
    uint16_t now_min = (uint16_t)(ti.tm_hour * 60 + ti.tm_min);
    uint16_t wake = g_cfg.wake_min;
    int wday = ti.tm_wday;

    if (now_min < wake) {
        int prev_night = (wday + 6) % 7;
        uint16_t prev_dim = getDimMinuteForNight(prev_night);
        if (prev_dim >= wake) return true;
        return (now_min >= prev_dim);
    } else {
        uint16_t tonight_dim = getDimMinuteForNight(wday);
        if (tonight_dim >= wake) return (now_min >= tonight_dim);
        return false;
    }
}

inline void updateDynamicBrightness() {
    // 1. 息屏后轻触临时唤醒 30 秒
    if (g_temp_wake_until_ms != 0) {
        if ((int32_t)(millis() - g_temp_wake_until_ms) < 0) {
            uint8_t wake_b = max((uint8_t)35, g_cfg.day_bright);
            if (g_current_bright_pct != wake_b) applyBrightnessPercent(wake_b);
            return;
        }
        g_temp_wake_until_ms = 0;
    }

    // 2. 双击手动锁定亮度档位
    if (g_manual_bright_override >= 0) {
        uint8_t target = (uint8_t)constrain((int)g_manual_bright_override, 0, 100);
        if (g_current_bright_pct != target) applyBrightnessPercent(target);
        return;
    }

    // 3. 关闭自动亮度时保持白天亮度
    if (!g_cfg.auto_bright) {
        g_is_night_mode = false;
        if (g_current_bright_pct != g_cfg.day_bright) {
            applyBrightnessPercent(g_cfg.day_bright);
        }
        return;
    }

    // 4. 按星期与时段自动调节
    struct tm ti;
    if (!isTimeSynced(ti)) {
        g_is_night_mode = false;
        if (g_current_bright_pct != g_cfg.day_bright) {
            applyBrightnessPercent(g_cfg.day_bright);
        }
        return;
    }

    bool should_dim = checkShouldDimNow(ti);
    g_is_night_mode = should_dim;
    uint8_t target = should_dim ? g_cfg.night_bright : g_cfg.day_bright;
    if (g_current_bright_pct != target) {
        applyBrightnessPercent(target);
    }
}

#endif /* __APP_CONFIG_H__ */
