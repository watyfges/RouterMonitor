#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPUpdateServer.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <lvgl.h>
#include <TFT_eSPI.h>

#include "CustomFonts.h"
#include "AppConfig.h"
#include "NetData.h"
#include "TouchControl.h"
#include "WebPortal.h"

TFT_eSPI tft = TFT_eSPI();
static lv_disp_buf_t disp_buf;
static lv_color_t buf[LV_HOR_RES_MAX * 10];

// 顶层页面：连接加载页、AP 配网引导页、主多视图根容器
static lv_obj_t *login_page = NULL;
static lv_obj_t *login_hint_label = NULL;
static lv_obj_t *ap_page = NULL;
static lv_obj_t *monitor_root = NULL;

// 四个可切换功能子页面
static const uint8_t NUM_VIEWS = 4;
static lv_obj_t *view_pages[NUM_VIEWS] = { NULL, NULL, NULL, NULL };

// 顶部悬浮提示条 (Toast)
static lv_obj_t *toast_box = NULL;
static lv_obj_t *toast_label = NULL;
static uint32_t toast_hide_at_ms = 0;

// === 页面 0：综合监控仪表盘控件 ===
static lv_obj_t *up_speed_label = NULL;
static lv_obj_t *up_speed_unit_label = NULL;
static lv_obj_t *down_speed_label = NULL;
static lv_obj_t *down_speed_unit_label = NULL;
static lv_obj_t *cpu_bar = NULL;
static lv_obj_t *cpu_value_label = NULL;
static lv_obj_t *mem_bar = NULL;
static lv_obj_t *mem_value_label = NULL;
static lv_obj_t *temp_value_label = NULL;
static lv_obj_t *temperature_arc = NULL;
static lv_obj_t *ip_label = NULL;
static lv_obj_t *time_label = NULL;
static lv_obj_t *chart_p0 = NULL;
static lv_chart_series_t *ser_p0_down = NULL;
static lv_chart_series_t *ser_p0_up = NULL;

// === 页面 1：46px 大屏桌面数字时钟页控件 ===
static lv_obj_t *clk_hm_label = NULL;
static lv_obj_t *clk_sec_label = NULL;
static lv_obj_t *clk_date_label = NULL;
static lv_obj_t *clk_net_down_label = NULL;
static lv_obj_t *clk_net_up_label = NULL;
static lv_obj_t *clk_sys_label = NULL;

// === 页面 2：网速专注与峰值监控页控件 ===
static lv_obj_t *spd_down_big_label = NULL;
static lv_obj_t *spd_down_peak_label = NULL;
static lv_obj_t *spd_up_big_label = NULL;
static lv_obj_t *spd_up_peak_label = NULL;
static lv_obj_t *chart_p2 = NULL;
static lv_chart_series_t *ser_p2_down = NULL;
static lv_chart_series_t *ser_p2_up = NULL;

// === 页面 3：软路由与本机系统详情页控件 ===
static lv_obj_t *det_line_labels[6] = { NULL, NULL, NULL, NULL, NULL, NULL };

// 样式表
static lv_style_t style_font_12;
static lv_style_t style_font_16;
static lv_style_t style_font_22;
static lv_style_t style_font_24;
static lv_style_t style_font_48;
static lv_style_t style_icon_16;
static lv_style_t arc_indic_style;

static lv_task_t *clock_task = NULL;

static lv_coord_t upload_series[10] = {0};
static lv_coord_t download_series[10] = {0};
static lv_coord_t up_speed_max = 0;
static lv_coord_t down_speed_max = 0;

static uint32_t last_wifi_nudge_ms = 0;
static uint32_t last_carousel_ms = 0;
static bool status_alt_toggle = false;
static bool prev_wifi_connected = false;

static const char *WDAY_NAMES[7] = { "周日", "周一", "周二", "周三", "周四", "周五", "周六" };
static const char *VIEW_TITLES[4] = { "1/4 综合监控", "2/4 大屏时钟", "3/4 网速专注", "4/4 系统详情" };

void my_disp_flush(lv_disp_drv_t *disp, const lv_area_t *area, lv_color_t *color_p) {
    uint32_t w = (area->x2 - area->x1 + 1);
    uint32_t h = (area->y2 - area->y1 + 1);

    tft.startWrite();
    tft.setAddrWindow(area->x1, area->y1, w, h);
    tft.pushColors(&color_p->full, w * h, true);
    tft.endWrite();

    lv_disp_flush_ready(disp);
}

bool read_encoder(lv_indev_drv_t *indev, lv_indev_data_t *data) {
    (void)indev;
    data->enc_diff = 0;
    data->state = LV_INDEV_STATE_REL;
    return false;
}

void showActiveTopPage(lv_obj_t *active) {
    lv_obj_set_hidden(login_page, active != login_page);
    lv_obj_set_hidden(ap_page, active != ap_page);
    lv_obj_set_hidden(monitor_root, active != monitor_root);
    lv_task_handler();
}

void showScreenToast(const char *msg, uint16_t duration_ms = 1600) {
    if (!toast_box || !toast_label) return;
    lv_label_set_text(toast_label, msg);
    lv_obj_set_width(toast_box, lv_obj_get_width(toast_label) + 24);
    lv_obj_align(toast_box, NULL, LV_ALIGN_IN_TOP_MID, 0, 6);
    lv_obj_align(toast_label, toast_box, LV_ALIGN_CENTER, 0, 0);
    lv_obj_move_foreground(toast_box);
    lv_obj_set_hidden(toast_box, false);
    toast_hide_at_ms = millis() + duration_ms;
}

void switchMonitorView(uint8_t idx, bool with_toast = true) {
    g_current_page_idx = idx % NUM_VIEWS;
    for (uint8_t i = 0; i < NUM_VIEWS; i++) {
        if (view_pages[i]) {
            lv_obj_set_hidden(view_pages[i], i != g_current_page_idx);
        }
    }
    last_carousel_ms = millis();
    if (with_toast) {
        showScreenToast(VIEW_TITLES[g_current_page_idx]);
    }
}

void initStyles() {
    lv_style_init(&style_font_12);
    lv_style_set_text_font(&style_font_12, LV_STATE_DEFAULT, &rm_font_12);

    lv_style_init(&style_font_16);
    lv_style_set_text_font(&style_font_16, LV_STATE_DEFAULT, &rm_font_16);

    lv_style_init(&style_font_22);
    lv_style_set_text_font(&style_font_22, LV_STATE_DEFAULT, &rm_font_22);

    lv_style_init(&style_font_24);
    lv_style_set_text_font(&style_font_24, LV_STATE_DEFAULT, &rm_font_24);

    lv_style_init(&style_font_48);
    lv_style_set_text_font(&style_font_48, LV_STATE_DEFAULT, &rm_font_48);

    lv_style_init(&style_icon_16);
    lv_style_set_text_font(&style_icon_16, LV_STATE_DEFAULT, &rm_icon_16);
}

