#ifndef __WEB_PORTAL_H__
#define __WEB_PORTAL_H__

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPUpdateServer.h>
#include <DNSServer.h>
#include <ArduinoJson.h>
#include <LwipDhcpServer.h>
#include "AppConfig.h"
#include "NetData.h"
#include "TouchControl.h"

static ESP8266WebServer g_server(80);
static ESP8266HTTPUpdateServer g_http_updater;
static DNSServer g_dns_server;

static bool g_ap_mode = false;
static bool g_need_wifi_reconnect = false;
static bool g_need_apply_display = false;
static bool g_web_req_next_page = false;
static uint32_t g_preview_until_ms = 0;
static uint8_t g_current_page_idx = 0; // 0:综合监控, 1:大屏时钟, 2:网速专注, 3:系统详情

static const char WEB_INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>RouterMonitor 控制台 v2.1</title>
<style>
:root{--bg:#0f172a;--card:#1e293b;--border:#334155;--primary:#38bdf8;--primary-hover:#0284c7;--text:#f1f5f9;--muted:#94a3b8;--ok:#22c55e;--warn:#f59e0b;--err:#ef4444}
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:-apple-system,BlinkMacSystemFont,"Segoe UI","PingFang SC","Microsoft YaHei",sans-serif;background:var(--bg);color:var(--text);line-height:1.5;padding:14px;max-width:780px;margin:0 auto}
h1{font-size:1.3rem;font-weight:700;display:flex;align-items:center;justify-content:space-between;margin-bottom:12px;flex-wrap:wrap;gap:8px}
.badge{font-size:.78rem;padding:3px 10px;border-radius:99px;background:#334155;font-weight:600}
.badge.ok{background:rgba(34,197,94,.18);color:var(--ok)}
.badge.warn{background:rgba(245,158,11,.18);color:var(--warn)}
.card{background:var(--card);border:1px solid var(--border);border-radius:12px;padding:16px;margin-bottom:14px}
.card h2{font-size:1rem;color:var(--primary);margin-bottom:12px;border-bottom:1px solid var(--border);padding-bottom:8px;display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:6px}
.status-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(135px,1fr));gap:8px}
.stat{background:rgba(15,23,42,.6);border-radius:8px;padding:8px 10px;border:1px solid rgba(51,65,85,.6)}
.stat .k{font-size:.74rem;color:var(--muted)}
.stat .v{font-size:.95rem;font-weight:700;margin-top:2px;word-break:break-all}
.row{display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-bottom:10px}
@media(max-width:560px){.row{grid-template-columns:1fr}}
.field{display:flex;flex-direction:column;gap:4px;margin-bottom:10px}
.row .field{margin-bottom:0}
label{font-size:.83rem;color:var(--muted);font-weight:500}
input[type=text],input[type=password],input[type=number],input[type=time],select{width:100%;padding:8px 10px;border-radius:8px;border:1px solid var(--border);background:#0f172a;color:var(--text);font-size:.9rem;outline:none}
input:focus,select:focus{border-color:var(--primary)}
.inline-group{display:flex;gap:8px;flex-wrap:wrap}
.inline-group>*:first-child{flex:1;min-width:150px}
.btn{padding:7px 13px;border-radius:8px;border:none;font-size:.85rem;font-weight:600;cursor:pointer;background:var(--primary);color:#0f172a;transition:.15s;white-space:nowrap}
.btn:hover{background:var(--primary-hover);color:#fff}
.btn.sec{background:#334155;color:var(--text)}
.btn.sec:hover{background:#475569}
.btn.warn{background:rgba(245,158,11,.2);color:#fcd34d;border:1px solid rgba(245,158,11,.4)}
.btn.danger{background:rgba(239,68,68,.2);color:#fca5a5;border:1px solid rgba(239,68,68,.4)}
.btn.danger:hover{background:var(--err);color:#fff}
.btn.block{width:100%;padding:11px;font-size:1rem}
.switch-row{display:flex;align-items:center;justify-content:space-between;padding:5px 0;margin-bottom:8px}
.days{display:flex;flex-wrap:wrap;gap:6px;margin-top:4px}
.day-chip{display:flex;align-items:center;gap:4px;background:#0f172a;border:1px solid var(--border);padding:5px 9px;border-radius:8px;font-size:.82rem;cursor:pointer;user-select:none}
.day-chip input{accent-color:var(--primary)}
.range-wrap{display:flex;align-items:center;gap:10px}
.range-wrap input[type=range]{flex:1;accent-color:var(--primary)}
.range-val{min-width:44px;text-align:right;font-weight:700;color:var(--primary);font-size:.9rem}
.hint{font-size:.76rem;color:var(--muted);margin-top:3px}
.diag-box{background:#0f172a;border:1px solid var(--border);border-radius:8px;padding:9px 11px;font-size:.82rem;margin-top:8px;display:none;word-break:break-all}
.gpio-bar{display:flex;flex-wrap:wrap;gap:6px;margin-top:6px}
.gpio-pill{font-size:.76rem;padding:3px 8px;border-radius:6px;background:#0f172a;border:1px solid var(--border);font-family:monospace}
.gpio-pill.hi{border-color:var(--ok);color:var(--ok)}
.toast{position:fixed;bottom:18px;left:50%;transform:translateX(-50%);background:#0284c7;color:#fff;padding:10px 20px;border-radius:99px;font-size:.9rem;font-weight:600;box-shadow:0 8px 24px rgba(0,0,0,.45);display:none;z-index:99}
progress{width:100%;height:12px;border-radius:6px;margin-top:8px;display:none}
details{margin-top:8px;border-top:1px dashed var(--border);padding-top:8px}
summary{cursor:pointer;font-size:.84rem;color:var(--primary);font-weight:600;user-select:none}
</style>
</head>
<body>
<h1>
  <span>RouterMonitor 控制台 <small style="font-size:.75rem;color:var(--muted)">v2.1</small></span>
  <span id="st_badge" class="badge">加载中...</span>
</h1>

<div class="card">
  <h2>
    <span>实时运行状态</span>
    <div style="display:flex;gap:6px">
      <button class="btn sec" type="button" onclick="remoteNextPage()" style="padding:4px 10px;font-size:.78rem">远程切屏翻页</button>
      <button class="btn sec" type="button" onclick="loadStatus()" style="padding:4px 10px;font-size:.78rem">刷新</button>
    </div>
  </h2>
  <div class="status-grid">
    <div class="stat"><div class="k">系统时间 / 页面</div><div class="v" id="st_time">--:--</div></div>
    <div class="stat"><div class="k">当前屏幕亮度</div><div class="v" id="st_bright">--%</div></div>
    <div class="stat"><div class="k">CPU / 温度</div><div class="v" id="st_cpu">--% / --°C</div></div>
    <div class="stat"><div class="k">内存占用</div><div class="v" id="st_mem">--%</div></div>
    <div class="stat"><div class="k">下行 / 上行</div><div class="v" id="st_net">-- / --</div></div>
    <div class="stat"><div class="k">连接诊断 / 内存</div><div class="v" id="st_diag">--</div></div>
  </div>
</div>

<form id="cfgForm" onsubmit="saveCfg(event)">
  <div class="card">
    <h2><span>1. Wi-Fi 网络配置</span><button class="btn sec" type="button" onclick="scanWifi()" id="btnWifiScan" style="padding:4px 10px;font-size:.78rem">扫描附近 Wi-Fi</button></h2>
    <div class="row">
      <div class="field">
        <label>Wi-Fi 名称 (SSID)</label>
        <div class="inline-group">
          <input type="text" id="wifi_ssid" placeholder="输入或扫描选择 Wi-Fi">
          <select id="wifi_select" style="display:none;max-width:140px" onchange="if(this.value)document.getElementById('wifi_ssid').value=this.value"></select>
        </div>
      </div>
      <div class="field">
        <label>Wi-Fi 密码</label>
        <input type="password" id="wifi_pass" placeholder="Wi-Fi 密码 (无密码可留空)">
      </div>
    </div>
    <details>
      <summary>高级网络选项：自定义静态 IP / 旁路由网关 (可选)</summary>
      <div class="switch-row" style="margin-top:8px">
        <label>启用静态 IP 与自定义网关</label>
        <input type="checkbox" id="use_static_ip" style="width:17px;height:17px;accent-color:var(--primary)">
      </div>
      <div class="row">
        <div class="field"><label>静态 IP 地址</label><input type="text" id="static_ip" placeholder="例如 192.168.1.103"></div>
        <div class="field"><label>默认网关 (可填旁路由IP)</label><input type="text" id="static_gw" placeholder="例如 192.168.1.1"></div>
      </div>
      <div class="row">
        <div class="field"><label>子网掩码</label><input type="text" id="static_mask" value="255.255.255.0"></div>
        <div class="field"><label>DNS 服务器</label><input type="text" id="static_dns" value="223.5.5.5"></div>
      </div>
    </details>
  </div>

  <div class="card">
    <h2>
      <span>2. 软路由 NetData 数据源</span>
      <div style="display:flex;gap:6px">
        <button class="btn warn" type="button" onclick="testNetData()" id="btnTestNd" style="padding:4px 10px;font-size:.78rem">测试连接诊断</button>
        <button class="btn sec" type="button" onclick="scanCharts()" id="btnChartScan" style="padding:4px 10px;font-size:.78rem">自动扫描接口</button>
      </div>
    </h2>
    <div class="row">
      <div class="field">
        <label>软路由 IP / 域名 (支持直接粘贴完整浏览器 URL)</label>
        <input type="text" id="netdata_host" placeholder="如 10.246.239.183 或直接粘贴URL" onblur="cleanHostUrl('netdata_host','netdata_port')" required>
      </div>
      <div class="field">
        <label>NetData 端口</label>
        <input type="number" id="netdata_port" min="1" max="65535" value="19999" required>
      </div>
    </div>
    <div id="nd_diag_box" class="diag-box"></div>

    <details style="margin-bottom:10px">
      <summary>跨网段 / 异地组网 (EasyTier / Clash) 局域网 HTTP 代理转发 (直连不通时可填)</summary>
      <div class="row" style="margin-top:8px">
        <div class="field">
          <label>局域网 HTTP 代理 IP (留空代表直连)</label>
          <input type="text" id="proxy_host" placeholder="例如 192.168.1.101 (留空直连)" onblur="cleanHostUrl('proxy_host','proxy_port')">
        </div>
        <div class="field">
          <label>代理端口</label>
          <input type="number" id="proxy_port" min="0" max="65535" value="7890">
        </div>
      </div>
      <div class="hint">提示：若监控的是异地 EasyTier/ZeroTier 地址，而当前路由器无该路由，可填入开着代理的电脑/旁路由 IP 与端口(如 7890)。上级路由直连请留空。</div>
    </details>

    <div class="field">
      <label>监控网卡 Chart ID</label>
      <div class="inline-group">
        <input type="text" id="net_chart" placeholder="例如 net.wan 或 net.br-lan" required>
        <select id="net_chart_sel" style="display:none;max-width:170px" onchange="onPickNetChart(this.value)"></select>
      </div>
    </div>

    <div class="row">
      <div class="field">
        <label>上下行方向映射</label>
        <select id="swap_up_down">
          <option value="0">WAN 外网口模式 (received=下行, sent=上行)</option>
          <option value="1">LAN 内网桥接模式 (sent=下行, received=上行)</option>
        </select>
      </div>
      <div class="field">
        <label>网速显示单位</label>
        <select id="speed_unit_bytes">
          <option value="0">带宽比特率 (Kbps / Mbps)</option>
          <option value="1">传输字节率 (KB/s / MB/s)</option>
        </select>
      </div>
    </div>

    <div class="field" style="margin-top:10px">
      <label>温度传感器 Chart ID</label>
      <div class="inline-group">
        <input type="text" id="temp_chart" placeholder="例如 sensors.cpu_thermal-virtual-0_temperature">
        <select id="temp_chart_sel" style="display:none;max-width:190px" onchange="if(this.value)document.getElementById('temp_chart').value=this.value"></select>
      </div>
    </div>

    <div class="row">
      <div class="field">
        <label>内存占用计算方式</label>
        <select id="mem_mode" onchange="toggleRamInput()">
          <option value="0">自动总内存 - system.ram (used/total 推荐)</option>
          <option value="1">自动总内存 - mem.available (1 - avail/total)</option>
          <option value="2">手动指定总内存 - mem.available</option>
        </select>
      </div>
      <div class="field" id="ram_manual_box">
        <label>手动总内存大小 (MiB)</label>
        <input type="number" id="total_ram_mb" min="64" max="65536" value="1024">
      </div>
    </div>

    <div class="row" style="margin-top:10px">
      <div class="field"><label>高温变色阈值 (°C)</label><input type="number" id="temp_warn" min="30" max="120" value="75"></div>
      <div class="field"><label>数据刷新周期 (毫秒)</label><input type="number" id="refresh_ms" min="500" max="10000" step="100" value="1000"></div>
    </div>
  </div>

  <div class="card">
    <h2>
      <span>3. 屏幕背光极亮驱动与动态亮度</span>
      <div style="display:flex;gap:6px">
        <button class="btn warn" type="button" onclick="testBlPin()" style="padding:4px 10px;font-size:.78rem">测试高低电平极亮</button>
        <button class="btn sec" type="button" onclick="sweepBlPins()" style="padding:4px 10px;font-size:.78rem">轮询找背光脚</button>
      </div>
    </h2>
    <div class="row">
      <div class="field">
        <label>背光控制引脚 (BL GPIO)</label>
        <select id="bl_pin">
          <option value="5">GPIO 5 (D1 - SD2 标准默认)</option>
          <option value="4">GPIO 4 (D2 - 部分改版背光脚)</option>
          <option value="12">GPIO 12 (D6)</option>
          <option value="16">GPIO 16 (D0 - 部分改版背光脚)</option>
          <option value="15">GPIO 15 (D8)</option>
        </select>
      </div>
      <div class="field">
        <label>背光极性 (若100%反而不亮请切换此项!)</label>
        <select id="bl_invert">
          <option value="1">低电平最亮 (LOW = 100% 满功率)</option>
          <option value="0">高电平最亮 (HIGH = 100% 满功率)</option>
        </select>
      </div>
    </div>
    <div class="hint" style="margin-bottom:10px">提示：如果之前调到 100% 依然偏暗，点右上角「测试高低电平极亮」或「轮询找背光脚」观察屏幕哪一下最亮，即可确定你的无CH340板子真实的背光引脚和极性！</div>

    <div class="row">
      <div class="field">
        <label>屏幕旋转角度</label>
        <select id="rotation">
          <option value="0">0° (默认正向)</option>
          <option value="1">90° (顺时针)</option>
          <option value="2">180° (倒置)</option>
          <option value="3">270° (逆时针)</option>
        </select>
      </div>
      <div class="field">
        <label>NTP 授时服务器</label>
        <input type="text" id="ntp_server" value="ntp.aliyun.com">
      </div>
    </div>

    <div class="switch-row" style="margin-top:6px">
      <label style="color:var(--text);font-weight:600;font-size:.9rem">启用按时间自动调节屏幕亮度</label>
      <input type="checkbox" id="auto_bright" style="width:18px;height:18px;accent-color:var(--primary)">
    </div>

    <div class="field">
      <label>白天满血亮度 (100% = 纯直流满电流输出，无任何 PWM 损耗)</label>
      <div class="range-wrap">
        <input type="range" id="day_bright" min="0" max="100" value="100" oninput="previewBright(this.value,'day_val')">
        <span class="range-val" id="day_val">100%</span>
      </div>
    </div>

    <div class="field">
      <label>夜间变暗亮度 (0% = 彻底关闭背光，轻触顶部可临时唤醒 30 秒)</label>
      <div class="range-wrap">
        <input type="range" id="night_bright" min="0" max="100" value="8" oninput="previewBright(this.value,'night_val')">
        <span class="range-val" id="night_val">8%</span>
      </div>
    </div>

    <div class="row">
      <div class="field"><label>早上恢复变亮时间</label><input type="time" id="wake_time" value="06:00" required></div>
      <div class="field"><label>平时晚上变暗时间</label><input type="time" id="weekday_dim_time" value="22:30" required></div>
    </div>
    <div class="row" style="margin-top:10px">
      <div class="field"><label>周末 / 晚睡夜变暗时间</label><input type="time" id="weekend_dim_time" value="23:30" required></div>
      <div class="field"><label>自动轮播切页间隔 (秒，0=关闭)</label><input type="number" id="carousel_sec" min="0" max="600" value="0"></div>
    </div>

    <div class="field" style="margin-top:10px">
      <label>适用“周末 / 晚睡夜变暗时间”的夜晚</label>
      <div class="days">
        <label class="day-chip"><input type="checkbox" class="ln_chk" value="1">周一晚</label>
        <label class="day-chip"><input type="checkbox" class="ln_chk" value="2">周二晚</label>
        <label class="day-chip"><input type="checkbox" class="ln_chk" value="3">周三晚</label>
        <label class="day-chip"><input type="checkbox" class="ln_chk" value="4">周四晚</label>
        <label class="day-chip"><input type="checkbox" class="ln_chk" value="5" checked>周五晚</label>
        <label class="day-chip"><input type="checkbox" class="ln_chk" value="6" checked>周六晚</label>
        <label class="day-chip"><input type="checkbox" class="ln_chk" value="0">周日晚</label>
      </div>
    </div>
  </div>

  <div class="card">
    <h2>
      <span>4. 顶部电容触摸按键与四页面交互</span>
      <button class="btn warn" type="button" onclick="startTouchDetect()" id="btnTouchDet" style="padding:4px 10px;font-size:.78rem">免拆机一键触摸识别引脚</button>
    </h2>
    <div id="touch_det_box" class="diag-box" style="display:block;margin-bottom:10px">
      <div id="touch_det_msg" style="color:var(--muted)">点击右上角「免拆机一键触摸识别引脚」，然后用手指摸一下小电视顶部电容片即可自动识别！</div>
      <div class="gpio-bar" id="gpio_live_bar"></div>
    </div>

    <div class="row">
      <div class="field">
        <label>触摸信号引脚 (Touch GPIO)</label>
        <select id="touch_pin">
          <option value="-1">未启用 (请点击右上角自动识别)</option>
          <option value="4">GPIO 4 (D2)</option>
          <option value="12">GPIO 12 (D6)</option>
          <option value="16">GPIO 16 (D0)</option>
          <option value="15">GPIO 15 (D8)</option>
          <option value="5">GPIO 5 (D1 - 仅当背光非D1时可用)</option>
          <option value="17">A0 (模拟ADC引脚)</option>
        </select>
      </div>
      <div class="field">
        <label>触摸有效电平 & 内部上拉</label>
        <div class="inline-group">
          <select id="touch_active_high">
            <option value="1">高电平触发 (TTP223 触摸芯片默认)</option>
            <option value="0">低电平触发 (接地弹片/反向输出)</option>
          </select>
          <select id="touch_pullup" style="max-width:130px">
            <option value="0">无内部上拉</option>
            <option value="1">开启上拉</option>
          </select>
        </div>
      </div>
    </div>

    <div class="row">
      <div class="field">
        <label>轻触单击动作 (松手即刻触发)</label>
        <select id="tap_action">
          <option value="0">切换画面 (监控 / 大时钟 / 网速 / 详情)</option>
          <option value="1">循环切换屏幕亮度档位 (100%/50%/8%/息屏/自动)</option>
          <option value="2">立即刷新软路由数据</option>
          <option value="3">开启 / 关闭页面自动轮播 (15秒)</option>
          <option value="4">无功能 (不响应单击)</option>
        </select>
      </div>
      <div class="field">
        <label>长按约 1 秒动作</label>
        <select id="hold_action">
          <option value="1">循环切换屏幕亮度档位 (100%/50%/8%/息屏/自动)</option>
          <option value="3">开启 / 关闭页面自动轮播 (15秒)</option>
          <option value="2">立即刷新软路由数据</option>
          <option value="0">切换画面 (监控 / 大时钟 / 网速 / 详情)</option>
          <option value="4">无功能 (不响应长按)</option>
        </select>
      </div>
    </div>

    <div class="field">
      <label>超长按 6 秒动作 (建议保持“无功能”以防电容片受干扰误触)</label>
      <select id="super_hold_action">
        <option value="4">无功能 (防误触，推荐)</option>
        <option value="5">强制进入 AP 配网热点</option>
        <option value="6">重启设备</option>
      </select>
    </div>
  </div>

  <button class="btn block" type="submit">保存所有配置并立即生效</button>
</form>

<div class="card" style="margin-top:14px">
  <h2><span>5. 免拆机无线固件升级 (Web OTA)</span></h2>
  <div class="field">
    <label>选择 PlatformIO 编译生成的 <code>firmware.bin</code> 上传即可无线升级：</label>
    <div class="inline-group" style="margin-top:6px">
      <input type="file" id="ota_file" accept=".bin" style="padding:5px">
      <button class="btn" type="button" onclick="uploadOTA()" id="btnOta">上传并刷机</button>
    </div>
    <progress id="ota_prog" value="0" max="100"></progress>
    <div class="hint" id="ota_msg">提示：刷机期间请勿断电，完成后设备自动重启，配置不会丢失。</div>
  </div>
  <div style="margin-top:12px;display:flex;justify-content:flex-end">
    <button class="btn danger" type="button" onclick="rebootDev()">重启设备</button>
  </div>
</div>

<div class="toast" id="toast"></div>

<script>
const WDAYS=['周日','周一','周二','周三','周四','周五','周六'];
const PNAMES=['综合监控','大屏时钟','网速专注','系统详情'];
let previewTimer=null;
let detectTimer=null;

function showToast(msg,isErr){
  const t=document.getElementById('toast');
  t.textContent=msg;
  t.style.background=isErr?'#ef4444':'#0284c7';
  t.style.display='block';
  setTimeout(()=>{t.style.display='none';},3400);
}

function cleanHostUrl(hostId,portId){
  let v=document.getElementById(hostId).value.trim();
  if(!v)return;
  v=v.replace(/^https?:\/\//i,'');
  v=v.split('/')[0].split('#')[0].split('?')[0];
  if(v.indexOf(':')>=0){
    const parts=v.split(':');
    v=parts[0];
    const p=parseInt(parts[1],10);
    if(p>0&&p<=65535&&portId)document.getElementById(portId).value=p;
  }
  document.getElementById(hostId).value=v.trim();
}

function toggleRamInput(){
  const m=document.getElementById('mem_mode').value;
  document.getElementById('ram_manual_box').style.opacity=(m==='2')?'1':'0.45';
}

function onPickNetChart(v){
  if(!v)return;
  document.getElementById('net_chart').value=v;
  if(v.indexOf('br-lan')>=0||v.indexOf('br_lan')>=0)document.getElementById('swap_up_down').value='1';
  else if(v.indexOf('wan')>=0)document.getElementById('swap_up_down').value='0';
}

function previewBright(val,spanId){
  document.getElementById(spanId).textContent=val+'%';
  clearTimeout(previewTimer);
  previewTimer=setTimeout(()=>{
    const pin=document.getElementById('bl_pin').value;
    const inv=document.getElementById('bl_invert').value;
    fetch('/api/preview-bright?val='+val+'&pin='+pin+'&inv='+inv).catch(()=>{});
  },100);
}

async function remoteNextPage(){
  await fetch('/api/switch-page',{method:'POST'});
  showToast('已切换小电视显示画面');
  loadStatus();
}

async function testBlPin(){
  const pin=document.getElementById('bl_pin').value;
  showToast('正在测试 GPIO'+pin+'：先低电平1.2秒，再高电平1.2秒，请观察屏幕哪一下最亮！');
  await fetch('/api/bl-test?pin='+pin);
}

async function sweepBlPins(){
  showToast('正在依次点亮 GPIO 5 -> 4 -> 12 -> 16，请留意屏幕在哪一步突然变最亮！');
  const r=await fetch('/api/bl-sweep');
  const d=await r.json();
  showToast(d.msg||'轮询测试结束');
}

async function testNetData(){
  cleanHostUrl('netdata_host','netdata_port');
  cleanHostUrl('proxy_host','proxy_port');
  const btn=document.getElementById('btnTestNd');
  const box=document.getElementById('nd_diag_box');
  btn.textContent='诊断中...';btn.disabled=true;
  box.style.display='block';box.style.color='var(--muted)';
  box.textContent='正在从设备发起 TCP / HTTP/1.0 连接测试...';
  try{
    const qs='host='+encodeURIComponent(document.getElementById('netdata_host').value)+
             '&port='+encodeURIComponent(document.getElementById('netdata_port').value)+
             '&phost='+encodeURIComponent(document.getElementById('proxy_host').value)+
             '&pport='+encodeURIComponent(document.getElementById('proxy_port').value);
    const r=await fetch('/api/test-netdata?'+qs);
    const d=await r.json();
    box.style.color=d.ok?'var(--ok)':'#fca5a5';
    box.textContent=(d.ok?'✅ ':'❌ ')+d.msg+' [本机:'+d.local_ip+' 网关:'+d.gateway_ip+']';
  }catch(e){
    box.style.color='#fca5a5';box.textContent='诊断请求超时';
  }
  btn.textContent='测试连接诊断';btn.disabled=false;
}

async function startTouchDetect(){
  const pull=document.getElementById('touch_pullup').value;
  await fetch('/api/touch-detect-start?pullup='+pull,{method:'POST'});
  const msg=document.getElementById('touch_det_msg');
  msg.style.color='var(--warn)';
  msg.textContent='👉 请在 15 秒内用手指轻触小电视顶部的电容感应区...';
  clearInterval(detectTimer);
  detectTimer=setInterval(async()=>{
    try{
      const r=await fetch('/api/touch-detect-poll');
      const d=await r.json();
      renderGpioBar(d.pins,d.a0);
      if(d.found){
        clearInterval(detectTimer);
        document.getElementById('touch_pin').value=String(d.pin);
        document.getElementById('touch_active_high').value=d.active_high?'1':'0';
        msg.style.color='var(--ok)';
        const pname=(d.pin===17)?'A0':('GPIO '+d.pin);
        msg.textContent='🎉 已成功捕获触摸引脚：'+pname+' ('+(d.active_high?'高电平触发':'低电平触发')+')！请点击下方「保存所有配置」生效。';
        showToast('识别成功: '+pname);
      }else if(!d.active){
        clearInterval(detectTimer);
        msg.style.color='#fca5a5';
        msg.textContent='未检测到电平跳变。可尝试将右侧「无内部上拉」切换为「开启上拉」后再点一次识别。';
      }
    }catch(e){}
  },280);
}

function renderGpioBar(pins,a0){
  if(!pins)return;
  const bar=document.getElementById('gpio_live_bar');
  let html='';
  pins.forEach(p=>{
    html+='<span class="gpio-pill '+(p.v?'hi':'')+'">GPIO'+p.g+':'+p.v+'</span>';
  });
  html+='<span class="gpio-pill">A0:'+a0+'</span>';
  bar.innerHTML=html;
}

async function loadStatus(){
  try{
    const r=await fetch('/api/status');
    const d=await r.json();
    const b=document.getElementById('st_badge');
    if(d.ap_mode){
      b.textContent='AP 配网热点模式';b.className='badge warn';
    }else if(d.netdata_online){
      b.textContent='软路由在线 ('+d.ip+')';b.className='badge ok';
    }else{
      b.textContent='Wi-Fi已连 / NetData未通';b.className='badge warn';
    }
    const tstr=d.time_synced?(d.time_str+' '+WDAYS[d.wday]):'NTP同步中';
    document.getElementById('st_time').textContent=tstr+' · '+(PNAMES[d.page]||('页'+d.page));
    document.getElementById('st_bright').textContent=d.bright_pct+'% ('+(d.manual_bright>=0?'手动锁定':(d.night_mode?'夜间变暗':'日间常规'))+')';
    document.getElementById('st_cpu').textContent=d.cpu.toFixed(1)+'% / '+d.temp.toFixed(1)+'°C';
    document.getElementById('st_mem').textContent=d.mem.toFixed(0)+'%'+(d.ram_mb>0?' ('+Math.round(d.ram_mb)+'M)':'');
    document.getElementById('st_net').textContent=d.down_str+' / '+d.up_str;
    document.getElementById('st_diag').textContent=d.last_err+' · '+(d.heap/1024).toFixed(1)+'KB';
    if(d.pins)renderGpioBar(d.pins,d.a0);
  }catch(e){}
}

async function loadConfig(){
  try{
    const r=await fetch('/api/config');
    const c=await r.json();
    document.getElementById('wifi_ssid').value=c.wifi_ssid||'';
    document.getElementById('wifi_pass').value=c.wifi_pass||'';
    document.getElementById('use_static_ip').checked=!!c.use_static_ip;
    document.getElementById('static_ip').value=c.static_ip||'';
    document.getElementById('static_gw').value=c.static_gw||'';
    document.getElementById('static_mask').value=c.static_mask||'255.255.255.0';
    document.getElementById('static_dns').value=c.static_dns||'223.5.5.5';

    document.getElementById('netdata_host').value=c.netdata_host||'';
    document.getElementById('netdata_port').value=c.netdata_port||19999;
    document.getElementById('proxy_host').value=c.proxy_host||'';
    document.getElementById('proxy_port').value=c.proxy_port||7890;
    document.getElementById('net_chart').value=c.net_chart||'net.wan';
    document.getElementById('swap_up_down').value=c.swap_up_down?'1':'0';
    document.getElementById('speed_unit_bytes').value=c.speed_unit_bytes?'1':'0';
    document.getElementById('temp_chart').value=c.temp_chart||'';
    document.getElementById('mem_mode').value=String(c.mem_mode??0);
    document.getElementById('total_ram_mb').value=c.total_ram_mb||1024;
    document.getElementById('temp_warn').value=c.temp_warn||75;
    document.getElementById('refresh_ms').value=c.refresh_ms||1000;

    document.getElementById('rotation').value=String(c.rotation??0);
    document.getElementById('bl_pin').value=String(c.bl_pin??5);
    document.getElementById('bl_invert').value=c.bl_invert?'1':'0';
    document.getElementById('auto_bright').checked=!!c.auto_bright;
    document.getElementById('day_bright').value=c.day_bright??100;
    document.getElementById('day_val').textContent=(c.day_bright??100)+'%';
    document.getElementById('night_bright').value=c.night_bright??8;
    document.getElementById('night_val').textContent=(c.night_bright??8)+'%';
    document.getElementById('wake_time').value=c.wake_time||'06:00';
    document.getElementById('weekday_dim_time').value=c.weekday_dim_time||'22:30';
    document.getElementById('weekend_dim_time').value=c.weekend_dim_time||'23:30';
    document.getElementById('ntp_server').value=c.ntp_server||'ntp.aliyun.com';
    document.getElementById('carousel_sec').value=c.carousel_sec??0;

    document.getElementById('touch_pin').value=String(c.touch_pin??-1);
    document.getElementById('touch_active_high').value=c.touch_active_high?'1':'0';
    document.getElementById('touch_pullup').value=c.touch_pullup?'1':'0';
    document.getElementById('tap_action').value=String(c.tap_action??0);
    document.getElementById('hold_action').value=String(c.hold_action??1);
    document.getElementById('super_hold_action').value=String(c.super_hold_action??4);

    const mask=c.late_nights_mask??96;
    document.querySelectorAll('.ln_chk').forEach(el=>{
      const bit=parseInt(el.value,10);
      el.checked=((mask&(1<<bit))!==0);
    });
    toggleRamInput();
  }catch(e){showToast('读取配置失败',true);}
}

async function saveCfg(ev){
  ev.preventDefault();
  cleanHostUrl('netdata_host','netdata_port');
  cleanHostUrl('proxy_host','proxy_port');
  let mask=0;
  document.querySelectorAll('.ln_chk').forEach(el=>{
    if(el.checked)mask|=(1<<parseInt(el.value,10));
  });
  const payload={
    wifi_ssid:document.getElementById('wifi_ssid').value.trim(),
    wifi_pass:document.getElementById('wifi_pass').value,
    use_static_ip:document.getElementById('use_static_ip').checked,
    static_ip:document.getElementById('static_ip').value.trim(),
    static_gw:document.getElementById('static_gw').value.trim(),
    static_mask:document.getElementById('static_mask').value.trim(),
    static_dns:document.getElementById('static_dns').value.trim(),

    netdata_host:document.getElementById('netdata_host').value.trim(),
    netdata_port:parseInt(document.getElementById('netdata_port').value,10)||19999,
    proxy_host:document.getElementById('proxy_host').value.trim(),
    proxy_port:parseInt(document.getElementById('proxy_port').value,10)||0,
    net_chart:document.getElementById('net_chart').value.trim(),
    swap_up_down:document.getElementById('swap_up_down').value==='1',
    speed_unit_bytes:document.getElementById('speed_unit_bytes').value==='1',
    temp_chart:document.getElementById('temp_chart').value.trim(),
    mem_mode:parseInt(document.getElementById('mem_mode').value,10)||0,
    total_ram_mb:parseInt(document.getElementById('total_ram_mb').value,10)||1024,
    temp_warn:parseInt(document.getElementById('temp_warn').value,10)||75,
    refresh_ms:parseInt(document.getElementById('refresh_ms').value,10)||1000,

    rotation:parseInt(document.getElementById('rotation').value,10)||0,
    bl_pin:parseInt(document.getElementById('bl_pin').value,10)||5,
    bl_invert:document.getElementById('bl_invert').value==='1',
    auto_bright:document.getElementById('auto_bright').checked,
    day_bright:parseInt(document.getElementById('day_bright').value,10),
    night_bright:parseInt(document.getElementById('night_bright').value,10),
    wake_time:document.getElementById('wake_time').value,
    weekday_dim_time:document.getElementById('weekday_dim_time').value,
    weekend_dim_time:document.getElementById('weekend_dim_time').value,
    late_nights_mask:mask,
    ntp_server:document.getElementById('ntp_server').value.trim()||'ntp.aliyun.com',
    carousel_sec:parseInt(document.getElementById('carousel_sec').value,10)||0,

    touch_pin:parseInt(document.getElementById('touch_pin').value,10),
    touch_active_high:document.getElementById('touch_active_high').value==='1',
    touch_pullup:document.getElementById('touch_pullup').value==='1',
    tap_action:parseInt(document.getElementById('tap_action').value,10),
    hold_action:parseInt(document.getElementById('hold_action').value,10),
    super_hold_action:parseInt(document.getElementById('super_hold_action').value,10)
  };
  try{
    const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(payload)});
    const d=await r.json();
    showToast(d.msg||'配置已保存并立即生效！',!d.ok);
    setTimeout(loadStatus,1000);
  }catch(e){showToast('保存请求中断，若修改了网络请连接新IP访问',true);}
}

async function scanWifi(){
  const btn=document.getElementById('btnWifiScan');
  btn.textContent='扫描中...';btn.disabled=true;
  try{
    const r=await fetch('/api/wifi-scan');
    const list=await r.json();
    const sel=document.getElementById('wifi_select');
    sel.innerHTML='<option value="">选择Wi-Fi...</option>';
    list.forEach(item=>{
      const o=document.createElement('option');
      o.value=item.ssid;
      o.textContent=item.ssid+' ('+item.rssi+'dBm)';
      sel.appendChild(o);
    });
    sel.style.display='block';
    showToast('发现 '+list.length+' 个 Wi-Fi 网络');
  }catch(e){showToast('扫描失败',true);}
  btn.textContent='扫描附近 Wi-Fi';btn.disabled=false;
}

async function scanCharts(){
  cleanHostUrl('netdata_host','netdata_port');
  cleanHostUrl('proxy_host','proxy_port');
  const btn=document.getElementById('btnChartScan');
  const host=document.getElementById('netdata_host').value.trim();
  const port=document.getElementById('netdata_port').value.trim();
  const phost=document.getElementById('proxy_host').value.trim();
  const pport=document.getElementById('proxy_port').value.trim();
  btn.textContent='正在扫描...';btn.disabled=true;
  try{
    const r=await fetch('/api/scan-charts?host='+encodeURIComponent(host)+'&port='+encodeURIComponent(port)+'&phost='+encodeURIComponent(phost)+'&pport='+encodeURIComponent(pport));
    const d=await r.json();
    if(!d.ok){showToast(d.msg||'扫描失败',true);}
    else{
      const ns=document.getElementById('net_chart_sel');
      ns.innerHTML='<option value="">选择网卡...</option>';
      d.net.forEach(x=>{const o=document.createElement('option');o.value=x;o.textContent=x;ns.appendChild(o);});
      ns.style.display='block';

      const ts=document.getElementById('temp_chart_sel');
      ts.innerHTML='<option value="">选择温度源...</option>';
      d.temp.forEach(x=>{const o=document.createElement('option');o.value=x;o.textContent=x;ts.appendChild(o);});
      ts.style.display='block';
      showToast('扫描成功：'+d.net.length+' 个网卡，'+d.temp.length+' 个传感器');
    }
  }catch(e){showToast('请求软路由超时',true);}
  btn.textContent='自动扫描接口';btn.disabled=false;
}

function uploadOTA(){
  const f=document.getElementById('ota_file').files[0];
  if(!f){showToast('请先选择 firmware.bin 文件',true);return;}
  const prog=document.getElementById('ota_prog');
  const msg=document.getElementById('ota_msg');
  const btn=document.getElementById('btnOta');
  prog.style.display='block';prog.value=0;btn.disabled=true;
  msg.textContent='正在上传固件，请勿断电...';

  const fd=new FormData();
  fd.append('update',f,f.name);
  const xhr=new XMLHttpRequest();
  xhr.open('POST','/update',true);
  xhr.upload.onprogress=function(e){
    if(e.lengthComputable){
      const p=Math.round((e.loaded/e.total)*100);
      prog.value=p;
      msg.textContent='正在无线写入闪存: '+p+'%';
    }
  };
  xhr.onload=function(){
    btn.disabled=false;
    if(xhr.status===200&&xhr.responseText.indexOf('FAIL')<0){
      prog.value=100;
      msg.textContent='固件升级成功！设备正在重启，约 10 秒后自动刷新页面...';
      showToast('无线刷机成功，正在重启！');
      setTimeout(()=>location.reload(),10000);
    }else{
      msg.textContent='升级失败: '+xhr.responseText;
      showToast('固件刷入失败',true);
    }
  };
  xhr.onerror=function(){
    btn.disabled=false;
    msg.textContent='设备正在重启，请稍候刷新页面确认...';
    setTimeout(()=>location.reload(),10000);
  };
  xhr.send(fd);
}

async function rebootDev(){
  if(!confirm('确定要重启 RouterMonitor 吗？'))return;
  fetch('/api/reboot',{method:'POST'}).catch(()=>{});
  showToast('正在重启设备...');
  setTimeout(()=>location.reload(),8000);
}

loadConfig();
loadStatus();
setInterval(loadStatus,3000);
</script>
</body>
</html>
)rawliteral";

inline String formatSpeedString(double kbps) {
    double val = g_cfg.speed_unit_bytes ? (kbps / 8.0) : kbps;
    const char *u_low = g_cfg.speed_unit_bytes ? "KB/s" : "Kbps";
    const char *u_high = g_cfg.speed_unit_bytes ? "MB/s" : "Mbps";
    char buf[24];
    if (val >= 1024.0) {
        snprintf(buf, sizeof(buf), "%.1f %s", val / 1024.0, u_high);
    } else {
        snprintf(buf, sizeof(buf), "%.0f %s", val, u_low);
    }
    return String(buf);
}

inline void appendGpioStatesJson(JsonDocument &doc) {
    JsonArray arr = doc.createNestedArray("pins");
    const uint8_t show_pins[5] = { 4, 12, 16, 15, 5 };
    for (int i = 0; i < 5; i++) {
        uint8_t p = show_pins[i];
        JsonObject o = arr.createNestedObject();
        o["g"] = p;
        o["v"] = (p == g_cfg.bl_pin) ? -1 : digitalRead(p);
    }
    doc["a0"] = analogRead(A0);
}

// 彻底修复 AP 配网模式下的 DHCP 自动分配 IP
inline void enterAPConfigMode() {
    g_ap_mode = true;
    g_dns_server.stop();

    WiFi.persistent(false);
    WiFi.disconnect(true); // 停止失败的 STA 信道跳频，保证手机秒连且不丢 DHCP 报文
    delay(80);

    WiFi.mode(WIFI_AP);
    delay(50);

    IPAddress ap_ip(192, 168, 4, 1);
    IPAddress gateway(192, 168, 4, 1);
    IPAddress subnet(255, 255, 255, 0);

    // 显式调用 softAPConfig 初始化 DHCP 地址池 (192.168.4.100~200) 及网关选项
    WiFi.softAPConfig(ap_ip, gateway, subnet);
    WiFi.softAP("RouterMonitor", "", 6, 0, 4);

    auto &dhcps = WiFi.softAPDhcpServer();
    dhcps.setRouter(true);
    if (!dhcps.isRunning()) {
        dhcps.begin();
    }

    delay(50);
    g_dns_server.setErrorReplyCode(DNSReplyCode::NoError);
    g_dns_server.start(53, "*", ap_ip);
}

inline void exitAPConfigMode() {
    if (g_ap_mode) {
        g_dns_server.stop();
        WiFi.softAPdisconnect(true);
        g_ap_mode = false;
    }
    WiFi.mode(WIFI_STA);
}

inline void startWebPortal() {
    g_server.on("/", HTTP_GET, []() {
        g_server.send_P(200, PSTR("text/html; charset=utf-8"), WEB_INDEX_HTML);
    });

    g_server.onNotFound([]() {
        if (g_ap_mode) {
            g_server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
            g_server.send(302, "text/plain", "");
        } else {
            g_server.send(404, "text/plain", "Not Found");
        }
    });

    g_server.on("/api/status", HTTP_GET, []() {
        StaticJsonDocument<768> doc;
        doc["ap_mode"] = g_ap_mode;
        doc["ip"] = g_ap_mode ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
        doc["gw"] = WiFi.gatewayIP().toString();
        doc["netdata_online"] = g_metrics.online;
        doc["last_err"] = g_metrics.last_err;
        doc["cpu"] = g_metrics.cpu_pct;
        doc["mem"] = g_metrics.mem_pct;
        doc["ram_mb"] = g_metrics.detected_ram_mb;
        doc["temp"] = g_metrics.temp_c;
        doc["down_str"] = formatSpeedString(g_metrics.down_kbps);
        doc["up_str"] = formatSpeedString(g_metrics.up_kbps);
        doc["bright_pct"] = g_current_bright_pct;
        doc["manual_bright"] = g_manual_bright_override;
        doc["night_mode"] = g_is_night_mode;
        doc["page"] = g_current_page_idx;
        doc["touch_cnt"] = g_total_touch_count;
        doc["heap"] = ESP.getFreeHeap();

        struct tm ti;
        if (isTimeSynced(ti)) {
            doc["time_synced"] = true;
            char tbuf[16];
            snprintf(tbuf, sizeof(tbuf), "%02d:%02d", ti.tm_hour, ti.tm_min);
            doc["time_str"] = tbuf;
            doc["wday"] = ti.tm_wday;
        } else {
            doc["time_synced"] = false;
            doc["time_str"] = "--:--";
            doc["wday"] = 0;
        }
        appendGpioStatesJson(doc);

        String out;
        serializeJson(doc, out);
        g_server.send(200, F("application/json"), out);
    });

    g_server.on("/api/config", HTTP_GET, []() {
        // 堆分配：ESP8266 的 loop/HTTP 处理共用 4KB 栈，避免大 JSON 文档压栈
        DynamicJsonDocument doc(2048);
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
        doc["wake_time"] = minutesToHHMM(g_cfg.wake_min);
        doc["weekday_dim_time"] = minutesToHHMM(g_cfg.weekday_dim_min);
        doc["weekend_dim_time"] = minutesToHHMM(g_cfg.weekend_dim_min);
        doc["late_nights_mask"] = g_cfg.late_nights_mask;
        doc["ntp_server"] = g_cfg.ntp_server;
        doc["carousel_sec"] = g_cfg.carousel_sec;

        doc["touch_pin"] = g_cfg.touch_pin;
        doc["touch_active_high"] = g_cfg.touch_active_high;
        doc["touch_pullup"] = g_cfg.touch_pullup;
        doc["tap_action"] = g_cfg.tap_action;
        doc["hold_action"] = g_cfg.hold_action;
        doc["super_hold_action"] = g_cfg.super_hold_action;

        String out;
        serializeJson(doc, out);
        g_server.send(200, F("application/json"), out);
    });

    g_server.on("/api/config", HTTP_POST, []() {
        if (!g_server.hasArg("plain")) {
            g_server.send(400, "application/json", "{\"ok\":false,\"msg\":\"缺少请求内容\"}");
            return;
        }
        // 堆分配：避免本处理函数与 saveConfig() 的 JSON 文档同时占用 4KB 栈导致重启
        DynamicJsonDocument doc(2048);
        DeserializationError err = deserializeJson(doc, g_server.arg("plain"));
        if (err) {
            g_server.send(400, "application/json", "{\"ok\":false,\"msg\":\"JSON 解析失败\"}");
            return;
        }

        String new_ssid = doc["wifi_ssid"] | "";
        String new_pass = doc["wifi_pass"] | "";
        bool new_static = doc["use_static_ip"] | false;
        String new_sip = doc["static_ip"] | "";
        String new_sgw = doc["static_gw"] | "";

        bool net_changed = (strcmp(new_ssid.c_str(), g_cfg.wifi_ssid) != 0) ||
                           (strcmp(new_pass.c_str(), g_cfg.wifi_pass) != 0) ||
                           (new_static != g_cfg.use_static_ip) ||
                           (new_static && (strcmp(new_sip.c_str(), g_cfg.static_ip) != 0 ||
                                           strcmp(new_sgw.c_str(), g_cfg.static_gw) != 0));

        uint8_t old_rot = g_cfg.rotation;

        strlcpy(g_cfg.wifi_ssid, new_ssid.c_str(), sizeof(g_cfg.wifi_ssid));
        strlcpy(g_cfg.wifi_pass, new_pass.c_str(), sizeof(g_cfg.wifi_pass));
        g_cfg.use_static_ip = new_static;
        strlcpy(g_cfg.static_ip, new_sip.c_str(), sizeof(g_cfg.static_ip));
        strlcpy(g_cfg.static_gw, new_sgw.c_str(), sizeof(g_cfg.static_gw));
        if (doc.containsKey("static_mask")) strlcpy(g_cfg.static_mask, doc["static_mask"] | "255.255.255.0", sizeof(g_cfg.static_mask));
        if (doc.containsKey("static_dns")) strlcpy(g_cfg.static_dns, doc["static_dns"] | "223.5.5.5", sizeof(g_cfg.static_dns));

        g_cfg.netdata_port = doc["netdata_port"] | 19999;
        if (doc.containsKey("netdata_host")) {
            sanitizeHostAndPort(doc["netdata_host"].as<String>(), g_cfg.netdata_port, g_cfg.netdata_host, sizeof(g_cfg.netdata_host));
        }
        g_cfg.proxy_port = doc["proxy_port"] | 0;
        if (doc.containsKey("proxy_host")) {
            sanitizeHostAndPort(doc["proxy_host"].as<String>(), g_cfg.proxy_port, g_cfg.proxy_host, sizeof(g_cfg.proxy_host));
        }

        if (doc.containsKey("net_chart")) strlcpy(g_cfg.net_chart, doc["net_chart"] | "net.wan", sizeof(g_cfg.net_chart));
        g_cfg.swap_up_down = doc["swap_up_down"] | false;
        g_cfg.speed_unit_bytes = doc["speed_unit_bytes"] | false;
        if (doc.containsKey("temp_chart")) strlcpy(g_cfg.temp_chart, doc["temp_chart"] | "", sizeof(g_cfg.temp_chart));
        g_cfg.temp_warn = constrain((int)(doc["temp_warn"] | 75), 30, 120);
        g_cfg.mem_mode = constrain((int)(doc["mem_mode"] | 0), 0, 2);
        g_cfg.total_ram_mb = constrain((int)(doc["total_ram_mb"] | 1024), 32, 65536);
        g_cfg.refresh_ms = constrain((int)(doc["refresh_ms"] | 1000), 500, 10000);

        g_cfg.rotation = (doc["rotation"] | 0) % 4;
        if (doc.containsKey("bl_pin")) g_cfg.bl_pin = doc["bl_pin"].as<uint8_t>();
        if (doc.containsKey("bl_invert")) g_cfg.bl_invert = doc["bl_invert"].as<bool>();
        if (doc.containsKey("auto_bright")) g_cfg.auto_bright = doc["auto_bright"].as<bool>();
        g_cfg.day_bright = constrain((int)(doc["day_bright"] | 100), 0, 100);
        g_cfg.night_bright = constrain((int)(doc["night_bright"] | 8), 0, 100);
        if (doc.containsKey("wake_time")) g_cfg.wake_min = parseHHMMToMinutes(doc["wake_time"].as<String>(), g_cfg.wake_min);
        if (doc.containsKey("weekday_dim_time")) g_cfg.weekday_dim_min = parseHHMMToMinutes(doc["weekday_dim_time"].as<String>(), g_cfg.weekday_dim_min);
        if (doc.containsKey("weekend_dim_time")) g_cfg.weekend_dim_min = parseHHMMToMinutes(doc["weekend_dim_time"].as<String>(), g_cfg.weekend_dim_min);
        if (doc.containsKey("late_nights_mask")) g_cfg.late_nights_mask = doc["late_nights_mask"].as<uint8_t>();
        if (doc.containsKey("ntp_server")) strlcpy(g_cfg.ntp_server, doc["ntp_server"] | "ntp.aliyun.com", sizeof(g_cfg.ntp_server));
        g_cfg.carousel_sec = constrain((int)(doc["carousel_sec"] | 0), 0, 600);

        if (doc.containsKey("touch_pin")) g_cfg.touch_pin = doc["touch_pin"].as<int8_t>();
        if (doc.containsKey("touch_active_high")) g_cfg.touch_active_high = doc["touch_active_high"].as<bool>();
        if (doc.containsKey("touch_pullup")) g_cfg.touch_pullup = doc["touch_pullup"].as<bool>();
        if (doc.containsKey("tap_action")) g_cfg.tap_action = doc["tap_action"].as<uint8_t>();
        if (doc.containsKey("hold_action")) g_cfg.hold_action = doc["hold_action"].as<uint8_t>();
        if (doc.containsKey("super_hold_action")) g_cfg.super_hold_action = doc["super_hold_action"].as<uint8_t>();

        // 新引脚/极性立即生效前，彻底清空旧手势状态，并重置异步长连接立即触发刷新
        resetTouchGestureState();
        g_manual_bright_override = -1;
        g_preview_until_ms = 0;
        g_metrics.detected_ram_mb = 0.0;
        triggerImmediateNetDataPoll(true);

        bool saved = saveConfig();
        setupTimeSync();
        g_current_bright_pct = 255;
        updateDynamicBrightness();

        if (old_rot != g_cfg.rotation) {
            g_need_apply_display = true;
        }
        if ((net_changed || g_ap_mode) && strlen(g_cfg.wifi_ssid) > 0) {
            g_need_wifi_reconnect = true;
        }

        if (saved) {
            g_server.send(200, "application/json",
                          g_need_wifi_reconnect
                              ? "{\"ok\":true,\"msg\":\"配置已保存，正在重新连接 Wi-Fi...\"}"
                              : "{\"ok\":true,\"msg\":\"配置已保存并立即生效！\"}");
        } else {
            g_server.send(500, "application/json", "{\"ok\":false,\"msg\":\"Flash 写入失败\"}");
        }
    });

    // 实时预览亮度（同步临时应用页面的引脚与极性）
    g_server.on("/api/preview-bright", HTTP_GET, []() {
        int val = constrain((int)g_server.arg("val").toInt(), 0, 100);
        if (g_server.hasArg("pin")) g_cfg.bl_pin = (uint8_t)g_server.arg("pin").toInt();
        if (g_server.hasArg("inv")) g_cfg.bl_invert = (g_server.arg("inv").toInt() != 0);
        applyBrightnessPercent((uint8_t)val);
        g_preview_until_ms = millis() + 8000;
        g_server.send(200, F("application/json"), F("{\"ok\":true}"));
    });

    // 高低电平极亮对比测试
    g_server.on("/api/bl-test", HTTP_GET, []() {
        uint8_t pin = g_server.hasArg("pin") ? (uint8_t)g_server.arg("pin").toInt() : g_cfg.bl_pin;
        if (pin != 5 && pin != 4 && pin != 12 && pin != 15 && pin != 16) pin = 5;
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);
        delay(1200);
        digitalWrite(pin, HIGH);
        delay(1200);
        g_current_bright_pct = 255;
        updateDynamicBrightness();
        g_server.send(200, F("application/json"), F("{\"ok\":true}"));
    });

    // 自动轮询候选背光脚，方便未知改版小电视寻找真实背光控制脚
    g_server.on("/api/bl-sweep", HTTP_GET, []() {
        const uint8_t pins[4] = { 5, 4, 12, 16 };
        for (int i = 0; i < 4; i++) {
            uint8_t p = pins[i];
            pinMode(p, OUTPUT);
            digitalWrite(p, LOW);
            delay(500);
            digitalWrite(p, HIGH);
            delay(500);
            if (p != g_cfg.bl_pin) pinMode(p, INPUT);
        }
        g_current_bright_pct = 255;
        updateDynamicBrightness();
        g_server.send(200, "application/json", "{\"ok\":true,\"msg\":\"已依次测试 GPIO 5 -> 4 -> 12 -> 16，哪一步屏幕出现明显明暗闪烁即为真实背光脚！\"}");
    });

    // 软路由连接一键诊断
    g_server.on("/api/test-netdata", HTTP_GET, []() {
        String host = g_server.arg("host");
        uint16_t port = (uint16_t)g_server.arg("port").toInt();
        String phost = g_server.arg("phost");
        uint16_t pport = (uint16_t)g_server.arg("pport").toInt();
        String res = diagnoseNetDataConnection(host.c_str(), port, phost.c_str(), pport);
        g_server.send(200, F("application/json"), res);
    });

    // 远程切页
    g_server.on("/api/switch-page", HTTP_POST, []() {
        g_web_req_next_page = true;
        g_server.send(200, F("application/json"), F("{\"ok\":true}"));
    });

    // 开启免拆机触摸引脚自动识别
    g_server.on("/api/touch-detect-start", HTTP_POST, []() {
        if (g_server.hasArg("pullup")) {
            g_cfg.touch_pullup = (g_server.arg("pullup").toInt() != 0);
        }
        startTouchAutoDetect();
        g_server.send(200, F("application/json"), F("{\"ok\":true}"));
    });

    g_server.on("/api/touch-detect-poll", HTTP_GET, []() {
        pollTouchAutoDetect();
        StaticJsonDocument<512> doc;
        doc["active"] = g_touch_detect_active;
        doc["found"] = (g_detected_touch_pin >= 0);
        doc["pin"] = g_detected_touch_pin;
        doc["active_high"] = g_detected_active_high;
        appendGpioStatesJson(doc);
        String out;
        serializeJson(doc, out);
        g_server.send(200, F("application/json"), out);
    });

    // 扫描周边 Wi-Fi (AP模式下临时扫描后恢复)
    g_server.on("/api/wifi-scan", HTTP_GET, []() {
        int n = WiFi.scanNetworks();
        String json = "[";
        bool first = true;
        for (int i = 0; i < n; i++) {
            String ssid = WiFi.SSID(i);
            if (ssid.length() == 0) continue;
            if (!first) json += ',';
            first = false;
            ssid.replace("\"", "\\\"");
            json += "{\"ssid\":\"" + ssid + "\",\"rssi\":" + String(WiFi.RSSI(i)) + "}";
        }
        json += "]";
        WiFi.scanDelete();
        g_server.send(200, "application/json", json);
    });

    g_server.on("/api/scan-charts", HTTP_GET, []() {
        String host = g_server.hasArg("host") ? g_server.arg("host") : String(g_cfg.netdata_host);
        uint16_t port = g_server.hasArg("port") ? (uint16_t)g_server.arg("port").toInt() : g_cfg.netdata_port;
        String phost = g_server.hasArg("phost") ? g_server.arg("phost") : String(g_cfg.proxy_host);
        uint16_t pport = g_server.hasArg("pport") ? (uint16_t)g_server.arg("pport").toInt() : g_cfg.proxy_port;
        if (port == 0) port = 19999;
        String res = scanNetDataChartsJson(host.c_str(), port, phost.c_str(), pport);
        g_server.send(200, F("application/json"), res);
    });

    g_server.on("/api/reboot", HTTP_POST, []() {
        g_server.send(200, F("application/json"), F("{\"ok\":true}"));
        delay(300);
        ESP.restart();
    });

    g_http_updater.setup(&g_server, "/update");
    g_server.begin();
}

inline void handleWebPortalLoop() {
    if (g_ap_mode) {
        g_dns_server.processNextRequest();
    }
    g_server.handleClient();
}

#endif /* __WEB_PORTAL_H__ */
