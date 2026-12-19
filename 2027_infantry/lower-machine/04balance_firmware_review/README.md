# 珞珈狐轮腿双板固件 · 试改版

2026-12-19：本仓库保留本体控制，加入 2026 经验的自定义字节/第二视角透明转发，详见 [接入、协议及本机验证](docs/custom-video-forward.md)。当前为源码候选与主机验证，官方比赛平台部署尚未验收。

基准是 12 月 7 日桌面工程中的 `balance_infantry` 双板源码，包含当时尚未提交的底盘调参改动。底盘与云台分别编译，各自有独立的 CubeMX 项目。

## 工程一览

[打开可展开的源码索引](docs/architecture.html) · [云台与公共组件](docs/architecture.html#board-index) · [开发规范与车型配置](docs/development.md) · [查看模块职责与迁移结果](docs/architecture.md)

![双板目录分布、公共层与底盘主流程](docs/architecture.png)

## 本轮底盘版本

[周期调度与起立记录](docs/chassis-startup.md) 说明了指令快照、唯一目标提交点、四关节模式同步和起立波形导出。板上与主机回放共用 [chassis_step.c](src/chassis/application/runtime/chassis_step.c)。本轮从 `c40eb75` 继续拆分控制状态，统一复位与目标来源记录，默认车型为 `balance_04`，见[参数与数据流](docs/chassis-control.md#参数与数据流)。

在本目录执行 `python tests/run.py` 跑主机回归，追加 `--firmware` 可在测试通过后全量重建两板。编译器选择、当前限制和验证结果见[验证说明](docs/chassis-startup.md#验证)。

## 从外设配置到固件

| 板 | 用 STM32CubeMX 6.15.0 打开的文件 | CMake preset |
| --- | --- | --- |
| 底盘 | [chassis_task.ioc](platform/stm32f407/chassis/cubemx/chassis_task.ioc) | `chassis` |
| 云台 | [standard_robot.ioc](platform/stm32f407/gimbal/cubemx/standard_robot.ioc) | `gimbal` |

在 CubeMX 中保存外设修改并点击 **Generate Code**。底盘使用 STM32Cube F4 V1.28.1。云台原先使用 V1.24.1，CubeMX 6.15.0 在迁移后选择了 V1.28.3。两板沿用实车配置的 SysTick 时基，遇到 RTOS 时基建议时选择继续生成。随后在本目录执行对应命令。

```powershell
cmake --preset chassis
cmake --build --preset chassis

cmake --preset gimbal
cmake --build --preset gimbal
```

每块板的 ELF、BIN、HEX 和链接映射位于 `build/<板名>/`。本机 preset 使用 Ninja 和 Keil ARMClang 6.7。换电脑时可在本机 preset 中指定 Ninja 与 `ARMCLANG_ROOT`。

### CubeMX 与手写代码的边界

- `platform/stm32f407/<板名>/cubemx/` 是对应板的生成根目录。CubeMX 在 `Src/`、`Inc/` 中写入初始化和中断入口，同时更新 `Drivers/` 与 MDK 工程文件。需要随源代码保留的初始化调用放入 `USER CODE` 块。
- [CubeMxSources.cmake](cmake/CubeMxSources.cmake) 从生成的 MDK 文件清单读取板级 C 源码、启用的 HAL 驱动和 USB Device 库文件。Ninja 会跟踪该清单的修改，因此增删外设后使用相同的 preset 即可。两板共用的 FreeRTOS 内核、ARMClang 启动文件和链接布局仍由固件工程管理。
- `src/chassis/` 和 `src/gimbal/` 放各板的手写任务与模块，`src/common/` 放板间协议与公共组件。两板使用各自的 CMake 手写源码清单。新增业务模块时把它加入对应清单。

## 阅读入口

| 要找的内容 | 从这里开始 |
| --- | --- |
| 底盘一个周期怎样执行 | [chassis_task.c](src/chassis/application/runtime/chassis_task.c)，再看 [chassis_step.c](src/chassis/application/runtime/chassis_step.c) 和 [功能模块](src/chassis/module/) |
| 上电默认值、起立参数、调试器在线可写量 | [底盘默认配置](src/chassis/config/chassis_config.h)、[起立与恢复参数](src/chassis/module/behavior/chassis_recovery_config.h)、[在线参数及初值](src/chassis/config/chassis_tuning.c) |
| 云台 IMU 安装校准、姿态估计与温控 | [ins_task.c](src/gimbal/application/sensors/ins_task.c) |
| 云台通用组件与主机测试 | [组件边界与接口说明](docs/gimbal-foundation.md) · `python tests/run.py --foundation-only` |
| 电池电压、电量与告警 | [底盘电池采样](src/chassis/application/power/battery_voltage_task.c)、[双板声音任务](src/common/application/sound/buzzer_alarm_task.c)、[提示音对照与试听](docs/sound.md) |
| 输入设备与界面分层 | [RM 2027 型号、接收机资料与接口设计讨论](docs/input-devices.md) |
| FreeRTOS 任务入口、优先级与栈大小 | [底盘任务注册](platform/stm32f407/chassis/cubemx/Src/freertos.c)、[云台任务注册](platform/stm32f407/gimbal/cubemx/Src/freertos.c) |
| 底盘控制模块之间如何传递数据 | [底盘控制说明](docs/chassis-control.md) |

两板共同使用的校准、故障检测和遥控器接口在 [common/include](src/common/include/)。校准和检测任务由 [common/application](src/common/application/) 实现，遥控器解码由各板实现。修改云台编译参数从 [gimbal_config.h](src/gimbal/config/gimbal_config.h) 开始，修改云台 IMU 的分车标定值从 [bmi088_calibration.h](src/gimbal/components/devices/bmi088_calibration.h) 开始。

任务头文件声明调用方所需的入口、数据类型和共享变量。模块独用的常量放在同目录的 `*_config.h`，内部状态与缓存留在 `.c`。两板共同使用的内部定义跟随组件，例如 [校准存储布局](src/common/application/calibration_internal.h)。可在线写入的底盘参数在 [chassis_tuning.h](src/chassis/config/chassis_tuning.h) 声明，在同名 `.c` 中各定义一次。

手写 C 代码的缩进、花括号和换行规则见 [.clang-format](.clang-format)。启动阶段的故障记录、用于采样的 `chassis_control_dt_s` 和在线调参的 `tune_*` 符号继续保留，方便按原来的名字观察。

## 双板公共层与命名约定

- 板级清单 [ChassisSources.cmake](cmake/ChassisSources.cmake) 和 [GimbalSources.cmake](cmake/GimbalSources.cmake) 各自提供源文件与搜索路径。[Firmware.cmake](cmake/Firmware.cmake) 负责公共目标、编译选项和链接。旧脚本的目标名保留为 `chassis_firmware`，输出文件名由板型决定。
- [公共 BSP](src/common/bsp/boards/) 管理双 CAN 初始化、Flash 扇区和读写。校准任务以 [设备表](src/common/application/calibrate_task.c) 为准，保存顺序为头记录、云台、陀螺仪、加速度计和磁力计。每项的载荷之后跟 3 字节名称和 1 字节完成标志，合计 120 字节。没有回调的设备仍保留存储槽位。
- [板间收帧器](src/common/protocols/robot_link_rx.h) 管理帧头匹配和定长缓存。两个串口回调各自持有接收状态，负责重新挂接中断接收。保留原有帧长、对齐和失配丢弃规则。收齐一帧仅表示长度满足要求。
- 新增手写接口采用 `模块_动作` 的小写下划线形式。仅本文件使用的函数和状态声明为 `static`。优先在变量名中标出单位，例如 `dt_s`、`distance_m`、`speed_m_s`。HAL 回调、FreeRTOS 注册入口、外部库接口和已有调试符号沿用原约定。旧断点与外部脚本可查阅[函数改名对照](docs/function-renames.md)。

## 2026-12-12 第一轮结构重构验证（本轮基线）

以当前目录重构前的源码重新编译作为基线。此次调整包含可执行逻辑变化，两板 BIN 均有变化。

| 固件 | 本次基线 SHA-256 前 16 位 | 重构后 SHA-256 前 16 位 | 重构后 BIN 字节数 |
| --- | --- | --- | ---: |
| 底盘 | `28d97405012cab77` | `59002c676fb7e618` | 119696 |
| 云台 | `eef3a565ae609f7a` | `c018b330849dde9e` | 74640 |

- 两个 preset 均已全量编译链接。按板型单独重复包含头文件，底盘 78 项、云台 65 项通过。已检查的任务、中断及调参符号集合保持一致。云台原有 1 条逻辑运算符优先级警告。
- 主机对照测试逐字节比较新旧收帧状态与输出，52 字节和 8 字节帧各测试 20 万字节。停车位置保持与原实现对照 10 万周期，包括松杆制动、锁定、释放和无效输入。
- 主机模拟检查覆盖 12 个 Flash 扇区边界及解锁、擦除、编程失败。两板配置各执行 1,000 组随机校准记录读写往返。上述测试使用临时测试程序，未烧录，未测板上时序、实际 Flash 或实车表现。
- 首次配置 CAN 前显式设置滤波器组分界。Flash 写入增加地址范围和对齐检查，校准保存失败时撤销当前项的内存完成标志。掉电或编程中断仍可能留下不完整的数据。OLED 文本格式化按缓存容量截断。

## 历史迁移验证

首版迁移时，在 ARMClang 6.7 Release 配置下，使用桌面版板级代码与依赖重新编译当时的手写代码，两板 BIN 均与整理前逐字节一致。底盘基准也与桌面目录中留存的 BIN 相同。

| 固件 | 桌面源码基准 SHA-256 前 16 位 | 首次迁移后 SHA-256 前 16 位 | 清理调试变量后 SHA-256 前 16 位 |
| --- | --- | --- | --- |
| 底盘 | `64e2fb37b47258d1` | `9dc09d4e9a37de80` | `582bc5d0d5f2ed9f` |
| 云台 | `826c93684b04ac68` | `0eaf65d902142786` | `eef3a565ae609f7a` |

上次统一命名和拆分头文件后，两板均用原 preset 全量重建。底盘 BIN（119952 字节）和云台 BIN（74448 字节）分别与上表最右列对应的固件逐字节一致。手写头文件按对应板的 ARMClang 编译选项单独重复包含，共 146 项检查通过。

逐项比较了底盘 9 个任务、云台 8 个任务的创建次序、入口、优先级和栈深。两板的中断处理函数集合与基准一致。云台 USART6 的实车配置是 921600，已在 IOC 中补齐波特率和 UART 引脚上拉。另用隔离副本将 USART6 改为 460800，CubeMX 生成的新初始化值进入了通过链接的云台构建。

迁移后的固件包含重新生成的板级代码，仍需实物验证。特别是云台 USB 初始化、CDC 收发与 UART 板间通信，编译通过只能证明软件接口和链接关系成立。