static lv_obj_t *createFullPageContainer(lv_obj_t *parent, uint32_t bg_hex) {
    lv_obj_t *c = lv_cont_create(parent, NULL);
    lv_obj_set_size(c, 240, 240);
    lv_obj_set_pos(c, 0, 0);
    lv_obj_set_style_local_bg_opa(c, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_OPA_100);
    lv_obj_set_style_local_bg_color(c, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(bg_hex));
    lv_obj_set_style_local_border_width(c, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 0);
    lv_obj_set_style_local_radius(c, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 0);
    return c;
}

void setupTopPages() {
    // 1. Wi-Fi 连接加载页
    login_page = createFullPageContainer(lv_scr_act(), 0x081418);
    lv_obj_t *preload = lv_spinner_create(login_page, NULL);
    lv_obj_set_size(preload, 86, 86);
    lv_obj_align(preload, NULL, LV_ALIGN_CENTER, 0, -18);
    lv_obj_set_style_local_line_color(preload, LV_SPINNER_PART_INDIC, LV_STATE_DEFAULT, lv_color_hex(0x38bdf8));
    lv_obj_set_style_local_line_color(preload, LV_SPINNER_PART_BG, LV_STATE_DEFAULT, lv_color_hex(0x1e293b));

    login_hint_label = lv_label_create(login_page, NULL);
    lv_obj_add_style(login_hint_label, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(login_hint_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_label_set_align(login_hint_label, LV_LABEL_ALIGN_CENTER);
    lv_label_set_text(login_hint_label, "正在连接 WiFi...");
    lv_obj_align(login_hint_label, NULL, LV_ALIGN_CENTER, 0, 56);

    // 2. AP 热点配网引导页
    ap_page = createFullPageContainer(lv_scr_act(), 0x0f172a);
    lv_obj_t *ap_card = lv_cont_create(ap_page, NULL);
    lv_obj_set_size(ap_card, 226, 226);
    lv_obj_align(ap_card, NULL, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_local_bg_color(ap_card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x1e293b));
    lv_obj_set_style_local_border_color(ap_card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x38bdf8));
    lv_obj_set_style_local_border_width(ap_card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 2);
    lv_obj_set_style_local_radius(ap_card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 12);

    lv_obj_t *ap_title = lv_label_create(ap_card, NULL);
    lv_obj_add_style(ap_title, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(ap_title, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x38bdf8));
    lv_label_set_text(ap_title, "AP 配网模式");
    lv_obj_align(ap_title, NULL, LV_ALIGN_IN_TOP_MID, 0, 14);

    lv_obj_t *step1 = lv_label_create(ap_card, NULL);
    lv_obj_add_style(step1, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(step1, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0xcbd5e1));
    lv_label_set_text(step1, "1. 手机连接热点:");
    lv_obj_align(step1, NULL, LV_ALIGN_IN_TOP_MID, 0, 48);

    lv_obj_t *ap_ssid = lv_label_create(ap_card, NULL);
    lv_obj_add_style(ap_ssid, LV_LABEL_PART_MAIN, &style_font_22);
    lv_obj_set_style_local_text_color(ap_ssid, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x50ff7d));
    lv_label_set_text(ap_ssid, "RouterMonitor");
    lv_obj_align(ap_ssid, NULL, LV_ALIGN_IN_TOP_MID, 0, 74);

    lv_obj_t *step2 = lv_label_create(ap_card, NULL);
    lv_obj_add_style(step2, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(step2, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0xcbd5e1));
    lv_label_set_text(step2, "2. 浏览器访问配置:");
    lv_obj_align(step2, NULL, LV_ALIGN_IN_TOP_MID, 0, 120);

    lv_obj_t *ap_ip = lv_label_create(ap_card, NULL);
    lv_obj_add_style(ap_ip, LV_LABEL_PART_MAIN, &style_font_22);
    lv_obj_set_style_local_text_color(ap_ip, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_label_set_text(ap_ip, "192.168.4.1");
    lv_obj_align(ap_ip, NULL, LV_ALIGN_IN_TOP_MID, 0, 148);

    lv_obj_t *ap_tip = lv_label_create(ap_card, NULL);
    lv_obj_add_style(ap_tip, LV_LABEL_PART_MAIN, &style_font_12);
    lv_obj_set_style_local_text_color(ap_tip, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x94a3b8));
    lv_label_set_text(ap_tip, "免密码热点 · 支持无线升级");
    lv_obj_align(ap_tip, NULL, LV_ALIGN_IN_BOTTOM_MID, 0, -12);

    // 3. 主多视图容器
    monitor_root = createFullPageContainer(lv_scr_act(), 0x0f172a);
    showActiveTopPage(login_page);
}

