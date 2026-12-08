# ESP32 WiFi 模块教学：从连上热点到把数据送进云端（v1）

> 适用：本项目 ESP32-S3（COM3）+ Arduino core 4.0.0 + `esp32/wifi_learning/` 示例
> 目标：看懂「ESP32 连 WiFi → 对时 → HTTP 请求 → 云端入库」这条链路上每一层在干什么
> 配套代码：`w01_scan`、`w02_connect`、`w03_ntp_http`、`w04_post`

---

## 0. 今天完成了什么（验收基线）

| 步骤 | 实测结果 |
|---|---|
| w01 扫描 | 扫到 8–12 个网络，iPhone 热点 RSSI **-24 dBm** |
| w02 连接 | 成功，IP `172.20.10.3`，网关/DNS `172.20.10.1`，信道 6 |
| w03 NTP + GET | 对时 `2026-12-04 19:53:35`，`/api/v1/health` 返回 **200** |
| w04 POST | 连续 5 条 **200**，服务器 `readings` 表查到 6 个点 |

这条链路就是今天要打通的全部内容。下面把它拆开讲清楚。

---

## 1. 先建立地图：一条数据要走几层

网络协议不是一堆名词，而是**分工明确的几层**。ESP32 发一条温湿度到云端，实际经历了：

```text
┌─────────────────────────────────────────────────────────┐
│ 应用层  HTTP + JSON                                      │
│   "POST /envmon/api/v1/readings，body 是 {...}"           │
├─────────────────────────────────────────────────────────┤
│ 传输层  TCP                                              │
│   把 HTTP 文本切成字节流，保证按序、不丢、可重传            │
├─────────────────────────────────────────────────────────┤
│ 网络层  IP                                               │
│   写上源 IP 172.20.10.3、目的 IP 101.35.163.174           │
├─────────────────────────────────────────────────────────┤
│ 链路层  WiFi (802.11)                                    │
│   把 IP 包封装成 WiFi 帧，发给 iPhone 热点                 │
├─────────────────────────────────────────────────────────┤
│ 物理层  2.4GHz 无线电                                     │
└─────────────────────────────────────────────────────────┘
```

一句话理解**协议**：通信双方提前约定好的**格式 + 顺序 + 出错怎么办**。
就像寄快递：地址怎么写（IP）、快递单怎么填（HTTP header）、包裹里装什么（JSON）、丢了要不要重发（TCP）。

---

## 2. WiFi 层：ESP32 怎么加入一个网络

### 2.1 STA 和 AP 两种角色

| 模式 | 含义 | 本项目 |
|---|---|---|
| `WIFI_STA` | 站点模式，像手机一样去连别人的热点/路由 | **用这个** |
| `WIFI_AP` | 自己发热点，让别人来连 | 不用 |
| `WIFI_AP_STA` | 同时当热点和站点 | 不用 |

代码里 `WiFi.mode(WIFI_STA)` 就是选定「我去连别人」。

### 2.2 2.4GHz 还是 5GHz

ESP32-S3 支持 **802.11 b/g/n，2.4GHz，20/40MHz，最高 150Mbps**。

- **不支持 5GHz**，所以 5GHz 的 WiFi 名字在扫描里根本不会出现
- iPhone 12 及以后默认用 5GHz 发热点，必须在「个人热点 → 最大化兼容性」打开，才会切到 2.4GHz
- 校园网 `CUMT_Stu / CUMT_Tec` 虽然是 open，但通常要网页 portal 认证，ESP32 连上也没有外网，不适合做本项目的上行链路

### 2.3 扫描结果里的几个字段

| 字段 | 含义 | 怎么看 |
|---|---|---|
| SSID | 网络名字 | 大小写敏感，`iPhone` ≠ `iphone` |
| BSSID | 路由器/热点的 MAC | 同一个 SSID 可能有多个 BSSID（多 AP） |
| RSSI | 信号强度，负 dBm | 越接近 0 越强；-50 很好，-80 偏弱，-90 勉强 |
| channel | 信道 | 2.4GHz 常用 1/6/11；iPhone 热点这次是 6 |
| encryption | 加密方式 | `open` 无密码；`locked` 一般是 WPA2-PSK |

