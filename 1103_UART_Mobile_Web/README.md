# STM32F407 温湿度上报与手机网页实验

本项目按课程 PPT 的完整链路实现：

1. STM32F407ZET6 采集 DHT11，并继续显示 LCD、六位数码管和软件时钟。
2. USART1 通过板载 USB 串口桥向电脑发送 `ENV/ERR/ACK/TIME` 文本协议。
3. Python 服务持续读取 COM 口、校验数据、保存缓存和 180 条历史。
4. 电脑提供 HTTP 8765 网页，电脑和手机均可访问缓存。
5. 校时执行七字节日期包、`0xFF` 边界探测、补齐和真实日期确认。

## 硬件连接

| 功能 | 引脚 |
|---|---|
| SWD | PA13、PA14 |
| USART1 | PA9 TX、PA10 RX，115200 8N1 |
| DHT11 DQ | PC13，外部 4.7 kΩ 上拉 |
| LCD | FSMC BANK4、NE4、A6，组选 PG12，RS PF12 |
| 数码管 | FSMC BANK3 NE3、PG10，U4/U5 锁存 |
| 按键矩阵 | 行 PE6/PE5/PE4，列 PE0/PE1/PE2/PE3 |

## 快速运行

使用板载 USB1 连接电脑后，先列出串口：

原理图中的 P5 串口跳线需要连接：

- P5 引脚 1–2：USB 串口桥 RX 到 MCU PA9 TX
- P5 引脚 3–4：USB 串口桥 TX 到 MCU PA10 RX
- SWD 的 DAP DIO/CLK 跳线保持连接

```powershell
cd "C:\Users\tiancan\Documents\ChatGPT\New project 5\STM32F407_WebEnvMonitor\host"
.\\.venv\Scripts\python.exe server.py --list
```

下载固件：

```powershell
cd "C:\Users\tiancan\Documents\ChatGPT\New project 5\STM32F407_WebEnvMonitor\firmware"
.\flash_openocd.bat
```

将 `COMx` 替换为板载 USB 串口：

```powershell
cd "C:\Users\tiancan\Documents\ChatGPT\New project 5\STM32F407_WebEnvMonitor\host"
.\\.venv\Scripts\python.exe server.py COMx
```

浏览器打开：

- 同一台电脑：<http://127.0.0.1:8765/>
- 手机：使用 `ipconfig` 查电脑在热点中的 IPv4 地址，再访问 `http://电脑IP:8765/`

手机上的 `localhost` 指手机自己，不能用来访问电脑。Windows 防火墙只需允许 TCP 8765 入站。

如果更换电脑或删除 `.venv`，使用：

```powershell
py -m pip install -r requirements.txt
py server.py COMx
```

## 工程位置

- CubeMX 配置：`firmware/WebEnvMonitor.ioc`
- Keil 工程：`firmware/MDK-ARM/WebEnvMonitor.uvprojx`
- 可直接烧录文件：`firmware/MDK-ARM/WebEnvMonitor/WebEnvMonitor.hex`
- 电脑服务：`host/server.py`
- 网页资源：`host/static/`
- ARMCC 验证构建：`tools/build_armcc.ps1`

## 显示和按键

- LCD 显示日期、星期、板上时间、温湿度及 DHT 状态。
- 六位数码管显示 `HHMMSS`。
- K1/K2 调整小时，K3/K4 调整分钟。
- K5 清零秒，K6 立即采集，K7 切换诊断页，K8 注入一次 DHT 错误。
- K9–K12 作为保留键，诊断页可观察最后按键。

基础版不使用 RTC。断电后时间回到默认值；午夜只回绕时分秒，不自动推进日期和星期，下一次合法 `TIME` 包会更新日期。

## 串口协议

| 方向 | 格式 |
|---|---|
| 设备 → 电脑 | `Hello World\n` |
| 设备 → 电脑 | `ENV,<序号>,<温度>,<湿度>,OK\n` |
| 设备 → 电脑 | `ERR,DHT11,<错误码>\n` |
| 设备 → 电脑 | `ACK,<0..255>\n` |
| 设备 → 电脑 | `TIME,OK\n` 或 `TIME,INVALID\n` |
| 电脑 → 设备 | 7 字节：`YY,MM,DD,星期,时,分,秒`，无换行 |

`ERR` 不会覆盖最后有效读数，也不会刷新最后有效时间。有效样本超过 7 秒后，网页显示“已过期”，但保留旧数字。

## HTTP 接口

- `GET /`：手机/电脑页面
- `GET /api/data`：连接、传感器、时效、最新值、历史和校时状态
- `POST /api/sync`：排队校时，成功排队返回 202

HTTP 202 只表示电脑已受理。只有实际日期包收到 `TIME,OK`，页面才显示校时成功。

## 测试

```powershell
cd "C:\Users\tiancan\Documents\ChatGPT\New project 5\STM32F407_WebEnvMonitor"
.\host\.venv\Scripts\python.exe -m unittest discover -s host\tests -t . -v
```

固件构建：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\build_armcc.ps1
```

测试记录见 `docs/TEST_REPORT.md`。

实板边界恢复复测：

```powershell
cd "C:\Users\tiancan\Documents\ChatGPT\New project 5\STM32F407_WebEnvMonitor\host"
.\\.venv\Scripts\python.exe verify_sync_offsets.py COMx
```