// 构建页面 0：高对比度经典综合监控页
void buildView0Dashboard() {
    lv_obj_t *p = createFullPageContainer(monitor_root, 0x5c6f94);
    view_pages[0] = p;

    ip_label = lv_label_create(p, NULL);
    lv_obj_add_style(ip_label, LV_LABEL_PART_MAIN, &style_font_12);
    lv_obj_set_style_local_text_color(ip_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_label_set_text(ip_label, "0.0.0.0");
    lv_obj_set_pos(ip_label, 8, 221);

    lv_color_t cont_color = lv_color_hex(0x081418);
    lv_obj_t *cont = lv_cont_create(p, NULL);
    lv_obj_set_size(cont, 230, 120);
    lv_obj_set_pos(cont, 5, 5);
    lv_obj_set_style_local_border_color(cont, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, cont_color);
    lv_obj_set_style_local_bg_color(cont, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, cont_color);

    lv_color_t unit_color = lv_color_hex(0xcbd5e1);

    lv_obj_t *down_icon = lv_label_create(p, NULL);
    lv_obj_add_style(down_icon, LV_LABEL_PART_MAIN, &style_icon_16);
    lv_label_set_text(down_icon, RM_SYMBOL_DOWNLOAD);
    lv_obj_set_style_local_text_color(down_icon, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0xff4d4f));
    lv_obj_set_pos(down_icon, 10, 17);

    down_speed_label = lv_label_create(p, NULL);
    lv_obj_add_style(down_speed_label, LV_LABEL_PART_MAIN, &style_font_22);
    lv_obj_set_style_local_text_color(down_speed_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_label_set_text(down_speed_label, "0.0");
    lv_obj_set_pos(down_speed_label, 29, 13);

    down_speed_unit_label = lv_label_create(p, NULL);
    lv_obj_add_style(down_speed_unit_label, LV_LABEL_PART_MAIN, &style_font_12);
    lv_obj_set_style_local_text_color(down_speed_unit_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, unit_color);
    lv_label_set_text(down_speed_unit_label, "Kbps");
    lv_obj_set_pos(down_speed_unit_label, 88, 20);

    lv_obj_t *up_icon = lv_label_create(p, NULL);
    lv_obj_add_style(up_icon, LV_LABEL_PART_MAIN, &style_icon_16);
    lv_label_set_text(up_icon, RM_SYMBOL_UPLOAD);
    lv_obj_set_style_local_text_color(up_icon, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x4ade80));
    lv_obj_set_pos(up_icon, 122, 17);

    up_speed_label = lv_label_create(p, NULL);
    lv_obj_add_style(up_speed_label, LV_LABEL_PART_MAIN, &style_font_22);
    lv_obj_set_style_local_text_color(up_speed_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_label_set_text(up_speed_label, "0.0");
    lv_obj_set_pos(up_speed_label, 141, 13);

    up_speed_unit_label = lv_label_create(p, NULL);
    lv_obj_add_style(up_speed_unit_label, LV_LABEL_PART_MAIN, &style_font_12);
    lv_obj_set_style_local_text_color(up_speed_unit_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, unit_color);
    lv_label_set_text(up_speed_unit_label, "Kbps");
    lv_obj_set_pos(up_speed_unit_label, 200, 20);

    chart_p0 = lv_chart_create(p, NULL);
    lv_obj_set_size(chart_p0, 220, 70);
    lv_obj_align(chart_p0, NULL, LV_ALIGN_CENTER, 0, -38);
    lv_chart_set_type(chart_p0, LV_CHART_TYPE_LINE);
    lv_chart_set_range(chart_p0, 0, 1024);
    lv_chart_set_point_count(chart_p0, 10);
    lv_chart_set_update_mode(chart_p0, LV_CHART_UPDATE_MODE_SHIFT);
    lv_obj_set_style_local_bg_opa(chart_p0, LV_CHART_PART_SERIES, LV_STATE_DEFAULT, LV_OPA_50);
    lv_obj_set_style_local_bg_grad_dir(chart_p0, LV_CHART_PART_SERIES, LV_STATE_DEFAULT, LV_GRAD_DIR_VER);
    lv_obj_set_style_local_bg_main_stop(chart_p0, LV_CHART_PART_SERIES, LV_STATE_DEFAULT, 255);
    lv_obj_set_style_local_bg_grad_stop(chart_p0, LV_CHART_PART_SERIES, LV_STATE_DEFAULT, 0);

    ser_p0_down = lv_chart_add_series(chart_p0, lv_color_hex(0xff4d4f));
    ser_p0_up = lv_chart_add_series(chart_p0, lv_color_hex(0x4ade80));
    lv_chart_set_points(chart_p0, ser_p0_down, download_series);
    lv_chart_set_points(chart_p0, ser_p0_up, upload_series);
    lv_chart_refresh(chart_p0);

    lv_obj_t *cpu_title = lv_label_create(p, NULL);
    lv_obj_add_style(cpu_title, LV_LABEL_PART_MAIN, &style_font_16);
    lv_label_set_text(cpu_title, "CPU");
    lv_obj_set_style_local_text_color(cpu_title, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_obj_set_pos(cpu_title, 6, 139);

    cpu_value_label = lv_label_create(p, NULL);
    lv_obj_add_style(cpu_value_label, LV_LABEL_PART_MAIN, &style_font_22);
    lv_label_set_text(cpu_value_label, "0.0%");
    lv_obj_set_style_local_text_color(cpu_value_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);

    lv_color_t bar_indic_color = lv_color_hex(0x38bdf8);
    lv_color_t bar_bg_color = lv_color_hex(0x162936);

    cpu_bar = lv_bar_create(p, NULL);
    lv_obj_set_size(cpu_bar, 130, 10);
    lv_obj_set_pos(cpu_bar, 5, 160);
    lv_obj_set_style_local_bg_color(cpu_bar, LV_BAR_PART_BG, LV_STATE_DEFAULT, bar_bg_color);
    lv_obj_set_style_local_bg_color(cpu_bar, LV_BAR_PART_INDIC, LV_STATE_DEFAULT, bar_indic_color);
    lv_obj_set_style_local_border_width(cpu_bar, LV_BAR_PART_BG, LV_STATE_DEFAULT, 2);
    lv_obj_set_style_local_border_width(cpu_bar, LV_BAR_PART_INDIC, LV_STATE_DEFAULT, 2);
    lv_obj_set_style_local_border_color(cpu_bar, LV_BAR_PART_BG, LV_STATE_DEFAULT, cont_color);
    lv_obj_set_style_local_border_color(cpu_bar, LV_BAR_PART_INDIC, LV_STATE_DEFAULT, cont_color);
    lv_obj_set_style_local_border_side(cpu_bar, LV_BAR_PART_INDIC, LV_STATE_DEFAULT, LV_BORDER_SIDE_LEFT | LV_BORDER_SIDE_TOP | LV_BORDER_SIDE_BOTTOM);
    lv_obj_set_style_local_radius(cpu_bar, LV_BAR_PART_BG, LV_STATE_DEFAULT, 2);
    // CPU 百分比右对齐到进度条右端；数值宽度变化时自动保持右边缘不动
    lv_obj_align(cpu_value_label, cpu_bar, LV_ALIGN_OUT_TOP_RIGHT, 0, 0);
    lv_obj_set_auto_realign(cpu_value_label, true);

    lv_obj_t *mem_title = lv_label_create(p, NULL);
    lv_obj_add_style(mem_title, LV_LABEL_PART_MAIN, &style_font_16);
    lv_label_set_text(mem_title, "Memory");
    lv_obj_set_style_local_text_color(mem_title, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_obj_set_pos(mem_title, 6, 179);

    mem_value_label = lv_label_create(p, NULL);
    lv_obj_add_style(mem_value_label, LV_LABEL_PART_MAIN, &style_font_22);
    lv_label_set_text(mem_value_label, "0%");
    lv_obj_set_style_local_text_color(mem_value_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);

    mem_bar = lv_bar_create(p, NULL);
    lv_obj_set_size(mem_bar, 130, 10);
    lv_obj_set_pos(mem_bar, 5, 200);
    lv_obj_set_style_local_bg_color(mem_bar, LV_BAR_PART_BG, LV_STATE_DEFAULT, bar_bg_color);
    lv_obj_set_style_local_bg_color(mem_bar, LV_BAR_PART_INDIC, LV_STATE_DEFAULT, bar_indic_color);
    lv_obj_set_style_local_border_width(mem_bar, LV_BAR_PART_BG, LV_STATE_DEFAULT, 2);
    lv_obj_set_style_local_border_color(mem_bar, LV_BAR_PART_BG, LV_STATE_DEFAULT, cont_color);
    lv_obj_set_style_local_border_width(mem_bar, LV_BAR_PART_INDIC, LV_STATE_DEFAULT, 2);
    lv_obj_set_style_local_border_color(mem_bar, LV_BAR_PART_INDIC, LV_STATE_DEFAULT, cont_color);
    lv_obj_set_style_local_border_side(mem_bar, LV_BAR_PART_INDIC, LV_STATE_DEFAULT, LV_BORDER_SIDE_LEFT | LV_BORDER_SIDE_TOP | LV_BORDER_SIDE_BOTTOM);
    lv_obj_set_style_local_radius(mem_bar, LV_BAR_PART_BG, LV_STATE_DEFAULT, 2);
    // 内存百分比与 CPU 百分比共用同一条右侧基准线
    lv_obj_align(mem_value_label, mem_bar, LV_ALIGN_OUT_TOP_RIGHT, 0, 0);
    lv_obj_set_auto_realign(mem_value_label, true);

    static lv_style_t arc_style;
    lv_style_init(&arc_style);
    lv_style_set_bg_opa(&arc_style, LV_STATE_DEFAULT, LV_OPA_TRANSP);
    lv_style_set_border_opa(&arc_style, LV_STATE_DEFAULT, LV_OPA_TRANSP);
    lv_style_set_line_width(&arc_style, LV_STATE_DEFAULT, 100);
    lv_style_set_line_color(&arc_style, LV_STATE_DEFAULT, cont_color);
    lv_style_set_line_rounded(&arc_style, LV_STATE_DEFAULT, false);

    lv_style_init(&arc_indic_style);
    lv_style_set_line_width(&arc_indic_style, LV_STATE_DEFAULT, 5);
    lv_style_set_pad_left(&arc_indic_style, LV_STATE_DEFAULT, 5);
    lv_style_set_line_color(&arc_indic_style, LV_STATE_DEFAULT, lv_color_hex(0x50ff7d));

    temperature_arc = lv_arc_create(p, NULL);
    lv_arc_set_bg_angles(temperature_arc, 0, 360);
    lv_arc_set_start_angle(temperature_arc, 120);
    lv_arc_set_end_angle(temperature_arc, 120);
    lv_obj_set_size(temperature_arc, 125, 125);
    lv_obj_set_pos(temperature_arc, 125, 120);
    lv_obj_add_style(temperature_arc, LV_ARC_PART_BG, &arc_style);
    lv_obj_add_style(temperature_arc, LV_ARC_PART_INDIC, &arc_indic_style);

    temp_value_label = lv_label_create(p, NULL);
    lv_obj_add_style(temp_value_label, LV_LABEL_PART_MAIN, &style_font_24);
    lv_label_set_text(temp_value_label, "--°C");
    lv_obj_set_style_local_text_color(temp_value_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    // 温度读数在表盘内居中，并在位数变化(如 99°C -> 100°C)时自动保持居中
    lv_obj_align(temp_value_label, temperature_arc, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_auto_realign(temp_value_label, true);

    // 时间做成表盘下方的小胶囊标签，与温度读数形成主次层次，不再像孤立的一行小字
    lv_obj_t *time_badge = lv_obj_create(p, NULL);
    lv_obj_set_size(time_badge, 56, 22);
    lv_obj_set_pos(time_badge, 159, 202);
    lv_obj_set_style_local_bg_color(time_badge, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x15283d));
    lv_obj_set_style_local_bg_opa(time_badge, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_OPA_100);
    lv_obj_set_style_local_border_color(time_badge, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x3b6d94));
    lv_obj_set_style_local_border_width(time_badge, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 1);
    lv_obj_set_style_local_radius(time_badge, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 11);
    lv_obj_set_style_local_pad_left(time_badge, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 0);
    lv_obj_set_style_local_pad_right(time_badge, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 0);
    lv_obj_set_style_local_pad_top(time_badge, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 0);
    lv_obj_set_style_local_pad_bottom(time_badge, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 0);
    lv_obj_set_style_local_shadow_width(time_badge, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 0);

    time_label = lv_label_create(time_badge, NULL);
    lv_obj_add_style(time_label, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(time_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0xcfe8ff));
    lv_label_set_text(time_label, "--:--");
    lv_obj_align(time_label, time_badge, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_auto_realign(time_label, true); // 从 "--:--" 变为真实时间后仍保持居中
}

// 构建页面 1：46px 超大号桌面数字时钟 + 底部软路由简报条
void buildView1Clock() {
    lv_obj_t *p = createFullPageContainer(monitor_root, 0x0b1320);
    view_pages[1] = p;

    lv_obj_t *top_card = lv_cont_create(p, NULL);
    lv_obj_set_size(top_card, 228, 146);
    lv_obj_set_pos(top_card, 6, 6);
    lv_obj_set_style_local_bg_color(top_card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x162235));
    lv_obj_set_style_local_border_color(top_card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x283c5c));
    lv_obj_set_style_local_border_width(top_card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 2);
    lv_obj_set_style_local_radius(top_card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 14);

    clk_date_label = lv_label_create(top_card, NULL);
    lv_obj_add_style(clk_date_label, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(clk_date_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x38bdf8));
    lv_label_set_text(clk_date_label, "----/--/--  ---");
    lv_obj_align(clk_date_label, NULL, LV_ALIGN_IN_TOP_MID, 0, 14);

    clk_hm_label = lv_label_create(top_card, NULL);
    lv_obj_add_style(clk_hm_label, LV_LABEL_PART_MAIN, &style_font_48);
    lv_obj_set_style_local_text_color(clk_hm_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_label_set_text(clk_hm_label, "--:--");
    lv_obj_set_pos(clk_hm_label, 24, 52);

    clk_sec_label = lv_label_create(top_card, NULL);
    lv_obj_add_style(clk_sec_label, LV_LABEL_PART_MAIN, &style_font_22);
    lv_obj_set_style_local_text_color(clk_sec_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x50ff7d));
    lv_label_set_text(clk_sec_label, ":00");
    lv_obj_set_pos(clk_sec_label, 168, 72);

    // 底部路由实时状态栏
    lv_obj_t *bot_card = lv_cont_create(p, NULL);
    lv_obj_set_size(bot_card, 228, 76);
    lv_obj_set_pos(bot_card, 6, 158);
    lv_obj_set_style_local_bg_color(bot_card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x162235));
    lv_obj_set_style_local_border_width(bot_card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 0);
    lv_obj_set_style_local_radius(bot_card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 12);

    lv_obj_t *ic_d = lv_label_create(bot_card, NULL);
    lv_obj_add_style(ic_d, LV_LABEL_PART_MAIN, &style_icon_16);
    lv_obj_set_style_local_text_color(ic_d, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0xff4d4f));
    lv_label_set_text(ic_d, RM_SYMBOL_DOWNLOAD);
    lv_obj_set_pos(ic_d, 10, 12);

    clk_net_down_label = lv_label_create(bot_card, NULL);
    lv_obj_add_style(clk_net_down_label, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(clk_net_down_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_label_set_text(clk_net_down_label, "0 Kbps");
    lv_obj_set_pos(clk_net_down_label, 30, 11);

    lv_obj_t *ic_u = lv_label_create(bot_card, NULL);
    lv_obj_add_style(ic_u, LV_LABEL_PART_MAIN, &style_icon_16);
    lv_obj_set_style_local_text_color(ic_u, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x4ade80));
    lv_label_set_text(ic_u, RM_SYMBOL_UPLOAD);
    lv_obj_set_pos(ic_u, 120, 12);

    clk_net_up_label = lv_label_create(bot_card, NULL);
    lv_obj_add_style(clk_net_up_label, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(clk_net_up_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_label_set_text(clk_net_up_label, "0 Kbps");
    lv_obj_set_pos(clk_net_up_label, 140, 11);

    clk_sys_label = lv_label_create(bot_card, NULL);
    lv_obj_add_style(clk_sys_label, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(clk_sys_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0xcbd5e1));
    lv_label_set_text(clk_sys_label, "CPU --%   内存 --%   --°C");
    lv_obj_align(clk_sys_label, NULL, LV_ALIGN_IN_BOTTOM_MID, 0, -11);
}

// 构建页面 2：大字网速专注与峰值记录页
void buildView2SpeedFocus() {
    lv_obj_t *p = createFullPageContainer(monitor_root, 0x08111a);
    view_pages[2] = p;

    lv_obj_t *d_ic = lv_label_create(p, NULL);
    lv_obj_add_style(d_ic, LV_LABEL_PART_MAIN, &style_icon_16);
    lv_obj_set_style_local_text_color(d_ic, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0xff4d4f));
    lv_label_set_text(d_ic, RM_SYMBOL_DOWNLOAD);
    lv_obj_set_pos(d_ic, 12, 16);

    lv_obj_t *d_tag = lv_label_create(p, NULL);
    lv_obj_add_style(d_tag, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(d_tag, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0xff7875));
    lv_label_set_text(d_tag, "下行网速");
    lv_obj_set_pos(d_tag, 32, 14);

    spd_down_peak_label = lv_label_create(p, NULL);
    lv_obj_add_style(spd_down_peak_label, LV_LABEL_PART_MAIN, &style_font_12);
    lv_obj_set_style_local_text_color(spd_down_peak_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x94a3b8));
    lv_label_set_text(spd_down_peak_label, "峰值 0 Kbps");
    lv_obj_set_pos(spd_down_peak_label, 125, 17);

    spd_down_big_label = lv_label_create(p, NULL);
    lv_obj_add_style(spd_down_big_label, LV_LABEL_PART_MAIN, &style_font_24);
    lv_obj_set_style_local_text_color(spd_down_big_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_label_set_text(spd_down_big_label, "0.0 Kbps");
    lv_obj_set_pos(spd_down_big_label, 16, 40);

    lv_obj_t *u_ic = lv_label_create(p, NULL);
    lv_obj_add_style(u_ic, LV_LABEL_PART_MAIN, &style_icon_16);
    lv_obj_set_style_local_text_color(u_ic, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x4ade80));
    lv_label_set_text(u_ic, RM_SYMBOL_UPLOAD);
    lv_obj_set_pos(u_ic, 12, 82);

    lv_obj_t *u_tag = lv_label_create(p, NULL);
    lv_obj_add_style(u_tag, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(u_tag, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x4ade80));
    lv_label_set_text(u_tag, "上行网速");
    lv_obj_set_pos(u_tag, 32, 80);

    spd_up_peak_label = lv_label_create(p, NULL);
    lv_obj_add_style(spd_up_peak_label, LV_LABEL_PART_MAIN, &style_font_12);
    lv_obj_set_style_local_text_color(spd_up_peak_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x94a3b8));
    lv_label_set_text(spd_up_peak_label, "峰值 0 Kbps");
    lv_obj_set_pos(spd_up_peak_label, 125, 83);

    spd_up_big_label = lv_label_create(p, NULL);
    lv_obj_add_style(spd_up_big_label, LV_LABEL_PART_MAIN, &style_font_24);
    lv_obj_set_style_local_text_color(spd_up_big_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_label_set_text(spd_up_big_label, "0.0 Kbps");
    lv_obj_set_pos(spd_up_big_label, 16, 106);

    chart_p2 = lv_chart_create(p, NULL);
    lv_obj_set_size(chart_p2, 224, 88);
    lv_obj_set_pos(chart_p2, 8, 144);
    lv_chart_set_type(chart_p2, LV_CHART_TYPE_LINE);
    lv_chart_set_range(chart_p2, 0, 1024);
    lv_chart_set_point_count(chart_p2, 10);
    lv_obj_set_style_local_bg_color(chart_p2, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x111e2e));
    lv_obj_set_style_local_border_color(chart_p2, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x233852));

    ser_p2_down = lv_chart_add_series(chart_p2, lv_color_hex(0xff4d4f));
    ser_p2_up = lv_chart_add_series(chart_p2, lv_color_hex(0x4ade80));
    lv_chart_set_points(chart_p2, ser_p2_down, download_series);
    lv_chart_set_points(chart_p2, ser_p2_up, upload_series);
}

