# STM32 8-Channel USB Logic Analyzer

基于 **STM32F411CEU6** 的 8 通道逻辑分析仪。固件采集 GPIO 电平并通过原生 USB 以 **SUMP 协议** 输出，可被 sigrok / PulseView 识别；仓库内附一套零依赖的浏览器上位机，插上 USB 线即可抓到波形。

做成它的直接原因：手头没有示波器，抓不了 SPI / I2C / UART 的时序。与其买一台，不如用一块闲置的开发板做一个。

<!--
截图待补：把两张图片放进 docs/images/ 后，删掉本注释的首行和末行即可显示。
![设备管理器](docs/images/device-manager.png)
![波形](docs/images/waveform.png)
-->

## 特性

| 项目 | 参数 |
| --- | --- |
| 通道数 | 8（PA0 ~ PA7，对应 `GPIOA->IDR` 的 bit0 ~ bit7） |
| 采样率 | 约 1.46 kHz ~ 1 MHz 可调 |
| 采样深度 | 1024 点 / 帧 |
| 接口 | USB 2.0 全速（12 Mbps），CDC 虚拟串口，无需 USB 转串口芯片 |
| 协议 | SUMP（sigrok 逻辑分析仪协议） |
| 上位机 | Web Serial + Canvas，纯静态页面，无第三方依赖 |

## 硬件

- **MCU**：STM32F411CEU6（WeAct Black Pill）
- **时钟**：HSE 25 MHz → PLL → SYSCLK 96 MHz，PLLQ 分出 48 MHz 给 USB
  （USB 全速要求 48 MHz ±0.25%，这个约束反过来决定了 PLL 参数，96 MHz 是被 48 整除出来的）
- **USB**：PA11 (DM) / PA12 (DP)，`Device_Only` 模式
- **调试**：SWD，PA13 / PA14

### 采样通道

| 通道 | 引脚 | 备注 |
| --- | --- | --- |
| CH0 ~ CH5 | PA0 ~ PA5 | 输入，内部下拉 |
| CH6 | PA6 | 同时是板载 1 kHz PWM 自测信号源（TIM3_CH1） |
| CH7 | PA7 | 输入，内部下拉 |

自测方法：把 PA6 用杜邦线接到 PA1，CH1 与 CH6 的波形应当完全重合。这可以验证 8 个通道是在**同一时刻**采到的（零偏移），而不是依次采的。

## 数据流

```mermaid
flowchart LR
    A["被测信号<br/>PA0 ~ PA7"] --> B["GPIOA->IDR<br/>一次读 32 位"]
    B -->|"TIM1 更新事件<br/>每 ARR+1 个时钟"| C["DMA2 Stream5<br/>Circular / 32 位"]
    C --> D["环形缓冲<br/>1024 × 4 B"]
    D -->|"停表 → 快照"| E["截取低 8 位<br/>1024 × 1 B"]
    E --> F["拆成 16 包 × 64 B"]
    F --> G["USB CDC<br/>PA11 / PA12"]
    G --> H["浏览器上位机<br/>Web Serial + Canvas"]
```

## 关键实现

### 1. 为什么一次读 32 位，而不是读 8 次

8 个通道分布在同一个端口的 bit0 ~ bit7 上，`GPIOA->IDR` 一次读回的就是它们在同一时刻的电平快照。如果分 8 次 `HAL_GPIO_ReadPin()`，每次调用之间隔着几十条指令，通道之间就会出现固定时间偏移——测 1 MHz 信号时这个偏移足以让波形错位。

所以 DMA 的源地址直接绑 `&GPIOA->IDR`，数据宽度设为 **Word（32 位）**，一次搬运拿到 8 个通道。

### 2. 采样率怎么定

TIM1 是 96 MHz 时钟、预分频 `PSC = 0`，更新事件频率 = `96 MHz / (ARR + 1)`。

SUMP 协议里的分频值 `D` 语义恰好是「D + 1 个基准时钟采一个点」，与 `ARR + 1` 同构，**所以上位机下发的 `D` 可以直接写进 ARR**，不需要换算：

```
采样率 = 96 MHz / (D + 1)
D = 95     → 1 MHz      （上限，受 ARR 只有 16 位限制，下限即 65535 → 约 1.46 kHz）
```

### 3. 快照前必须先停表

DMA 工作在 Circular 模式，一边采一边覆盖最老的数据。如果主循环边拷边采，拷到一半缓冲区就被新数据追上了，一帧里会混进两个时刻的波形。

顺序是：`HAL_TIM_Base_Stop()` → 拷贝 → `HAL_TIM_Base_Start()`。代价是这几十微秒内不采样，对本项目（单次快照）可接受。

### 4. 中断里只置标志，不发数据