### 2.4 连接过程和状态码

`WiFi.begin(ssid, password)` 之后，ESP32 会经历：
**扫描 → 认证 → 关联 → DHCP 拿 IP**。`WiFi.status()` 返回当前状态：

| 值 | 枚举 | 含义 |
|---|---|---|
| 0 | `WL_IDLE_STATUS` | 空闲 |
| 1 | `WL_NO_SSID_AVAIL` | 找不到这个 SSID（5GHz / 名字错 / 太远） |
| 2 | `WL_SCAN_COMPLETED` | 扫描完成 |
| 3 | `WL_CONNECTED` | **已连接** |
| 4 | `WL_CONNECT_FAILED` | 连接失败（密码错等） |
| 5 | `WL_CONNECTION_LOST` | 连接丢失（热点休眠/踢掉/复位后旧关联） |
| 6 | `WL_DISCONNECTED` | 未连接（还没开始或已断开） |

### 2.5 代码在做什么（w02）

```cpp
WiFi.mode(WIFI_STA);
WiFi.setAutoReconnect(true);
WiFi.persistent(false);      // 不把密码写进 NVS

// 先扫描，忽略大小写匹配真实 SSID
int n = WiFi.scanNetworks();
for (int i = 0; i < n; i++) {
  if (WiFi.SSID(i).equalsIgnoreCase(WIFI_SSID)) target = WiFi.SSID(i);
}

WiFi.begin(target.c_str(), WIFI_PASS);
while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) { ... }
```

连接成功后：

```cpp
WiFi.localIP()    // 本机 IP
WiFi.gatewayIP()  // 网关（iPhone 热点是 172.20.10.1）
WiFi.dnsIP()      // DNS
WiFi.RSSI()       // 信号
WiFi.macAddress() // 本机 MAC
```

### 2.6 今天踩到的两个坑

**坑 1：扫描里完全没有 iPhone 热点**
不是密码问题，是热点跑在 5GHz。开「最大化兼容性」后立刻出现。

**坑 2：烧录复位后重连，`status=5`**
ESP32 复位了，但 iPhone 侧还留着上一次的关联记录，立刻 `begin()` 会被拒。
解决：重连前先 `WiFi.disconnect(); delay(300);` 再 `begin()`，并开 `setAutoReconnect(true)`。

---

## 3. 网络层：IP、DHCP、DNS

### 3.1 连上 WiFi 后拿到的地址

这次 w02 打印出来：

```text
IP     : 172.20.10.3     ← iPhone 热点分给 ESP32 的私有地址
gateway: 172.20.10.1     ← iPhone 热点自己
DNS    : 172.20.10.1
```

- `172.20.10.x` 是 iPhone 热点的局域网网段，属于**私有 IP**
- ESP32 访问公网时，iPhone 做 **NAT**，把源地址换成蜂窝网的公网地址
- 所以 ESP32 不需要公网 IP，也能主动访问 `101.35.163.174`

### 3.2 DHCP 和 DNS 分别干什么

| 协议 | 端口 | 作用 |
|---|---|---|
| DHCP | UDP 67/68 | 连上 WiFi 后自动分配 IP、网关、DNS |
| DNS | UDP 53 | 把域名翻译成 IP |

本次 POST 直接写的是服务器 IP，所以**不需要 DNS**；但 w03 的 NTP 用的是 `ntp.aliyun.com` 这类域名，需要 DNS 解析。如果 DNS 不通，NTP 会对时失败，但 IP 直连的 HTTP 仍然能通。

---

## 4. 传输层：TCP 和 UDP