// 构建页面 3：软路由与本机系统详情页
void buildView3SystemDetail() {
    lv_obj_t *p = createFullPageContainer(monitor_root, 0x0f172a);
    view_pages[3] = p;

    lv_obj_t *card = lv_cont_create(p, NULL);
    lv_obj_set_size(card, 228, 228);
    lv_obj_set_pos(card, 6, 6);
    lv_obj_set_style_local_bg_color(card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x1e293b));
    lv_obj_set_style_local_border_color(card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x334155));
    lv_obj_set_style_local_border_width(card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 2);
    lv_obj_set_style_local_radius(card, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 12);

    lv_obj_t *title = lv_label_create(card, NULL);
    lv_obj_add_style(title, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(title, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x38bdf8));
    lv_label_set_text(title, "系统与网络详情");
    lv_obj_align(title, NULL, LV_ALIGN_IN_TOP_MID, 0, 10);

    for (int i = 0; i < 6; i++) {
        det_line_labels[i] = lv_label_create(card, NULL);
        lv_obj_add_style(det_line_labels[i], LV_LABEL_PART_MAIN, &style_font_16);
        lv_obj_set_style_local_text_color(det_line_labels[i], LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
        lv_label_set_text(det_line_labels[i], "--");
        lv_obj_set_pos(det_line_labels[i], 10, 42 + i * 29);
    }
}

