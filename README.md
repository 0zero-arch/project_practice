# 工程认知实践 · 环境监测系统（EnvMon）

基于 Arduino Uno + DHT11 采集温湿度，本地声光报警，通过软串口把数据交给
ESP32 网关，经 WiFi 上传到云服务器，在网页端实时展示并支持邮件告警。

## 系统架构

```text
┌──────────────┐   SoftwareSerial 9600    ┌──────────────┐   HTTP POST    ┌──────────────────┐
│  Arduino Uno │ ───────────────────────▶ │  ESP32-S3    │ ─────────────▶ │  云服务器         │
│  DHT11       │   {"ms","t","h","s"}     │  WiFi 网关   │   JSON         │  FastAPI+SQLite  │
│  阈值迟滞     │                          │  断网缓存     │                │  nginx /envmon/  │
│  RGB+蜂鸣器   │                          │  LittleFS    │                │  网页+邮件告警    │
└──────────────┘                          └──────────────┘                └──────────────────┘
```

- **Uno**：采集 + 本地判断，报警不依赖网络，断网也能用。
- **ESP32**：只做传输。WiFi 断开时把数据写进 LittleFS，恢复后自动补传。
- **服务器**：入库、提供统计接口、ECharts 网页、状态切换时发邮件。

在线页面：<http://101.35.163.174/envmon/>

## 目录结构

```text
├── mvp/                     # Uno 单板 MVP：采集、阈值、RGB、蜂鸣器（仅 USB CSV）
├── uno_node/                # Uno 正式固件：MVP 逻辑 + JSON 发送给 ESP32
├── esp32/
│   ├── envmon_gateway/      # ESP32 网关固件（串口收数 → 上传 + 缓存）
│   └── wifi_learning/       # WiFi 分步实验 w01~w04（扫描/连接/NTP/POST）
├── tests/                   # 各模块单测：DHT、LDR、RGB、蜂鸣器、链路
├── server/                  # FastAPI 后端 + ECharts 页面
├── deploy/                  # 服务器部署脚本（凭证从 ~/.ssh 读取，不入库）
├── tools/                   # 本地 arduino-cli（已 .gitignore，不入库）
└── *.md                     # 方案、架构、接线、部署文档
```

## 硬件与接线

| 器件 | 连接 |
|---|---|
| DHT11 DATA | Uno D2（4×47kΩ 并联上拉 ≈11.75kΩ） |
| RGB（共阳） | R/G/B → D9/D10/D11 |
| 有源蜂鸣器 | D12 |
| Uno D8 (TX) | 1kΩ→节点→2kΩ→GND，节点接 ESP32 GPIO16 (RX2) |
| Uno D7 (RX) | ESP32 GPIO17 (TX2)，3.3V 直连 |
| GND | 两板共地（必须） |
| 供电 | ESP32 独立 USB 供电，不从 Uno 取电 |

> ⚠️ Uno 是 5V 逻辑，**TX 必须分压**后再进 ESP32；ESP32 任何 GPIO 都不能接 5V。

完整步骤见 [接线指南_Uno_ESP32_v1.md](接线指南_Uno_ESP32_v1.md)，单板接线见
[接线指南_v1.md](接线指南_v1.md)。

## 快速开始

### 1. 安装工具链

本机使用 `arduino-cli`（未入库，需自行下载）：

```bash
arduino-cli core install arduino:avr@1.8.8
arduino-cli lib install "DHT sensor library" "Adafruit Unified Sensor" ArduinoJson
arduino-cli core install esp32:esp32
```

ES32 数据目录建议放在剩余空间大的盘（本项目用 `F:\arduino15`）。

### 2. 配置密钥

```bash
cp esp32/envmon_gateway/secrets.h.example esp32/envmon_gateway/secrets.h
# 填入 WiFi SSID/密码、设备 token
```

`secrets.h` 已被 `.gitignore` 排除，**不要提交**。

### 3. 编译烧录

ESP32-S3（注意 `CDCOnBoot=cdc`，否则串口监视器无输出）：

```bash
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M esp32/envmon_gateway
arduino-cli upload  -p COM3 --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M esp32/envmon_gateway
```

Uno：

```bash
arduino-cli compile --fqbn arduino:avr:uno uno_node
arduino-cli upload  -p COM4 --fqbn arduino:avr:uno uno_node
```

### 4. 先测链路再上业务

先烧 `tests/link_esp32`（串口监视器 115200）和 `tests/link_uno`（9600），
确认 ESP32 每秒打印 `RX: {"ms":...,"t":...,"h":...,"s":0}`，再烧网关固件。

## 通信协议

Uno → ESP32，9600 8N1，单行 JSON：

```json
{"ms":12000,"t":25.8,"h":49.0,"s":0}
```

`s`：0 正常 / 1 警告 / 2 报警（阈值迟滞）。ESP32 → 服务器时补充 `device_id`、`ts`。

## 服务器

- 地址：`101.35.163.174`（Ubuntu 22.04）
- 服务：systemd `envmon`，nginx 反代 `/envmon/`
- 数据库：SQLite
- 接口：`POST /envmon/api/v1/readings`，请求头 `X-Device-Token`
- 告警：状态切入 ALARM 时发 QQ 邮件（带冷却时间）

部署细节见 [部署说明_服务器_v1.md](部署说明_服务器_v1.md)。

## 文档

| 文档 | 内容 |
|---|---|
| [项目说明_功能与技术_v1.md](项目说明_功能与技术_v1.md) | 功能、技术、实验数据、演示录制脚本 |
| [工程认知实践_方案分析.md](工程认知实践_方案分析.md) | 选题与方案对比 |
| [工程认知实践_系统架构与实验记录_v1.md](工程认知实践_系统架构与实验记录_v1.md) | 架构、实验数据 |
| [接线指南_v1.md](接线指南_v1.md) | Uno 单板接线 |
| [接线指南_Uno_ESP32_v1.md](接线指南_Uno_ESP32_v1.md) | 双板联调接线 |
| [部署说明_服务器_v1.md](部署说明_服务器_v1.md) | 云端部署 |
| [ESP32_WiFi模块教学_v1.md](ESP32_WiFi模块教学_v1.md) | WiFi/HTTP 学习笔记 |