| | TCP | UDP |
|---|---|---|
| 连接 | 先三次握手，面向连接 | 无连接，直接发 |
| 可靠性 | 丢包重传、按序到达 | 不保证 |
| 典型用途 | HTTP、HTTPS | DNS、NTP、DHCP |

`HTTPClient` 底层就是 **TCP**：ESP32 先和服务器 `101.35.163.174:80` 建立 TCP 连接（SYN → SYN-ACK → ACK），然后在这个连接上收发 HTTP 文本。

> 记忆：**HTTP 跑在 TCP 上，TCP 跑在 IP 上，IP 跑在 WiFi 上。**

---

## 5. 应用层：HTTP 协议

### 5.1 HTTP 就是「一问一答的文本」

一次请求长这样（`\r\n` 分隔行，最后空行后是 body）：

```http
POST /envmon/api/v1/readings HTTP/1.1
Host: 101.35.163.174
Content-Type: application/json
X-Device-Token: <DEVICE_TOKEN>   # 真实值在 secrets.h，勿提交
Content-Length: 76

{"device_id":"uno-01","ts":1796385468,"t":25.0,"h":50.0,"state":0}
```

服务器回：

```http
HTTP/1.1 200 OK
content-type: application/json
content-length: 11

{"ok":true}
```

### 5.2 常用方法和状态码

| 方法 | 用途 | 本项目 |
|---|---|---|
| GET | 读取资源 | `GET /api/v1/health`、`GET /api/v1/readings` |
| POST | 提交数据 | `POST /api/v1/readings` |

| 状态码 | 含义 | 本项目里什么时候出现 |
|---|---|---|
| 200 | 成功 | 正常上报/查询 |
| 401 | 未授权 | `X-Device-Token` 不对 |
| 422 | 参数校验失败 | 温度/湿度超出允许范围 |
| 500 | 服务器内部错误 | 服务端异常 |

### 5.3 关键请求头

| Header | 作用 |
|---|---|
| `Host` | 目标主机（HTTP/1.1 必需） |
| `Content-Type: application/json` | 告诉服务器 body 是 JSON |
| `Content-Length` | body 的字节数（`HTTPClient` 自动算） |
| `X-Device-Token` | 本项目自定义的设备令牌，防止谁都能写数据 |

### 5.4 HTTP 和 HTTPS

- 现在用的是 **HTTP（明文，端口 80）**：实现简单，适合课程演示
- HTTPS 在 HTTP 下加一层 **TLS（端口 443）**：加密 + 校验服务器身份
- 明文 HTTP 的问题：`X-Device-Token` 和温湿度数据在公网上可被中间人看到
- 后续要上公网长期运行，建议给 nginx 配证书上 HTTPS（需要域名，或用自签证书 + ESP32 固定指纹）

---

## 6. NTP：为什么设备要先对时

服务器入库需要 `ts`（时间戳）。ESP32 没有电池时钟，上电默认是 1970 年，所以要先对时。

```cpp
configTime(8 * 3600, 0, "ntp.aliyun.com", "cn.pool.ntp.org", "pool.ntp.org");
time_t now = time(nullptr);   // Unix 时间戳：从 1970-01-01 UTC 起的秒数
```

| 概念 | 说明 |
|---|---|
| Unix 时间戳 | 秒数，与时区无关 |
| `gmtOffset_sec = 8*3600` | 东八区，只影响 `localtime` 格式化，不影响时间戳本身 |
| NTP 端口 | UDP 123 |

w03 实测：`[ntp] 2026-12-04 19:53:35 (epoch=1796385215)`。
服务器端如果发现 `ts` 不合理（超出 2000–2100 年），会用自己的当前时间兜底。

---

## 7. JSON：数据的字段约定

本项目 POST 的 body：

```json
{"device_id":"uno-01","ts":1796385468,"t":25.0,"h":50.0,"state":0}
```