void buildToastOverlay() {
    toast_box = lv_cont_create(lv_scr_act(), NULL);
    lv_obj_set_size(toast_box, 160, 28);
    lv_obj_set_style_local_bg_color(toast_box, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, lv_color_hex(0x0284c7));
    lv_obj_set_style_local_bg_opa(toast_box, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_OPA_90);
    lv_obj_set_style_local_border_width(toast_box, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 0);
    lv_obj_set_style_local_radius(toast_box, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, 14);

    toast_label = lv_label_create(toast_box, NULL);
    lv_obj_add_style(toast_label, LV_LABEL_PART_MAIN, &style_font_16);
    lv_obj_set_style_local_text_color(toast_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT, LV_COLOR_WHITE);
    lv_label_set_text(toast_label, "");
    lv_obj_set_hidden(toast_box, true);
}

bool connectWiFiWithTimeout(uint32_t timeout_ms = 15000) {
    if (strlen(g_cfg.wifi_ssid) == 0) {
        return false;
    }

    String hint = String("正在连接 WiFi\n") + g_cfg.wifi_ssid;
    lv_label_set_text(login_hint_label, hint.c_str());
    lv_obj_align(login_hint_label, NULL, LV_ALIGN_CENTER, 0, 56);
    showActiveTopPage(login_page);

    exitAPConfigMode();
    WiFi.mode(WIFI_STA);

    if (g_cfg.use_static_ip && strlen(g_cfg.static_ip) > 0 && strlen(g_cfg.static_gw) > 0) {
        IPAddress sip, sgw, smask(255, 255, 255, 0), sdns(223, 5, 5, 5);
        if (sip.fromString(g_cfg.static_ip) && sgw.fromString(g_cfg.static_gw)) {
            smask.fromString(g_cfg.static_mask);
            sdns.fromString(g_cfg.static_dns);
            WiFi.config(sip, sgw, smask, sdns);
        }
    } else {
        WiFi.config(0U, 0U, 0U); // 恢复 DHCP 获取
    }

    WiFi.setAutoReconnect(true);
    WiFi.persistent(true);
    WiFi.begin(g_cfg.wifi_ssid, g_cfg.wifi_pass);

    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - start < timeout_ms)) {
        lv_task_handler();
        handleWebPortalLoop();
        delay(20);
    }

    if (WiFi.status() == WL_CONNECTED) {
        setupTimeSync();
        prev_wifi_connected = true;
        lv_label_set_text(ip_label, WiFi.localIP().toString().c_str());
        showActiveTopPage(monitor_root);
        switchMonitorView(g_current_page_idx, false);
        triggerImmediateNetDataPoll(true);
        return true;
    }
    return false;
}

