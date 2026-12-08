# 2025 CIMC 西门子杯 · 工业嵌入式系统开发（初赛）代码

本仓库是 **2025 年 CIMC（西门子杯）工业嵌入式系统开发赛项（筹）初赛** 的参赛代码。

## 硬件平台

- 主控：**GD32F470**（兆易创新，ARM Cortex-M4）
- 开发板：CIMC 工业嵌入式开发板

## 功能模块

代码按「应用层 + 外设驱动层」组织，`sysFunction/` 下按功能拆分：

| 模块 | 功能 |
| --- | --- |
| `adc_app` | ADC 采样 |
| `btn_app` | 按键输入 |
| `led_app` | LED 指示 |
| `oled_app` | OLED 显示 |
| `rtc_app` | RTC 实时时钟 |
| `sd_app` | SD 卡读写 |
| `usart_app` | 串口通信 |
| `scheduler` | 任务调度 |

## 目录结构

- `USER/` — 主程序、中断服务、SysTick
- `sysFunction/` — 各外设应用模块
- `Components/`、`Driver/`、`Libraries/` — GD32 标准外设库与板级驱动
- `MDK/` — Keil MDK 工程（`Project.uvprojx`）
- `Docs/` — 原理图与固件库使用指南
- `PACK/`、`perf_counter-2.5.4/` — 第三方 PACK 与性能计数器库

## 开发环境

- **Keil MDK 5.36.0.0** 编译，VS Code 编写代码
- PACK：CMSIS 5.8.0、GigaDevice `GD32F4xx_DFP`、`GorgonMeducer.perf_counter 2.3.3`
- 队伍编号：**2025698338**

## 说明

仓库仅包含源码。`MDK/output/`、`MDK/list/` 等编译产物已通过 `.gitignore` 排除，编译时自动生成。
