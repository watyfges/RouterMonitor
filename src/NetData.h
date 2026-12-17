#ifndef __NETDATA_H__
#define __NETDATA_H__

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ArduinoJson.h>
#include <math.h>
#include <strings.h>

extern "C" {
#include <lwip/tcp.h>
#include <lwip/dns.h>
#include <lwip/ip_addr.h>
}

#include "AppConfig.h"

struct RouterMetrics {
    bool online;
    double cpu_pct;
    double mem_pct;
    double used_ram_mb;
    double detected_ram_mb;
    double temp_c;
    double up_kbps;
    double down_kbps;
    double peak_down_kbps;
    double peak_up_kbps;
    int last_http_code;
    char last_err[64];
    uint32_t last_ok_ms;
};

static RouterMetrics g_metrics = {
    false, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0, "等待连接...", 0
};

// 当一轮异步采集完成或状态变化时置 true，通知主循环刷新 LVGL 控件（全程 0 阻塞）
static bool g_netdata_ui_dirty = false;

// ============================================================================
// 全异步非阻塞 lwIP TCP + HTTP/1.1 Keep-Alive 状态机
// 优势：
// 1. 弱网 / 丢包 / 软路由离线时 loop() 阻塞时间为 0.0 ms，时钟秒针与触摸按键永不卡顿
// 2. 复用单条 HTTP/1.1 Keep-Alive 长连接，避免每秒创建 4 个短连接导致 lwIP TIME_WAIT 耗尽堆内存
// ============================================================================

enum AsyncNdState : uint8_t {
    ND_ASYNC_IDLE = 0,
    ND_ASYNC_DNS,
    ND_ASYNC_CONNECTING,
    ND_ASYNC_WAITING_RESP
};

static AsyncNdState s_nd_state = ND_ASYNC_IDLE;
static struct tcp_pcb *s_nd_pcb = nullptr;
static bool s_pcb_connected = false;
static bool s_pcb_error = false;
static err_t s_last_lwip_err = ERR_OK;
static bool s_was_reused_conn = false;
static bool s_retried_stale_keepalive = false;

static ip_addr_t s_resolved_ip;
static bool s_dns_done = false;
static bool s_dns_ok = false;

static uint8_t s_metric_step = 0; // 0:CPU, 1:system.ram, 2:mem.available, 3:net, 4:temp
static uint32_t s_step_start_ms = 0;
static uint32_t s_next_cycle_ms = 0;
static uint8_t s_fail_streak = 0;

static char s_rx_buf[1024];
static uint16_t s_rx_len = 0;
static bool s_rx_overflow = false;

// 优雅关闭当前异步 PCB
inline void closeAsyncNetDataPcb(bool force_abort = false) {
    if (!s_nd_pcb) {
        s_pcb_connected = false;
        return;
    }
    struct tcp_pcb *pcb = s_nd_pcb;
    s_nd_pcb = nullptr;
    s_pcb_connected = false;

    tcp_arg(pcb, nullptr);
    tcp_recv(pcb, nullptr);
    tcp_err(pcb, nullptr);
    tcp_sent(pcb, nullptr);

    if (force_abort) {
        tcp_abort(pcb);
    } else {
        if (tcp_close(pcb) != ERR_OK) {
            tcp_abort(pcb);
        }
    }
}

// 修改软路由 IP / 端口 / 代理后重置连接并立即触发采集
inline void triggerImmediateNetDataPoll(bool reset_conn = false) {
    if (reset_conn) {
        closeAsyncNetDataPcb(true);
        s_nd_state = ND_ASYNC_IDLE;
    }
    s_fail_streak = 0;
    s_next_cycle_ms = millis();
}

static void onNdTcpErr(void *arg, err_t err) {
    (void)arg;
    // 注意：lwIP 触发 err 回调时底层已经释放了 pcb，严禁再调用 tcp_close/tcp_abort
    s_nd_pcb = nullptr;
    s_pcb_connected = false;
    s_pcb_error = true;
    s_last_lwip_err = err;
}