lv_coord_t pushSpeedPoint(lv_coord_t *series, double kbps) {
    lv_coord_t val = (lv_coord_t)max(0.0, kbps);
    lv_coord_t local_max = val;
    for (int i = 0; i < 9; i++) {
        series[i] = series[i + 1];
        if (series[i] > local_max) local_max = series[i];
    }
    series[9] = val;
    return local_max;
}

void formatSplitSpeedLabel(double kbps, lv_obj_t *val_lbl, lv_obj_t *unit_lbl) {
    double v = g_cfg.speed_unit_bytes ? (kbps / 8.0) : kbps;
    const char *u_low = g_cfg.speed_unit_bytes ? "KB/s" : "Kbps";
    const char *u_high = g_cfg.speed_unit_bytes ? "MB/s" : "Mbps";

    char num_buf[16];
    if (v >= 1024.0) {
        double hi = v / 1024.0;
        snprintf(num_buf, sizeof(num_buf), (hi >= 100.0) ? "%.0f" : "%.1f", hi);
        lv_label_set_text(val_lbl, num_buf);
        lv_label_set_text(unit_lbl, u_high);
    } else {
        snprintf(num_buf, sizeof(num_buf), (v >= 100.0) ? "%.0f" : "%.1f", v);
        lv_label_set_text(val_lbl, num_buf);
        lv_label_set_text(unit_lbl, u_low);
    }
}

void refreshDetailViewLabels() {
    char b0[80], b1[48], b2[48], b3[48], b4[48], b5[48];
    snprintf(b0, sizeof(b0), "监控目标: %s", g_cfg.netdata_host);
    bool prox = (strlen(g_cfg.proxy_host) > 0 && g_cfg.proxy_port > 0);
    if (g_metrics.online) {
        snprintf(b1, sizeof(b1), "连接状态: %s", prox ? "在线 (代理)" : "在线 (直连)");
    } else {
        snprintf(b1, sizeof(b1), "连接状态: 离线 (%d)", g_metrics.last_http_code);
    }
    snprintf(b2, sizeof(b2), "CPU / 温度: %.1f%% / %.1f°C", g_metrics.cpu_pct, g_metrics.temp_c);
    if (g_metrics.detected_ram_mb > 1.0) {
        snprintf(b3, sizeof(b3), "内存使用: %.0f/%.0fM (%.0f%%)",
                 g_metrics.used_ram_mb, g_metrics.detected_ram_mb, g_metrics.mem_pct);
    } else {
        snprintf(b3, sizeof(b3), "内存占用: %.0f%%", g_metrics.mem_pct);
    }
    snprintf(b4, sizeof(b4), "本机地址: %s", WiFi.localIP().toString().c_str());
    snprintf(b5, sizeof(b5), "无线信号: %ddBm · 亮度%u%%", WiFi.RSSI(), g_current_bright_pct);

    lv_label_set_text(det_line_labels[0], b0);
    lv_label_set_text(det_line_labels[1], b1);
    lv_obj_set_style_local_text_color(det_line_labels[1], LV_OBJ_PART_MAIN, LV_STATE_DEFAULT,
                                      g_metrics.online ? lv_color_hex(0x4ade80) : lv_color_hex(0xff7875));
    lv_label_set_text(det_line_labels[2], b2);
    lv_label_set_text(det_line_labels[3], b3);
    lv_label_set_text(det_line_labels[4], b4);
    lv_label_set_text(det_line_labels[5], b5);
}

