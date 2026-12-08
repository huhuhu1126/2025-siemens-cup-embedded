# 2025 CIMC 西门子杯 · 工业嵌入式系统开发（初赛）代码

## 项目概述

2025 年 CIMC（西门子杯）工业嵌入式系统开发赛项（筹）初赛的参赛代码。工程基于 GD32F470 开发板，覆盖 LED、OLED、SPI Flash、ADC、RTC、SD 卡文件系统、串口等常用外设，并配套一个软件任务调度器。

- 芯片目标：**GD32F470**（兆易创新，ARM Cortex-M4）
- 编译环境：**Keil MDK 5.36.0.0**（VS Code 编写代码）
- 系统组织：`main.c` 完成 BSP 初始化后进入 `scheduler` 调度循环
- 对外接口：调试串口（USART0）打印日志

## 系统架构

```mermaid
flowchart LR
    MAIN["main.c<br/>系统初始化 + 调度循环"]
    BSP["bsp 板级初始化"]
    SCH["scheduler 任务调度"]
    FUNC["sysFunction 应用模块"]
    MAIN --> BSP
    MAIN --> SCH
    SCH --> FUNC
```

## 目录结构

```mermaid
mindmap
  root((2025 CIMC))
    USER
      主程序 main_c
      systick
      中断服务
    sysFunction
      adc_app 采样
      btn_app 按键
      led_app LED
      oled_app 显示
      rtc_app 时钟
      sd_app SD 卡
      usart_app 串口
      scheduler 调度
    Components Driver Libraries
      GD32 标准外设库
      板级驱动
    MDK
      Keil 工程
      Project_uvprojx
    Docs
      原理图
      固件库指南
```

## 外设资源

| 模块 | 说明 |
| --- | --- |
| LED | 板载 LED 指示 |
| OLED | OLED 显示屏 |
| GD25Qxx | SPI Flash 存储 |
| USART0 | 调试串口 |
| ADC | 模拟量采集 |
| RTC | 实时时钟 |
| SD 卡 | SDIO + FATFS 文件系统 |
| scheduler | 软件任务调度器 |

## 构建与烧录

1. 安装 Keil MDK 5.36 与 GD32F4xx_DFP 支持包；
2. 打开 `MDK/Project.uvprojx`；
3. 编译后用 J-Link / 仿真器烧录。

## 参数调整入口

| 要改什么 | 位置 |
| --- | --- |
| 板级初始化 | `USER/src/main.c` 中的 `bsp_*_init()` |
| 任务调度 | `sysFunction/scheduler.c` |
| 各应用模块 | `sysFunction/*_app.c` |

## 相关文档

| 文档 | 内容 |
| --- | --- |
| `Docs/User Guide/` | GD32F4xx 固件库使用指南 |
| `Docs/Schematic/` | 开发板原理图 |

## 补充说明

- 队伍编号：**2025698338**
- PACK：CMSIS 5.8.0、GigaDevice `GD32F4xx_DFP`、`GorgonMeducer.perf_counter 2.3.3`
- 仓库仅包含源码，`MDK/output/`、`MDK/list/` 等编译产物已通过 `.gitignore` 排除。
