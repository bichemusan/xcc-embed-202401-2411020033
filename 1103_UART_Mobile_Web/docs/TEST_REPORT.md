# 测试记录

日期：2026-12-01

## 已完成

| 项目 | 结果 | 证据 |
|---|---|---|
| CubeMX 无界面生成 | 通过 | CubeMX 6.18.1 退出码 0，生成 Core 与 MDK-ARM |
| 芯片目标 | 通过 | `STM32F407ZETx`，LQFP144 |
| 外设配置 | 通过 | FSMC、TIM6、TIM7、USART1、PC13、PE0–PE6 |
| Keil ARMCC 编译和链接 | 通过 | 0 error，0 warning |
| HEX/BIN 生成 | 通过 | 位于 `firmware/MDK-ARM/WebEnvMonitor/` |
| ENV/ERR 解析 | 通过 | 单元测试 |
| 七秒过期和 ERR 保留旧值 | 通过 | 单元测试 |
| 180 条历史上限 | 通过 | 单元测试 |
| 0xFF 探测零偏移 | 通过 | 单元测试 |
| 1 字节和 6 字节待接收状态恢复 | 通过 | 单元测试 |
| 真实日期 TIME,OK/INVALID | 通过 | 单元测试 |
| 三秒共享截止时间 | 通过 | 单元测试 |
| HTTP 页面、数据接口和 202 | 通过 | 单元测试和临时 HTTP 服务 |
| 网页实际渲染 | 通过 | 无界面浏览器打开本地服务 |
| CMSIS-DAP 探测 | 通过 | 识别 Cortex-M4，DPIDR `0x2ba01477` |
| 实板烧录 | 通过 | `Programming Finished`、`Verified OK` |
| USB 复合设备枚举 | 通过 | 开发板串口为 COM8 |
| 实板周期上报 | 通过 | 连续收到 `ENV,3,23.1,52.0,OK` 等有效样本 |
| 实板网页服务 | 通过 | COM8 缓存读取成功，HTTP `/` 与 `/api/data` 返回 200 |
| 实板普通校时 | 通过 | HTTP 202 后，实际日期包收到 `TIME,OK` |
| 七种实板边界恢复 | 通过 | 待接收 0–6 字节时，探测位置依次为 7–1，真实日期最终确认 |

电脑端共运行 15 项自动测试，全部通过。

固件大小：

```text
Code=35380  RO-data=844  RW-data=104  ZI-data=3032
```

## 待实板验证

烧录后 COM8 已枚举，P5 串口跳线连接后双向通信正常。

实板边界测试结果：

```text
PASS seed=0, probe_position=7
PASS seed=1, probe_position=6
PASS seed=2, probe_position=5
PASS seed=3, probe_position=4
PASS seed=4, probe_position=3
PASS seed=5, probe_position=2
PASS seed=6, probe_position=1
```

以下项目需要现场人员观察或操作，尚未由自动测试确认：

- LCD 初始化、方向和字体显示
- 六位数码管位选极性
- 12 键矩阵实际按下效果
- 按 K8 注入 `ERR,DHT11,3`
- USB 断开/重连
- 手机热点局域网访问

不得把本地模拟结果当成实板结果。