// 1秒独立时钟与亮度刷新任务（秒针跳动丝滑，不受 NetData 网络延迟影响）
static void clockTickCallback(lv_task_t *task) {
    (void)task;

    if (g_preview_until_ms == 0 || (int32_t)(millis() - g_preview_until_ms) >= 0) {
        g_preview_until_ms = 0;
        updateDynamicBrightness();
    }

    struct tm ti;
    if (isTimeSynced(ti)) {
        char hm[10], sec[8], date_str[48];
        snprintf(hm, sizeof(hm), "%02d:%02d", ti.tm_hour, ti.tm_min);
        snprintf(sec, sizeof(sec), ":%02d", ti.tm_sec);
        const char *mode_tag = (g_manual_bright_override >= 0) ? "手动" : (g_is_night_mode ? "夜间" : "日间");
        snprintf(date_str, sizeof(date_str), "%04d-%02d-%02d %s · %s",
                 ti.tm_year + 1900, ti.tm_mon + 1, ti.tm_mday,
                 WDAY_NAMES[ti.tm_wday % 7], mode_tag);

        lv_label_set_text(time_label, hm);
        lv_obj_set_style_local_text_color(
            time_label, LV_OBJ_PART_MAIN, LV_STATE_DEFAULT,
            g_is_night_mode ? lv_color_hex(0x38bdf8) : lv_color_hex(0xcfe8ff));

        lv_label_set_text(clk_hm_label, hm);
        lv_label_set_text(clk_sec_label, sec);
        lv_label_set_text(clk_date_label, date_str);
        lv_obj_align(clk_date_label, NULL, LV_ALIGN_IN_TOP_MID, 0, 14);
    }

    // 自动轮播页面
    if (!g_ap_mode && g_cfg.carousel_sec >= 3) {
        if (millis() - last_carousel_ms >= (uint32_t)g_cfg.carousel_sec * 1000UL) {
            uint8_t next_p = (g_current_page_idx + 1) % NUM_VIEWS;
            switchMonitorView(next_p, false);
        }
    }

    // 运行期 Wi-Fi 掉线非阻塞后台自愈（绝不阻塞主循环，也绝不把正常时钟踢进 AP 配网屏）
    if (!g_ap_mode) {
        bool now_conn = (WiFi.status() == WL_CONNECTED);
        if (!now_conn) {
            prev_wifi_connected = false;
            g_metrics.online = false;
            status_alt_toggle = !status_alt_toggle;
            lv_label_set_text(ip_label, status_alt_toggle ? "WiFi 重连中..." : "等待网络恢复");
            refreshDetailViewLabels();
            if (millis() - last_wifi_nudge_ms >= 20000UL) {
                last_wifi_nudge_ms = millis();
                WiFi.reconnect(); // <1ms 非阻塞触发底层重连
            }
        } else if (!prev_wifi_connected) {
            // Wi-Fi 刚刚恢复连接
            prev_wifi_connected = true;
            lv_label_set_text(ip_label, WiFi.localIP().toString().c_str());
            setupTimeSync();
            triggerImmediateNetDataPoll(true);
        }
    }
}

// 异步采集完成后的纯 UI 数据渲染（0 网络等待，耗时仅 ~1ms）
static void applyNetDataMetricsToUI() {
    refreshDetailViewLabels();

    if (!g_metrics.online) {
        status_alt_toggle = !status_alt_toggle;
        lv_label_set_text(ip_label, status_alt_toggle ? "软路由连接失败" : WiFi.localIP().toString().c_str());
        return;
    }

    lv_label_set_text(ip_label, WiFi.localIP().toString().c_str());

    // 更新双页图表曲线
    down_speed_max = pushSpeedPoint(download_series, g_metrics.down_kbps);
    up_speed_max = pushSpeedPoint(upload_series, g_metrics.up_kbps);
    lv_coord_t max_speed = max(max(down_speed_max, up_speed_max), (lv_coord_t)32);
    lv_coord_t range_top = (lv_coord_t)(max_speed * 1.15);

    lv_chart_set_range(chart_p0, 0, range_top);
    lv_chart_set_points(chart_p0, ser_p0_down, download_series);
    lv_chart_set_points(chart_p0, ser_p0_up, upload_series);
    lv_chart_refresh(chart_p0);

    lv_chart_set_range(chart_p2, 0, range_top);
    lv_chart_set_points(chart_p2, ser_p2_down, download_series);
    lv_chart_set_points(chart_p2, ser_p2_up, upload_series);
    lv_chart_refresh(chart_p2);

    // 页面 0 数值
    formatSplitSpeedLabel(g_metrics.down_kbps, down_speed_label, down_speed_unit_label);
    formatSplitSpeedLabel(g_metrics.up_kbps, up_speed_label, up_speed_unit_label);

    char cbuf[16], mbuf[16], tbuf[16];
    snprintf(cbuf, sizeof(cbuf), "%.1f%%", g_metrics.cpu_pct);
    lv_bar_set_value(cpu_bar, (int16_t)round(g_metrics.cpu_pct), LV_ANIM_OFF);
    lv_label_set_text(cpu_value_label, cbuf);

    snprintf(mbuf, sizeof(mbuf), "%.0f%%", g_metrics.mem_pct);
    lv_bar_set_value(mem_bar, (int16_t)round(g_metrics.mem_pct), LV_ANIM_OFF);
    lv_label_set_text(mem_value_label, mbuf);

    snprintf(tbuf, sizeof(tbuf), "%.0f°C", g_metrics.temp_c);
    lv_label_set_text(temp_value_label, tbuf);

    double clamped_t = constrain(g_metrics.temp_c, 0.0, 100.0);
    uint16_t end_angle = (uint16_t)(120 + 300.0 * clamped_t / 100.0);
    lv_color_t arc_color = (g_metrics.temp_c >= (double)g_cfg.temp_warn)
                               ? lv_color_hex(0xff5d18)
                               : lv_color_hex(0x50ff7d);
    lv_obj_set_style_local_line_color(temperature_arc, LV_ARC_PART_INDIC, LV_STATE_DEFAULT, arc_color);
    lv_arc_set_end_angle(temperature_arc, end_angle);

    // 页面 1 大时钟底部简报
    String d_str = formatSpeedString(g_metrics.down_kbps);
    String u_str = formatSpeedString(g_metrics.up_kbps);
    lv_label_set_text(clk_net_down_label, d_str.c_str());
    lv_label_set_text(clk_net_up_label, u_str.c_str());
    char sys_line[48];
    snprintf(sys_line, sizeof(sys_line), "CPU %.0f%%   内存 %.0f%%   %.0f°C",
             g_metrics.cpu_pct, g_metrics.mem_pct, g_metrics.temp_c);
    lv_label_set_text(clk_sys_label, sys_line);
    lv_obj_align(clk_sys_label, NULL, LV_ALIGN_IN_BOTTOM_MID, 0, -11);

    // 页面 2 网速专注页
    lv_label_set_text(spd_down_big_label, d_str.c_str());
    lv_label_set_text(spd_up_big_label, u_str.c_str());
    String pk_d = String("峰值 ") + formatSpeedString(g_metrics.peak_down_kbps);
    String pk_u = String("峰值 ") + formatSpeedString(g_metrics.peak_up_kbps);
    lv_label_set_text(spd_down_peak_label, pk_d.c_str());
    lv_label_set_text(spd_up_peak_label, pk_u.c_str());
}

