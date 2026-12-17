# RouterMonitor Pro (SD2 小电视软路由监控与桌面时钟增强版)

基于 ESP8266（SD2 桌面小电视 / 1.3~1.54 寸 ST7789 240×240 彩屏）的 **OpenWrt / ImmortalWRT 软路由实时监控屏 & 数字桌面时钟**。

针对**无板载 CH340 烧录芯片、带顶部电容触摸片**的 SD2 小电视硬件痛点进行了深度重构：**只需首次用 CH340 烧录一次，后续所有参数修改、引脚探测与固件升级均可通过浏览器无线完成，彻底告别反复拆机。**

| 综合监控页 | 大屏时钟页 |
| :---: | :---: |
| ![综合监控页](./images/routermonitor.jpg) | ![大屏时钟页](./images/routermonitor2.jpg) |

---

## 核心升级特性

### 1. 免拆机 Web 控制台 + AP 热点配网 + Web OTA
- **开机断网自动开热点**：未配置或开机 15 秒未连上 Wi-Fi 时自动开启免密热点 `RouterMonitor`（内置完整 DHCP 地址池与 Captive Portal），手机连上后访问 `http://192.168.4.1` 即可扫码/选网配网。
- **全参数可视化在线调节**：配置持久化保存在 `LittleFS` (`/config.json`) 中，断电与无线升级均不丢失：
  - Wi-Fi 扫描与连接、可选静态 IP / 自定义旁路由网关
  - 软路由 NetData IP / 端口（支持直接粘贴浏览器完整 URL 自动清洗）
  - **一键自动扫描软路由接口**：流式低内存扫描 `/api/v1/charts`，下拉选择监控网卡（如 `net.wan` / `net.br-lan`）与温度传感器（如 `sensors.cpu_thermal-virtual-0_temperature`）
  - 支持 WAN 外网口 / LAN 桥接上下行方向切换、比特率 (`Kbps/Mbps`) 与字节率 (`KB/s / MB/s`) 单位切换
  - 支持 `system.ram` **自动识别软路由真实总内存**（无需再手动硬编码内存大小）
  - 可选局域网 HTTP 代理转发（支持跨网段 / 异地组网监控）与一键连接诊断
- **Web OTA 无线固件升级**：网页内置固件上传刷机与实时进度条，直接上传 PlatformIO 编译生成的 `firmware.bin` 即可通过 Wi-Fi 无线升级。

### 2. 全异步非阻塞 `lwIP` + `HTTP/1.1 Keep-Alive` 网络引擎
- 基于 `lwIP` 原生 `tcp_pcb` 实现 **100% 非阻塞异步采集状态机**，并复用单条 `HTTP/1.1 Keep-Alive` 长连接。
- 即使在弱网、丢包或软路由重启离线的极端情况下，`loop()` 阻塞时间始终为 **0 ms**：数字时钟秒针精准跳动不卡顿、触摸切页零延迟、Web 后台秒开，并具备弱网指数退避与后台静默 Wi-Fi 自愈能力，彻底杜绝短连接 `TIME_WAIT` 耗尽 ESP8266 堆内存。

### 3. 按星期与时段动态调节屏幕亮度
- NTP 自动授时（默认 `ntp.aliyun.com`，UTC+8）。
- 支持**按星期区分平时与周末晚睡变暗时间**（正确处理跨零点时段）：
  - 默认周五晚、周六晚 `23:30` 自动变暗，其余夜晚 `22:30` 自动变暗，次日早上 `06:00` 恢复白天亮度；
  - 白天亮度（`100%` 纯直流满电流直驱，无 PWM 折损）、夜间微亮/息屏（`0%~100%`）、各时段与适用星期均可在网页自定义，拖动滑块即可在屏幕上实时预览。
- 内置**背光引脚与极性在线测试工具**，适配不同批次改版小电视硬件。

### 4. 免拆机顶部电容触摸识别 + 四页面交互
- **网页一键触摸寻脚**：无需拆壳查走线，点击网页「免拆机一键触摸识别引脚」后轻触机身顶部电容片，自动识别对应的 GPIO 引脚与高低触发极性。
- **内置 4 个高对比度显示视图**（支持轻触单击切页、长按自定义动作或定时自动轮播，所有手势均支持设为“无功能”防误触）：
  1. **综合监控页**：上下行实时网速 + 双色流量折线图 + CPU/内存进度条 + 温度圆弧表盘 + 时间胶囊标签
  2. **大屏时钟页**：46px 超大号数字时钟（秒针独立每秒跳动）+ 日期星期 + 底部软路由网速/CPU/温度简报栏
  3. **网速专注页**：大字号上下行实时速率 + 历史峰值带宽记录 + 宽幅流量曲线
  4. **系统详情页**：监控目标在线状态、实测已用/总内存 MiB、核心温度、本机 IP 与 Wi-Fi 信号强度 `dBm`

### 5. 自包含 `PROGMEM` 抗锯齿定制字库
- 采用 **HarmonyOS Sans Bold** 生成 `12px / 16px / 22px / 24px / 46px` 五档 **4-bpp 非亚像素抗锯齿字库**及矢量图标（`lib/CustomFonts/`，可通过 `tools/gen_fonts.py` 一键重生成）。
- 字库与 Web 前端完整存入 Flash `PROGMEM` 按需读取，彻底解决原版亚像素彩边、缺字符（如 `Mbps` 缺 `b`）及清理 `.pio` 后字库丢失的问题。

---

## 快速编译与烧录

本项目已将 `lv_conf.h` 与 `TFT_eSPI` (ST7789 240×240) 引脚参数全部固化至工程目录与 [`platformio.ini`](./platformio.ini) 中，**克隆仓库后无需手动修改任何第三方库文件即可直接编译**：

```bash
# 使用 PlatformIO 编译固件
pio run
```

编译产物位于 `.pio/build/nodemcuv2/firmware.bin`：
- **首次刷入**：使用外置 CH340 连接 ESP8266（`IO0` 短接 `GND` 上电进入下载模式），运行 `pio run -t upload` 或双击根目录 [`一键烧录固件.bat`](./一键烧录固件.bat) 刷入；
- **后续更新**：浏览器访问小电视 IP 打开控制台，在底部 **「免拆机无线固件升级 (Web OTA)」** 选择 `firmware.bin` 上传即可无线更新。

---

## 软路由 NetData 温度传感器开启提示（OpenWrt / ImmortalWRT）

若软路由 NetData 默认未采集温度曲线，可在软路由终端执行：

```bash
opkg update && opkg install coreutils-timeout lm-sensors
cd /etc/netdata
./edit-config charts.d.conf   # 在末尾添加 sensors=force
# 确保 /etc/netdata/netdata.conf 中未禁用 charts.d (charts.d = yes)
/etc/init.d/netdata restart
```

随后在 RouterMonitor 网页控制台点击 **「自动扫描接口」**，即可在下拉列表中直接选中对应的温度传感器。

---

## 致谢与开源协议

- 原项目基础灵感与早期 UI 框架来自 [dannylsl/routermonitor](https://gitee.com/dannylsl/routermonitor)
- 硬件方案参考：[SD2 桌面小电视 (ESP8266 + ST7789)](https://oshwhub.com/Q21182889/esp-xiao-dian-shi)
- 开源协议：[GPL-3.0 License](./LICENSE)