`CDC_Receive_FS()` 运行在 USB 中断上下文。发送 1024 字节需要 16 个 64 字节包，而每个全速包在总线上要占 1 ms 左右，在中断里等完等于把中断挂死 16 ms。

所以收到 `0x01`（启动采集）时只做一件事：`sumpRunReq = 1;`，真正的采集与发送交给主循环。中断里只允许赋值。

## 仓库结构

```
├─ Core/              应用层（main.c 里的采样与发送逻辑）
├─ USB_DEVICE/        USB 设备栈 + SUMP 协议状态机（usbd_cdc_if.c）
├─ Drivers/           STM32 HAL 与 CMSIS（CubeMX 生成）
├─ Middlewares/       USB Device Library（CubeMX 生成）
├─ MDK-ARM/           Keil 工程（.uvprojx 是工程结构，必须保留）
├─ host/              浏览器上位机
│   ├─ index.html     Web Serial + SUMP 状态机 + Canvas 波形
│   ├─ server.js      本地静态服务，127.0.0.1:8765
│   └─ start-host.bat 一键启动
├─ N14_USB.ioc        STM32CubeMX 工程文件
└─ .gitignore
```

`Core/`、`Drivers/`、`Middlewares/` 的初始化代码由 STM32CubeMX 生成；手写部分全部在 `USER CODE BEGIN / END` 注释块内，重新生成时不会被覆盖。

## 快速开始

### 1. 编译与烧录

需要 **Keil MDK-ARM 5** + **Keil.STM32F4xx_DFP** 器件包。

```
打开 MDK-ARM/N14_USB.uvprojx → F7 编译 → F8 下载
```

> **clone 后第一次打开必做**：本仓库未提交 `.uvoptx`（它记录的是本机调试器序列号、断点位置，换台机器就没意义），Keil 会重新生成一份默认配置。请在 `Options for Target → Debug` 里重新选 **ST-Link Debugger**，否则下载会失败。

想改外设配置的话，用 STM32CubeMX 打开 `N14_USB.ioc` 重新生成——手写代码在 `USER CODE` 区，不受影响。

### 2. 启动上位机

需要 **Node.js**（只用内置模块，不需要 `npm install`）：

```
双击 host/start-host.bat
```

它会启动 `127.0.0.1:8765` 并自动打开浏览器。**不能直接双击 index.html**——`file://` 协议下浏览器不授予串口权限，Web Serial 只在 `127.0.0.1` 或 HTTPS 下可用。

### 3. 抓一帧

1. 页面点「连接」，在弹窗里选设备管理器中的 `USB 串行设备 (COMx)`
2. 点「读取设备信息」，正常会显示设备名、通道数 8、最高采样率 1 MHz
3. 选一个采样率，点「采集一次」
4. 下方 Canvas 画出 8 路波形

## 踩过的坑

按踩的顺序记，都是调试时真实卡住过的点：

1. **SUMP 长命令没有帧头**。命令是 1 个字节（`>= 0x80`）紧跟 4 个参数字节，不是常见的「5 字节帧头 + 数据」。一开始按帧头去解析，状态机永远对不上。
2. **复位要连发 5 个 `0x00`**。这是主机侧的重同步做法，不是协议帧格式，容易误读成「5 字节头」。
3. **能力表末尾必须有 `0x00`**。漏了这个结束符，上位机会一直等后续字节，表现为「发完命令没反应」。
4. **设备 ID 只比对 4 个字节**。sigrok 只认 `1ALS` / `1SLO`，回多长都没用。
5. **CubeMX 重新生成会冲掉 `USER CODE` 区外的代码**。一次 `#include` 写在了区域外，重新生成后直接报 4 个未定义错误。
6. **`CDC_Transmit_FS` 返回 `USBD_OK` 只代表「已受理」**，不代表「已发完」。忙的时候数据会被丢弃，必须重试到返回 OK。
7. **采到的计数在 500 ~ 524 之间跳不一定是 bug**。窗口起点落在不同相位上，末尾不足一个周期的部分贡献 0 ~ 24 个点。要读数稳定就得加触发（trigger），本项目暂未实现。

## 已知限制

- **没有触发功能**：只能抓「点下去那一刻」的固定 1024 点，抓不到偶发事件。这是和成品逻辑分析仪最大的差距。
- **深度固定 1024 点**：这是当前实现的帧长，不是硬件上限（F411 有 128 KB RAM）。想把深度做大要改成分段回传，参考实现用到 61440 点。
- **单次快照，不是流式**：采完停表、拷贝、再启动，帧与帧之间有空档。
- **采样率上限 1 MS/s**：GPIO 直读方式下，96 MHz 主频要分给采样、USB 和协议解析，再高就该上定时器输入捕获或 PIO 方案了。

## License

MIT，见 [LICENSE](LICENSE)。