| 字段 | 类型 | 范围/说明 |
|---|---|---|
| `device_id` | string | 设备标识，本项目 `uno-01` |
| `ts` | int | Unix 时间戳（秒），可省略，服务器补当前时间 |
| `t` | float | 温度，-40 ~ 80 |
| `h` | float | 湿度，0 ~ 100 |
| `state` | int | 0 正常 / 1 预警 / 2 报警 |
| `light` | int? | 可选，光照原始值 -1 ~ 1023 |

服务器用 **Pydantic** 校验：字段超范围直接返回 **422**，不会入库。

---

## 8. 云端到底发生了什么

### 8.1 请求路径

```text
ESP32
  │  WiFi / TCP / HTTP POST
  ▼
iPhone 热点（NAT）
  │  蜂窝网络
  ▼
101.35.163.174:80  nginx
  │  location /envmon/  →  proxy_pass http://127.0.0.1:8090/
  │  注意：/envmon/ 前缀会被剥掉
  ▼
uvicorn 127.0.0.1:8090  FastAPI (app:app)
  │  1. 校验 X-Device-Token
  │  2. Pydantic 校验字段范围
  │  3. INSERT OR IGNORE INTO reading（UNIQUE(device_id, ts) 去重）
  │  4. 更新 device.last_seen
  │  5. state=2 时触发邮件告警（带冷却时间）
  ▼
SQLite
```

### 8.2 路径前缀为什么会被剥掉

浏览器/ESP32 请求的是：

```text
http://101.35.163.174/envmon/api/v1/readings
```

nginx 配置：

```nginx
location /envmon/ {
    proxy_pass http://127.0.0.1:8090/;   # 末尾有 /
}
```

`proxy_pass` 末尾的 `/` 表示：把匹配到的 `/envmon/` 替换成 `/`。
所以 FastAPI 实际收到的是 `/api/v1/readings`。

### 8.3 数据库去重

```sql
CREATE TABLE reading (
  ...
  UNIQUE (device_id, ts)
);
```

写入用 `INSERT OR IGNORE`：同一个设备同一秒重复上报，只会保留一条。这样网络重传不会产生重复数据。

### 8.4 网页怎么看到数据

- 仪表盘：`http://101.35.163.174/envmon/`
- 数据接口：`GET /envmon/api/v1/readings?hours=24&device=uno-01`
- 网页用 ECharts 拉这个接口画曲线

---

## 9. 四个示例逐行导读

### w01_scan：只验证射频

```cpp
int n = WiFi.scanNetworks();   // 同步扫描，2~3 秒
WiFi.SSID(i); WiFi.RSSI(i); WiFi.channel(i); WiFi.encryptionType(i);
WiFi.scanDelete();             // 释放扫描结果内存
```

### w02_connect：连接 + 打印网络信息

关键点：
1. 先扫描、忽略大小写匹配 SSID，避免 `iPhone` / `iphone` 写错
2. 20 秒超时，失败时再扫一次并打印所有网络，方便排障
3. 主循环里断线自动 `WiFi.reconnect()`

### w03_ntp_http：对时 + GET

```cpp
configTime(8 * 3600, 0, "ntp.aliyun.com", ...);   // 启动 SNTP
HTTPClient http;
http.begin(HEALTH_URL);
int code = http.GET();
String body = http.getString();
http.end();
```

### w04_post：POST JSON

```cpp
http.addHeader("Content-Type", "application/json");
http.addHeader("X-Device-Token", DEVICE_TOKEN);
int code = http.POST((uint8_t *)payload, strlen(payload));
```

`payload` 是手拼的 JSON 字符串。gateway 里换成 ArduinoJson 只是为了更好维护，协议完全一样。

---

## 10. 复现命令

```bash
CLI=tools/arduino-cli/arduino-cli.exe
FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M"

$CLI compile --fqbn "$FQBN" esp32/wifi_learning/w04_post
$CLI upload -p COM3 --fqbn "$FQBN" esp32/wifi_learning/w04_post
```

