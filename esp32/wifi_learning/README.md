# ESP32-S3 WiFi 分步学习（w01 → w04）

> 板子实测：**ESP32-S3**，16MB Flash，原生 USB（VID_303A/PID_1001），端口 **COM3**。
> 只支持 **2.4GHz WiFi**，5GHz 网络扫不到也用不了。
>
> 📘 配套理论文档：项目根目录 **[`ESP32_WiFi模块教学_v1.md`](../../ESP32_WiFi模块教学_v1.md)**（WiFi/HTTP/TCP/NTP/JSON 逐层讲解）

## 学习顺序

| 步骤 | 目录 | 内容 | 需要 secrets.h |
|---|---|---|---|
| 1 | `w01_scan` | 扫描周围 WiFi，验证射频 | 否 |
| 2 | `w02_connect` | 连接 WiFi，打印 IP/RSSI/MAC | 是（WiFi） |
| 3 | `w03_ntp_http` | NTP 对时 + GET 服务器健康接口 | 是（WiFi） |
| 4 | `w04_post` | POST 一条温湿度到服务器 | 是（WiFi + Token） |

每步单独烧录、单独观察，确认现象后再进下一步。

## 准备 secrets.h

`w02` / `w03` / `w04` 各自目录里都有 `secrets.h.example`：

```bash
cp secrets.h.example secrets.h
```

然后填：

- `WIFI_SSID` / `WIFI_PASS`：必须是 **2.4GHz** 网络
- `w04` 的 `DEVICE_TOKEN`：抄 `esp32/envmon_gateway/secrets.h` 里的值

> `secrets.h` 含密码，不要提交到公开仓库。

## 编译 / 烧录命令

工具链路径：`tools/arduino-cli/arduino-cli.exe`（数据目录已设为 `F:\arduino15`）。

```bash
CLI=tools/arduino-cli/arduino-cli.exe
FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M"

# 编译
$CLI compile --fqbn "$FQBN" esp32/wifi_learning/w01_scan

# 烧录（先关掉占用 COM3 的串口监视器）
$CLI upload -p COM3 --fqbn "$FQBN" esp32/wifi_learning/w01_scan
```

> **CDCOnBoot=cdc 必须开**：S3 用原生 USB 口时，不开这个选项 `Serial.print` 会走 UART0（GPIO43/44），COM3 串口监视器里看不到任何输出。

## 各步预期现象

### w01_scan
```
=== WiFi scan start ===
MAC: xx:xx:xx:xx:xx:xx
scanning...
found 12 networks
 #  RSSI  CH  SEC      SSID
 1   -45   6  locked   MyWiFi
...
```

### w02_connect
```
connecting to "MyWiFi" ...
connected, IP=192.168.1.23 RSSI=-45
--- connected ---
SSID   : MyWiFi
IP     : 192.168.1.23
gateway: 192.168.1.1
RSSI   : -45 dBm
channel: 6
```

### w03_ntp_http
```
[ntp] 2026-12-04 20:15:03 (epoch=1796...)
[http] code=200 body={"ok":true,"time":1796...}
```

### w04_post
```
[post] payload={"device_id":"uno-01","ts":...,"t":25.0,"h":50.0,"state":0}
[post] code=200 body={"ok":true}
```
然后打开 <http://101.35.163.174/envmon/> 看曲线是否出现新点。

## 常见问题

| 现象 | 原因 / 处理 |
|---|---|
| 串口监视器全空白 | FQBN 没加 `CDCOnBoot=cdc`；或波特率不是 115200 |
| 扫描不到自家 WiFi | 路由器开了 5GHz 或双频合一，先连 2.4GHz 专用 SSID |
| 连接超时 | 密码错、SSID 是 5GHz、信号太弱（RSSI < -80） |
| 上传失败 | 关掉串口监视器；按住 BOOT 再点上传；确认端口是 COM3 |
| POST 401 | `DEVICE_TOKEN` 和服务器 `ENVMON_DEVICE_TOKEN` 不一致 |
| POST 422 | JSON 字段超范围：t ∈ [-40,80]、h ∈ [0,100] |

## 下一步（WiFi 学完后）

1. Uno `D8` → 1k/2k 分压 → ESP32 `GPIO16`（UART2 RX）
2. ESP32 `GPIO17` → Uno `D7`
3. 共地，ESP32 独立 USB 供电
4. 烧 `tests/link_uno` + `tests/link_esp32` 验证串口 JSON
5. 烧 `esp32/envmon_gateway` 接入完整链路

详见根目录 `接线指南_Uno_ESP32_v1.md`。