static err_t onNdTcpRecv(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err) {
    (void)arg;
    (void)err;
    if (p == nullptr) {
        // 对端正常发送 FIN 关闭连接
        if (tpcb == s_nd_pcb) {
            s_nd_pcb = nullptr;
        }
        s_pcb_connected = false;
        tcp_arg(tpcb, nullptr);
        tcp_recv(tpcb, nullptr);
        tcp_err(tpcb, nullptr);
        if (tcp_close(tpcb) != ERR_OK) {
            tcp_abort(tpcb);
            return ERR_ABRT;
        }
        return ERR_OK;
    }

    uint16_t space = (sizeof(s_rx_buf) - 1 > s_rx_len) ? (sizeof(s_rx_buf) - 1 - s_rx_len) : 0;
    if (space > 0) {
        uint16_t to_copy = (p->tot_len < space) ? p->tot_len : space;
        pbuf_copy_partial(p, s_rx_buf + s_rx_len, to_copy, 0);
        s_rx_len += to_copy;
        s_rx_buf[s_rx_len] = '\0';
    }
    if (p->tot_len > space) {
        s_rx_overflow = true;
    }

    tcp_recved(tpcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}

static err_t onNdTcpConnected(void *arg, struct tcp_pcb *tpcb, err_t err) {
    (void)arg;
    if (err != ERR_OK || tpcb != s_nd_pcb) {
        s_pcb_error = true;
        s_last_lwip_err = err;
        return ERR_OK;
    }
    s_pcb_connected = true;
    return ERR_OK;
}

static void onNdDnsFound(const char *name, const ip_addr_t *ipaddr, void *callback_arg) {
    (void)name;
    (void)callback_arg;
    s_dns_done = true;
    if (ipaddr != nullptr) {
        s_resolved_ip = *ipaddr;
        s_dns_ok = true;
    } else {
        s_dns_ok = false;
    }
}

// 构造当前步骤的请求路径（零堆内存分配）
inline void buildStepPath(uint8_t step, char *out_path, size_t max_len) {
    switch (step) {
        case 0:
            strlcpy(out_path, "/api/v1/data?chart=system.cpu&format=array&points=1&group=average&after=-3", max_len);
            break;
        case 1:
            strlcpy(out_path, "/api/v1/data?chart=system.ram&format=json&points=1&group=average&after=-3", max_len);
            break;
        case 2:
            strlcpy(out_path, "/api/v1/data?chart=mem.available&format=array&points=1&group=average&after=-3", max_len);
            break;
        case 3:
            snprintf(out_path, max_len, "/api/v1/data?chart=%s&format=json&points=1&group=average&after=-3", g_cfg.net_chart);
            break;
        case 4:
        default:
            snprintf(out_path, max_len, "/api/v1/data?chart=%s&format=json&points=1&group=average&after=-3", g_cfg.temp_chart);
            break;
    }
}

// 在已连接的 s_nd_pcb 上发送当前步骤的 HTTP/1.1 Keep-Alive 单包请求
inline bool sendAsyncStepRequest() {
    if (!s_nd_pcb || !s_pcb_connected) return false;

    char path[160];
    buildStepPath(s_metric_step, path, sizeof(path));

    bool use_proxy = (strlen(g_cfg.proxy_host) > 0 && g_cfg.proxy_port > 0);
    char req[360];
    int req_len = 0;
    if (use_proxy) {
        req_len = snprintf(req, sizeof(req),
                           "GET http://%s:%u%s HTTP/1.1\r\n"
                           "Host: %s:%u\r\n"
                           "Connection: keep-alive\r\n\r\n",
                           g_cfg.netdata_host, g_cfg.netdata_port, path,
                           g_cfg.netdata_host, g_cfg.netdata_port);
    } else {
        req_len = snprintf(req, sizeof(req),
                           "GET %s HTTP/1.1\r\n"
                           "Host: %s:%u\r\n"
                           "Connection: keep-alive\r\n\r\n",
                           path, g_cfg.netdata_host, g_cfg.netdata_port);
    }
    if (req_len <= 0 || req_len >= (int)sizeof(req)) return false;

    s_rx_len = 0;
    s_rx_buf[0] = '\0';
    s_rx_overflow = false;
    s_pcb_error = false;

    err_t werr = tcp_write(s_nd_pcb, req, (uint16_t)req_len, TCP_WRITE_FLAG_COPY);
    if (werr != ERR_OK) {
        return false;
    }
    tcp_output(s_nd_pcb);
    s_step_start_ms = millis();
    s_nd_state = ND_ASYNC_WAITING_RESP;
    return true;
}

// 发起非阻塞 TCP 连接（若已有 Keep-Alive 连接则直接复用发包！）
inline void startAsyncStepOrConnect() {
    if (strlen(g_cfg.netdata_host) == 0) {
        s_nd_state = ND_ASYNC_IDLE;
        s_next_cycle_ms = millis() + 3000;
        return;
    }

    // 1. 若已有空闲 Keep-Alive 长连接，直接零延迟复用发送！
    if (s_nd_pcb != nullptr && s_pcb_connected) {
        s_was_reused_conn = true;
        if (sendAsyncStepRequest()) {
            return;
        }
        closeAsyncNetDataPcb(true);
    }

    s_was_reused_conn = false;
    s_pcb_error = false;
    s_rx_len = 0;
    s_rx_buf[0] = '\0';

    bool use_proxy = (strlen(g_cfg.proxy_host) > 0 && g_cfg.proxy_port > 0);
    const char *conn_host = use_proxy ? g_cfg.proxy_host : g_cfg.netdata_host;

    // 2. 解析 IP 或发起非阻塞 DNS
    if (ipaddr_aton(conn_host, &s_resolved_ip)) {
        uint16_t conn_port = use_proxy ? g_cfg.proxy_port : g_cfg.netdata_port;
        closeAsyncNetDataPcb(true);
        s_nd_pcb = tcp_new();
        if (!s_nd_pcb) {
            strlcpy(g_metrics.last_err, "TCP内存不足", sizeof(g_metrics.last_err));
            s_nd_state = ND_ASYNC_IDLE;
            s_next_cycle_ms = millis() + 2000;
            return;
        }
        tcp_nagle_disable(s_nd_pcb);
        tcp_recv(s_nd_pcb, onNdTcpRecv);
        tcp_err(s_nd_pcb, onNdTcpErr);

        err_t cerr = tcp_connect(s_nd_pcb, &s_resolved_ip, conn_port, onNdTcpConnected);
        if (cerr != ERR_OK) {
            closeAsyncNetDataPcb(true);
            strlcpy(g_metrics.last_err, "连接发起失败", sizeof(g_metrics.last_err));
            s_nd_state = ND_ASYNC_IDLE;
            s_next_cycle_ms = millis() + 2000;
            return;
        }
        s_step_start_ms = millis();
        s_nd_state = ND_ASYNC_CONNECTING;
        return;
    }

    // 域名异步解析
    s_dns_done = false;
    s_dns_ok = false;
    err_t derr = dns_gethostbyname(conn_host, &s_resolved_ip, onNdDnsFound, nullptr);
    if (derr == ERR_OK) {
        s_dns_done = true;
        s_dns_ok = true;
        s_step_start_ms = millis();
        s_nd_state = ND_ASYNC_DNS;
    } else if (derr == ERR_INPROGRESS) {
        s_step_start_ms = millis();
        s_nd_state = ND_ASYNC_DNS;
    } else {
        strlcpy(g_metrics.last_err, "DNS解析失败", sizeof(g_metrics.last_err));
        s_nd_state = ND_ASYNC_IDLE;
        s_next_cycle_ms = millis() + 3000;
    }
}

inline void handleAsyncCycleFailure(const char *reason, int err_code) {
    closeAsyncNetDataPcb(true);
    s_nd_state = ND_ASYNC_IDLE;
    if (s_fail_streak < 6) s_fail_streak++;
    // 指数退避：弱网离线时从 1.5s 逐步退避到最大 8s，绝不死循环狂发请求拖垮 Wi-Fi
    uint32_t backoff = min(8000UL, (uint32_t)s_fail_streak * 1500UL);
    s_next_cycle_ms = millis() + backoff;

    g_metrics.last_http_code = err_code;
    strlcpy(g_metrics.last_err, reason, sizeof(g_metrics.last_err));
    if (s_metric_step == 0) {
        g_metrics.online = false;
        g_netdata_ui_dirty = true;
    }
}

// 解析单个步骤的 JSON 响应体
inline bool parseStepBodyJson(uint8_t step, const char *body_ptr, size_t body_len) {
    StaticJsonDocument<512> doc;
    DeserializationError err = deserializeJson(doc, body_ptr, body_len);
    if (err) return false;

    if (step == 0) {
        // CPU: [3.35]
        if (doc.is<JsonArray>() && doc.size() > 0 && !doc[0].isNull()) {
            g_metrics.cpu_pct = constrain(doc[0].as<double>(), 0.0, 100.0);
            return true;
        }
        return false;
    }

    if (step == 1) {
        // system.ram: {"labels":["time","free","used","cached","buffers"],"data":[[...]]}
        JsonArray labels = doc["labels"].as<JsonArray>();
        JsonArray rows = doc["data"].as<JsonArray>();
        if (labels.isNull() || rows.isNull() || rows.size() == 0) return false;
        JsonArray row = rows[0].as<JsonArray>();
        if (row.isNull() || row.size() < 2) return false;

        double sum = 0.0, used_val = -1.0;
        for (size_t i = 1; i < labels.size() && i < row.size(); i++) {
            if (row[i].isNull()) continue;
            double v = fabs(row[i].as<double>());
            sum += v;
            const char *lbl = labels[i] | "";
            if (strcmp(lbl, "used") == 0) used_val = v;
        }
        if (sum <= 1.0) return false;
        g_metrics.detected_ram_mb = sum;
        if (g_cfg.mem_mode == 0) {
            double u = (used_val >= 0.0) ? used_val : 0.0;
            g_metrics.used_ram_mb = u;
            g_metrics.mem_pct = constrain((u / sum) * 100.0, 0.0, 100.0);
        }
        return true;
    }

    if (step == 2) {
        // mem.available: [209.85]
        if (!doc.is<JsonArray>() || doc.size() == 0 || doc[0].isNull()) return false;
        double avail_mb = doc[0].as<double>();
        double denom_mb = (g_cfg.mem_mode == 1 && g_metrics.detected_ram_mb > 1.0)
                              ? g_metrics.detected_ram_mb
                              : (double)g_cfg.total_ram_mb;
        if (denom_mb <= 1.0) denom_mb = 1024.0;
        g_metrics.used_ram_mb = max(0.0, denom_mb - avail_mb);
        g_metrics.mem_pct = constrain(100.0 * (1.0 - avail_mb / denom_mb), 0.0, 100.0);
        return true;
    }

    if (step == 3) {
        // net.<iface>: {"labels":["time","received","sent"],"data":[[...]]}
        JsonArray labels = doc["labels"].as<JsonArray>();
        JsonArray rows = doc["data"].as<JsonArray>();
        if (labels.isNull() || rows.isNull() || rows.size() == 0) return false;
        JsonArray row = rows[0].as<JsonArray>();
        if (row.isNull() || row.size() < 2) return false;

        double rx_kbps = 0.0, tx_kbps = 0.0;
        bool got_any = false;
        for (size_t i = 1; i < labels.size() && i < row.size(); i++) {
            if (row[i].isNull()) continue;
            const char *lbl = labels[i] | "";
            double v = fabs(row[i].as<double>());
            if (strcmp(lbl, "received") == 0 || strcmp(lbl, "in") == 0) {
                rx_kbps = v; got_any = true;
            } else if (strcmp(lbl, "sent") == 0 || strcmp(lbl, "out") == 0) {
                tx_kbps = v; got_any = true;
            }
        }
        if (!got_any && row.size() >= 3) {
            rx_kbps = fabs(row[1].as<double>());
            tx_kbps = fabs(row[2].as<double>());
            got_any = true;
        }
        if (!got_any) return false;

        double down_k = g_cfg.swap_up_down ? tx_kbps : rx_kbps;
        double up_k = g_cfg.swap_up_down ? rx_kbps : tx_kbps;
        g_metrics.down_kbps = down_k;
        g_metrics.up_kbps = up_k;
        if (down_k > g_metrics.peak_down_kbps) g_metrics.peak_down_kbps = down_k;
        if (up_k > g_metrics.peak_up_kbps) g_metrics.peak_up_kbps = up_k;
        return true;
    }

    if (step == 4) {
        // temperature: {"labels":["time","temp1"],"data":[[...]]}
        JsonArray rows = doc["data"].as<JsonArray>();
        if (rows.isNull() || rows.size() == 0) return false;
        JsonArray row = rows[0].as<JsonArray>();
        if (row.isNull() || row.size() < 2) return false;

        double max_t = -999.0;
        for (size_t i = 1; i < row.size(); i++) {
            if (!row[i].isNull()) {
                double v = row[i].as<double>();
                if (v > max_t) max_t = v;
            }
        }
        if (max_t <= -900.0) return false;
        g_metrics.temp_c = max_t;
        return true;
    }

    return false;
}

inline uint8_t computeNextMetricStep(uint8_t cur) {
    if (cur == 0) {
        if (g_cfg.mem_mode == 0) return 1;
        if (g_cfg.mem_mode == 1 && g_metrics.detected_ram_mb <= 1.0) return 1;
        return 2;
    }
    if (cur == 1) {
        if (g_cfg.mem_mode == 1) return 2;
        return (strlen(g_cfg.net_chart) > 0) ? 3 : ((strlen(g_cfg.temp_chart) > 0) ? 4 : 255);
    }
    if (cur == 2) {
        return (strlen(g_cfg.net_chart) > 0) ? 3 : ((strlen(g_cfg.temp_chart) > 0) ? 4 : 255);
    }
    if (cur == 3) {
        return (strlen(g_cfg.temp_chart) > 0) ? 4 : 255;
    }
    return 255; // 本轮全部完成
}

// 在 loop() 中高频非阻塞调用，单次耗时 < 0.2ms
inline void tickAsyncNetData(bool allow_polling) {
    if (!allow_polling) {
        if (s_nd_pcb != nullptr || s_nd_state != ND_ASYNC_IDLE) {
            closeAsyncNetDataPcb(true);
            s_nd_state = ND_ASYNC_IDLE;
        }
        return;
    }

    uint32_t now = millis();

    switch (s_nd_state) {
        case ND_ASYNC_IDLE: {
            if ((int32_t)(now - s_next_cycle_ms) >= 0) {
                s_metric_step = 0;
                s_retried_stale_keepalive = false;
                startAsyncStepOrConnect();
            }
            break;
        }

        case ND_ASYNC_DNS: {
            if (s_dns_done) {
                if (!s_dns_ok) {
                    handleAsyncCycleFailure("DNS解析失败", -105);
                    break;
                }
                bool use_proxy = (strlen(g_cfg.proxy_host) > 0 && g_cfg.proxy_port > 0);
                uint16_t conn_port = use_proxy ? g_cfg.proxy_port : g_cfg.netdata_port;
                closeAsyncNetDataPcb(true);
                s_nd_pcb = tcp_new();
                if (!s_nd_pcb) {
                    handleAsyncCycleFailure("TCP内存不足", -102);
                    break;
                }
                tcp_nagle_disable(s_nd_pcb);
                tcp_recv(s_nd_pcb, onNdTcpRecv);
                tcp_err(s_nd_pcb, onNdTcpErr);
                if (tcp_connect(s_nd_pcb, &s_resolved_ip, conn_port, onNdTcpConnected) != ERR_OK) {
                    handleAsyncCycleFailure("连接发起失败", -103);
                    break;
                }
                s_step_start_ms = now;
                s_nd_state = ND_ASYNC_CONNECTING;
            } else if (now - s_step_start_ms > 2500) {
                handleAsyncCycleFailure("DNS超时", -106);
            }
            break;
        }

        case ND_ASYNC_CONNECTING: {
            if (s_pcb_error) {
                handleAsyncCycleFailure("连接被拒绝/重置", (int)s_last_lwip_err);
                break;
            }
            if (s_pcb_connected) {
                if (!sendAsyncStepRequest()) {
                    handleAsyncCycleFailure("请求发送失败", -104);
                }
                break;
            }
            if (now - s_step_start_ms > 2200) {
                handleAsyncCycleFailure("连接超时(弱网)", -11);
            }
            break;
        }

        case ND_ASYNC_WAITING_RESP: {
            // 若复用空闲 Keep-Alive 连接刚发包就被服务端关闭(0字节)，静默重连一次新套接字，不报错不闪烁
            if ((s_pcb_error || !s_pcb_connected) && s_rx_len == 0 && s_was_reused_conn && !s_retried_stale_keepalive) {
                s_retried_stale_keepalive = true;
                closeAsyncNetDataPcb(true);
                startAsyncStepOrConnect();
                break;
            }

            if (s_pcb_error && s_rx_len == 0) {
                handleAsyncCycleFailure("响应中断", (int)s_last_lwip_err);
                break;
            }

            // 检查是否已收到完整 HTTP 响应头
            char *hdr_end = (s_rx_len >= 4) ? strstr(s_rx_buf, "\r\n\r\n") : nullptr;
            if (hdr_end != nullptr) {
                size_t hdr_len = (size_t)(hdr_end - s_rx_buf);
                size_t body_offset = hdr_len + 4;

                // 解析状态码
                int http_code = 0;
                const char *sp = strchr(s_rx_buf, ' ');
                if (sp && (size_t)(sp - s_rx_buf) < hdr_len) {
                    http_code = atoi(sp + 1);
                }

                // 解析 Content-Length 与 Connection: close
                int content_len = -1;
                bool conn_close = false;
                const char *p = s_rx_buf;
                while (p < hdr_end) {
                    const char *line_end = strstr(p, "\r\n");
                    if (!line_end || line_end > hdr_end) line_end = hdr_end;
                    if (strncasecmp(p, "Content-Length:", 15) == 0) {
                        content_len = atoi(p + 15);
                    } else if (strncasecmp(p, "Connection:", 11) == 0) {
                        const char *v = p + 11;
                        while (v < line_end && (*v == ' ' || *v == '\t')) v++;
                        if (strncasecmp(v, "close", 5) == 0) conn_close = true;
                    }
                    p = line_end + 2;
                }

                bool body_complete = false;
                if (content_len >= 0) {
                    if ((int)(s_rx_len - body_offset) >= content_len || s_rx_overflow) {
                        body_complete = true;
                    } else if (!s_pcb_connected) {
                        // 未收满就被断开
                        handleAsyncCycleFailure("数据截断", -12);
                        break;
                    }
                } else {
                    // 无 Content-Length 头，等待对端关闭连接即代表收完
                    if (!s_pcb_connected || s_rx_overflow) {
                        body_complete = true;
                    }
                }

                if (body_complete) {
                    if (conn_close || !s_pcb_connected) {
                        closeAsyncNetDataPcb(false);
                    }

                    size_t actual_body_len = s_rx_len - body_offset;
                    if (content_len >= 0 && (size_t)content_len < actual_body_len) {
                        actual_body_len = (size_t)content_len;
                    }

                    if (http_code == 200) {
                        bool ok = parseStepBodyJson(s_metric_step, s_rx_buf + body_offset, actual_body_len);
                        if (s_metric_step == 0) {
                            if (!ok) {
                                handleAsyncCycleFailure("CPU数据解析失败", -13);
                                break;
                            }
                            bool use_proxy = (strlen(g_cfg.proxy_host) > 0 && g_cfg.proxy_port > 0);
                            g_metrics.online = true;
                            g_metrics.last_http_code = 200;
                            g_metrics.last_ok_ms = now;
                            s_fail_streak = 0;
                            strlcpy(g_metrics.last_err, use_proxy ? "正常 (代理已通)" : "正常 (直连)", sizeof(g_metrics.last_err));
                        }
                    } else {
                        if (s_metric_step == 0) {
                            char ebuf[32];
                            snprintf(ebuf, sizeof(ebuf), "HTTP 错误 %d", http_code);
                            handleAsyncCycleFailure(ebuf, http_code);
                            break;
                        }
                    }

                    // 推进到下一个指标步骤
                    uint8_t next_step = computeNextMetricStep(s_metric_step);
                    if (next_step == 255) {
                        // 本轮 4 项指标全部采集完毕！通知 UI 刷新并等待下一周期
                        s_nd_state = ND_ASYNC_IDLE;
                        s_next_cycle_ms = now + g_cfg.refresh_ms;
                        g_netdata_ui_dirty = true;
                    } else {
                        s_metric_step = next_step;
                        s_retried_stale_keepalive = false;
                        startAsyncStepOrConnect();
                    }
                    break;
                }
            }

            if (now - s_step_start_ms > 2200) {
                handleAsyncCycleFailure("响应超时(弱网)", -11);
            }
            break;
        }
    }
}

// ============================================================================
// 以下两个按需接口仅供用户在网页点击「测试连接诊断」或「自动扫描接口」时使用
// ============================================================================

inline int beginOnDemandNetDataHttp(WiFiClient &client, HTTPClient &http,
                                    const char *target_host, uint16_t target_port,
                                    const String &path, uint16_t timeout_ms = 2500) {
    if (!target_host || target_host[0] == '\0') return -100;

    WiFiClient::setDefaultNoDelay(true);
    client.setTimeout(timeout_ms);
    http.useHTTP10(true);
    http.setTimeout(timeout_ms);
    http.setReuse(false);

    bool use_proxy = (strlen(g_cfg.proxy_host) > 0 && g_cfg.proxy_port > 0);
    if (use_proxy) {
        String full_uri = String(F("http://")) + target_host + ':' + String(target_port) + path;
        if (!http.begin(client, g_cfg.proxy_host, g_cfg.proxy_port, full_uri, false)) return -101;
    } else {
        if (!http.begin(client, target_host, target_port, path, false)) return -101;
    }
    return http.GET();
}

inline String diagnoseNetDataConnection(const char *raw_host, uint16_t port, const char *raw_proxy_host, uint16_t proxy_port) {
    char clean_host[64];
    uint16_t clean_port = (port == 0) ? 19999 : port;
    sanitizeHostAndPort(String(raw_host), clean_port, clean_host, sizeof(clean_host));

    char saved_proxy[64];
    uint16_t saved_pport = g_cfg.proxy_port;
    strlcpy(saved_proxy, g_cfg.proxy_host, sizeof(saved_proxy));

    if (raw_proxy_host != nullptr) {
        sanitizeHostAndPort(String(raw_proxy_host), proxy_port, g_cfg.proxy_host, sizeof(g_cfg.proxy_host));
        g_cfg.proxy_port = proxy_port;
    }

    uint32_t t0 = millis();
    WiFiClient client;
    HTTPClient http;
    int code = beginOnDemandNetDataHttp(client, http, clean_host, clean_port, F("/api/v1/info"), 3000);
    uint32_t elapsed = millis() - t0;

    StaticJsonDocument<512> out;
    out["host"] = clean_host;
    out["port"] = clean_port;
    out["used_proxy"] = (strlen(g_cfg.proxy_host) > 0 && g_cfg.proxy_port > 0);
    out["local_ip"] = WiFi.localIP().toString();
    out["gateway_ip"] = WiFi.gatewayIP().toString();
    out["http_code"] = code;
    out["latency_ms"] = elapsed;

    if (code == 200) {
        StaticJsonDocument<192> filter;
        filter["version"] = true;
        filter["os_name"] = true;
        StaticJsonDocument<384> info;
        deserializeJson(info, http.getStream(), DeserializationOption::Filter(filter));
        out["ok"] = true;
        out["version"] = info["version"] | "unknown";
        out["os_name"] = info["os_name"] | "Linux";
        out["msg"] = String("连接成功! 耗时 ") + elapsed + "ms, NetData " + (info["version"] | "");
    } else {
        out["ok"] = false;
        String tip = String("连接失败 (状态码 ") + code + ", 网关 " + WiFi.gatewayIP().toString() + ")。";
        if (strncmp(clean_host, "10.", 3) == 0 || strncmp(clean_host, "100.", 4) == 0) {
            tip += "目标为跨网段地址，若当前网关无路由，可在下方填入局域网 HTTP 代理！";
        }
        out["msg"] = tip;
    }
    http.end();

    strlcpy(g_cfg.proxy_host, saved_proxy, sizeof(g_cfg.proxy_host));
    g_cfg.proxy_port = saved_pport;

    String json;
    serializeJson(out, json);
    return json;
}

inline String scanNetDataChartsJson(const char *raw_host, uint16_t port, const char *raw_proxy_host = nullptr, uint16_t proxy_port = 0) {
    char clean_host[64];
    uint16_t clean_port = (port == 0) ? 19999 : port;
    sanitizeHostAndPort(String(raw_host), clean_port, clean_host, sizeof(clean_host));

    char saved_proxy[64];
    uint16_t saved_pport = g_cfg.proxy_port;
    strlcpy(saved_proxy, g_cfg.proxy_host, sizeof(saved_proxy));
    if (raw_proxy_host != nullptr) {
        sanitizeHostAndPort(String(raw_proxy_host), proxy_port, g_cfg.proxy_host, sizeof(g_cfg.proxy_host));
        g_cfg.proxy_port = proxy_port;
    }

    WiFiClient client;
    HTTPClient http;
    int code = beginOnDemandNetDataHttp(client, http, clean_host, clean_port, F("/api/v1/charts"), 3500);

    strlcpy(g_cfg.proxy_host, saved_proxy, sizeof(g_cfg.proxy_host));
    g_cfg.proxy_port = saved_pport;

    if (code != 200) {
        http.end();
        return String(F("{\"ok\":false,\"msg\":\"无法连接 NetData (错误码 ")) + code + F(")\"}") ;
    }

    WiFiClient &stream = http.getStream();
    const int MAX_ITEMS = 20;
    String net_list[MAX_ITEMS];
    int net_cnt = 0;
    String temp_list[MAX_ITEMS];
    int temp_cnt = 0;

    const char *key = "\"id\"";
    int key_pos = 0;
    uint32_t start_ms = millis();

    while ((stream.connected() || stream.available()) && (millis() - start_ms < 7000)) {
        if (!stream.available()) {
            yield();
            continue;
        }
        char c = (char)stream.read();
        if (c == key[key_pos]) {
            key_pos++;
            if (key_pos == 4) {
                key_pos = 0;
                int guard = 0;
                while ((stream.connected() || stream.available()) && guard++ < 16) {
                    if (!client.available() && !stream.available()) { yield(); continue; }
                    char nc = (char)stream.read();
                    if (nc == ' ' || nc == '\t' || nc == '\r' || nc == '\n') continue;
                    if (nc == ':') {
                        int g2 = 0;
                        while ((stream.connected() || stream.available()) && g2++ < 16) {
                            if (!stream.available()) { yield(); continue; }
                            char qc = (char)stream.read();
                            if (qc == ' ' || qc == '\t' || qc == '\r' || qc == '\n') continue;
                            if (qc == '"') {
                                char val[80];
                                int vlen = 0;
                                while ((stream.connected() || stream.available()) && vlen < (int)sizeof(val) - 1) {
                                    if (!stream.available()) { yield(); continue; }
                                    char vc = (char)stream.read();
                                    if (vc == '"' || vc == '\n' || vc == '\r') break;
                                    val[vlen++] = vc;
                                }
                                val[vlen] = '\0';

                                if (strncmp(val, "net.", 4) == 0 && net_cnt < MAX_ITEMS) {
                                    String s(val);
                                    bool dup = false;
                                    for (int i = 0; i < net_cnt; i++) if (net_list[i] == s) dup = true;
                                    if (!dup) net_list[net_cnt++] = s;
                                } else if ((strncmp(val, "sensors.", 8) == 0 ||
                                            strncmp(val, "thermal.", 8) == 0 ||
                                            strstr(val, "temp") != nullptr ||
                                            strstr(val, "thermal") != nullptr) &&
                                           strncmp(val, "net", 3) != 0 &&
                                           strncmp(val, "cpu.", 4) != 0 &&
                                           strncmp(val, "system.", 7) != 0 &&
                                           temp_cnt < MAX_ITEMS) {
                                    String s(val);
                                    bool dup = false;
                                    for (int i = 0; i < temp_cnt; i++) if (temp_list[i] == s) dup = true;
                                    if (!dup) temp_list[temp_cnt++] = s;
                                }
                            }
                            break;
                        }
                    }
                    break;
                }
            }
        } else {
            key_pos = (c == key[0]) ? 1 : 0;
        }
    }
    http.end();

    String json = F("{\"ok\":true,\"net\":[");
    for (int i = 0; i < net_cnt; i++) {
        if (i > 0) json += ',';
        json += '"'; json += net_list[i]; json += '"';
    }
    json += F("],\"temp\":[");
    for (int i = 0; i < temp_cnt; i++) {
        if (i > 0) json += ',';
        json += '"'; json += temp_list[i]; json += '"';
    }
    json += F("]}");
    return json;
}

#endif /* __NETDATA_H__ */