串口监视器 115200。`secrets.h` 从对应目录的 `secrets.h.example` 复制并填写。

---

## 11. 排障速查

| 现象 | 优先检查 |
|---|---|
| 扫描不到 iPhone 热点 | 个人热点是否打开；**最大化兼容性**是否开；是否 5GHz |
| `status=1` | SSID 写错 / 热点不在 2.4GHz / 太远 |
| `status=4` | 密码错；热点加密方式不兼容 |
| `status=5` 反复出现 | 复位后旧关联：先 `WiFi.disconnect()` 再 `begin()`；确认热点没休眠 |
| 连上但 NTP 失败 | 手机没开蜂窝数据 / DNS 不通；先看 `WiFi.localIP()` 是否有地址 |
| GET 超时 | 服务器安全组/防火墙 80 端口；`curl` 从电脑先验证 |
| POST 401 | `DEVICE_TOKEN` 与服务器 `ENVMON_DEVICE_TOKEN` 不一致 |
| POST 422 | 字段超范围：`t` -40~80、`h` 0~100、`state` 0~2 |
| 串口全空白 | FQBN 没加 `CDCOnBoot=cdc` |
| 中文 SSID 显示 `???` | 只是控制台编码问题，不影响连接 |

---

## 12. 安全提醒与下一步

### 当前状态
- HTTP 明文 + 固定 Token
- WiFi 密码写在 `secrets.h`（本地文件，不要提交公开仓库）
- iPhone 热点只适合调试，不适合长期运行

### 后续可做
1. **HTTPS**：nginx 配证书；ESP32 用 `WiFiClientSecure` + 根证书/指纹
2. **Token 轮换**：服务器改 `ENVMON_DEVICE_TOKEN`，设备同步更新
3. **离线缓存**：gateway 已用 LittleFS 实现，断网先存、恢复后补传
4. **低功耗**：电池供电时用 deep sleep + 定时唤醒上报
5. **多设备**：`device_id` 区分，服务器已支持
6. **MQTT**（可选）：设备多、需要下行控制时比 HTTP 轮询更合适

---

## 13. 术语表

| 术语 | 一句话解释 |
|---|---|
| STA | 站点模式，去连别人的 WiFi |
| AP | 接入点模式，自己发热点 |
| SSID | WiFi 名字 |
| BSSID | 某个具体 AP 的 MAC |
| RSSI | 信号强度（负 dBm） |
| DHCP | 自动分配 IP/网关/DNS |
| DNS | 域名 → IP |
| NAT | 把私有 IP 转换成公网 IP |
| TCP | 可靠、按序的字节流 |
| UDP | 不保证可靠、开销小 |
| HTTP | 一问一答的应用层文本协议 |
| HTTPS | HTTP + TLS 加密 |
| NTP | 网络对时协议 |
| JSON | 键值对的数据格式 |
| Token | 设备身份令牌，放在请求头里 |

---

## 附：今天这条链路的完整时序

```text
ESP32                     iPhone 热点               云端 101.35.163.174
  │  扫描 2.4GHz              │                          │
  │──────────────────────────▶│                          │
  │◀──────────────────────────│  SSID=iPhone, ch=6       │
  │  认证/关联                │                          │
  │──────────────────────────▶│                          │
  │◀──────────────────────────│  DHCP: 172.20.10.3       │
  │  NTP (UDP 123)            │                          │
  │──────────────────────────▶│──── 蜂窝网络 ───────────▶│
  │◀──────────────────────────│                          │  epoch=1796385215
  │  TCP 三次握手 → :80       │                          │
  │──────────────────────────▶│─────────────────────────▶│ nginx
  │  POST /envmon/api/v1/readings                        │
  │  X-Device-Token + JSON    │                          │
  │──────────────────────────▶│─────────────────────────▶│ FastAPI
  │◀──────────────────────────│──────────────────────────│ 200 {"ok":true}
  │                           │                          │ SQLite 入库
```