void cycleBrightnessPreset() {
    if (g_manual_bright_override < 0) {
        g_manual_bright_override = 100;
        showScreenToast("亮度: 100% 极亮");
    } else if (g_manual_bright_override >= 80) {
        g_manual_bright_override = 50;
        showScreenToast("亮度: 50% 适中");
    } else if (g_manual_bright_override >= 30) {
        g_manual_bright_override = 8;
        showScreenToast("亮度: 8% 微亮");
    } else if (g_manual_bright_override > 0) {
        g_manual_bright_override = 0;
        showScreenToast("亮度: 0% 息屏", 1000);
    } else {
        g_manual_bright_override = -1;
        g_current_bright_pct = 255;
        updateDynamicBrightness();
        showScreenToast("亮度: 自动");
        return;
    }
    updateDynamicBrightness();
}

void executeTouchAction(uint8_t act) {
    // 设为“无功能”时完全不响应（即使在息屏或受电磁干扰时也不会误亮屏）
    if (act == TOUCH_ACT_NONE) {
        return;
    }

    // 若当前处于 0% 彻底息屏状态，任意有效手势先唤醒亮屏 30 秒，避免摸黑误操作
    if (g_current_bright_pct == 0) {
        if (g_manual_bright_override == 0) {
            g_manual_bright_override = -1;
        }
        g_temp_wake_until_ms = millis() + 30000UL;
        updateDynamicBrightness();
        showScreenToast("恢复亮屏 30 秒");
        return;
    }

    switch (act) {
        case TOUCH_ACT_NEXT_PAGE:
            switchMonitorView((g_current_page_idx + 1) % NUM_VIEWS, true);
            break;
        case TOUCH_ACT_CYCLE_BRIGHT:
            cycleBrightnessPreset();
            break;
        case TOUCH_ACT_REFRESH_NOW:
            showScreenToast("立即刷新监控");
            triggerImmediateNetDataPoll(false); // 异步立即触发，0 阻塞！
            break;
        case TOUCH_ACT_TOGGLE_CAROUSEL:
            if (g_cfg.carousel_sec > 0) {
                g_cfg.carousel_sec = 0;
                showScreenToast("自动轮播: 关闭");
            } else {
                g_cfg.carousel_sec = 15;
                last_carousel_ms = millis();
                showScreenToast("自动轮播: 开启");
            }
            saveConfig();
            break;
        case TOUCH_ACT_ENTER_AP:
            closeAsyncNetDataPcb(true);
            enterAPConfigMode();
            showActiveTopPage(ap_page);
            break;
        case TOUCH_ACT_REBOOT:
            showScreenToast("即将重启...");
            lv_task_handler();
            delay(300);
            ESP.restart();
            break;
        default:
            break;
    }
}

void setup() {
    Serial.begin(921600);
    WiFiClient::setDefaultNoDelay(true);
    loadConfig();

    lv_init();
    tft.begin();
    tft.setRotation(g_cfg.rotation);
    applyBrightnessPercent(g_cfg.day_bright);

    lv_disp_buf_init(&disp_buf, buf, NULL, LV_HOR_RES_MAX * 10);

    lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = 240;
    disp_drv.ver_res = 240;
    disp_drv.flush_cb = my_disp_flush;
    disp_drv.buffer = &disp_buf;
    lv_disp_drv_register(&disp_drv);

    lv_indev_drv_t indev_drv;
    lv_indev_drv_init(&indev_drv);
    indev_drv.type = LV_INDEV_TYPE_ENCODER;
    indev_drv.read_cb = read_encoder;
    lv_indev_drv_register(&indev_drv);

    initStyles();
    setupTopPages();
    buildView0Dashboard();
    buildView1Clock();
    buildView2SpeedFocus();
    buildView3SystemDetail();
    buildToastOverlay();
    switchMonitorView(0, false);

    startWebPortal();

    if (!connectWiFiWithTimeout(15000)) {
        enterAPConfigMode();
        showActiveTopPage(ap_page);
    }

    clock_task = lv_task_create(clockTickCallback, 1000, LV_TASK_PRIO_MID, NULL);
}

void loop() {
    lv_task_handler();
    handleWebPortalLoop();

    // 驱动全异步非阻塞 NetData 采集状态机（弱网零卡顿）
    tickAsyncNetData(!g_ap_mode && (WiFi.status() == WL_CONNECTED));
    if (g_netdata_ui_dirty) {
        g_netdata_ui_dirty = false;
        applyNetDataMetricsToUI();
    }

    // 悬浮 Toast 自动隐藏
    if (toast_hide_at_ms != 0 && (int32_t)(millis() - toast_hide_at_ms) >= 0) {
        toast_hide_at_ms = 0;
        if (toast_box) lv_obj_set_hidden(toast_box, true);
    }

    // 处理顶部触摸手势（已移除双击延迟，单击松手即刻响应）
    TouchEvent tev = pollTouchGesture();
    if (tev == TOUCH_EVT_SINGLE_TAP) {
        executeTouchAction(g_cfg.tap_action);
    } else if (tev == TOUCH_EVT_LONG_PRESS) {
        executeTouchAction(g_cfg.hold_action);
    } else if (tev == TOUCH_EVT_SUPER_LONG) {
        executeTouchAction(g_cfg.super_hold_action);
    }

    // 网页远程切页请求
    if (g_web_req_next_page) {
        g_web_req_next_page = false;
        if (!g_ap_mode) {
            switchMonitorView((g_current_page_idx + 1) % NUM_VIEWS, true);
        }
    }

    // 屏幕旋转即时生效
    if (g_need_apply_display) {
        g_need_apply_display = false;
        tft.setRotation(g_cfg.rotation);
        lv_obj_invalidate(lv_scr_act());
    }

    // 新 Wi-Fi 配置重连
    if (g_need_wifi_reconnect) {
        g_need_wifi_reconnect = false;
        closeAsyncNetDataPcb(true);
        delay(200);
        if (!connectWiFiWithTimeout(15000)) {
            enterAPConfigMode();
            showActiveTopPage(ap_page);
        }
    }
}
