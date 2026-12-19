# 双板固件工程结构

源码版本 `b8ab371`，本轮基线 `c40eb75`。双板分别构建，共用 `src/common/`。底盘单周期入口组装模式、恢复与控制输入，设备对象留在采集和输出边界。

[开发规范与车型配置](development.md) · [交互式目录与 69 个源码链接](architecture.html) · [控制数据流](chassis-control.md) · [验证记录](chassis-startup.md#验证) · [历史命名对照](function-renames.md)

![双板固件目录与底盘执行主线](architecture.png)

## 从哪里开始读

先看 [chassis_task.c](../src/chassis/application/runtime/chassis_task.c) 中的周期，再到 [chassis_step.c](../src/chassis/application/runtime/chassis_step.c) 查看谁在什么时候写入目标。需要改变单个行为时，从下表进入对应目录。表内路径相对 `src/chassis/`。

| 入口 | 职责与边界 |
| --- | --- |
| [application/runtime](../src/chassis/application/runtime/) | RTOS 调度、每拍编排和诊断。负责绑定 IMU 数组并把本轮里程传给控制器 |
| [application/sensors](../src/chassis/application/sensors/) | IMU 采集与解算。数组下标见 [ins_axes.h](../src/chassis/protocols/ins_axes.h) |
| [application/communication](../src/chassis/application/communication/) | 串口、遥控输入、CAN 任务和外部数据解析 |
| [application/display](../src/chassis/application/display/) | 显示与遥测 |
| [application/power](../src/chassis/application/power/) | 电池电压与超级电容数据。保留 FreeRTOS 入口 `motor_cmd_task` |
| [config](../src/chassis/config/) | 跨模块默认值、参数类型与在线采样。专用常量随功能维护 |
| [module/state](../src/chassis/module/state/) | 指令和目标、行为输入、姿态、模式、PID 与输出类型 |
| [module/estimation](../src/chassis/module/estimation/) | 读取电机与 IMU、估计姿态与里程、判定接地 |
| [module/motion](../src/chassis/module/motion/) | 普通移动、停车和航向跟随 |
| [module/behavior](../src/chassis/module/behavior/) | 模式迁移、跳跃、退离、攀爬、起立与恢复 |
| [module/control](../src/chassis/module/control/) | 按本拍控制策略计算反馈并映射输出 |
| [service](../src/chassis/service/) | 电机发送、CAN 与滤波服务 |
| [components](../src/chassis/components/) | 运动学、控制数值算法、设备和界面 |
| [protocols](../src/chassis/protocols/) 与 [bsp](../src/chassis/bsp/) | 数据接口与板级适配 |

## 一拍数据的读写关系

```mermaid
flowchart TD
    T["chassis_task · 采集与调度"] --> O["observer · 姿态、里程、接地"]
    O --> S["chassis_step · 模式与目标规划"]
    P["tuning · 本拍参数"] --> S
    S --> M["普通运动 / 退离 → 跳跃 → 攀爬"]
    M --> Q["恢复阶段 · 上拍平衡角与本拍观测"]
    Q --> R["reference_commit · 链路检查与最终目标"]
    R --> C["control_calculate · PID 与 LQR"]
    O -->|只读观测| C
    R -.-> D["兼容镜像 · UI 与调试"]
    C --> A["recovery_apply · 恢复交接"]
    A --> V["control_map · 输出映射与限幅"]
    Q -->|阶段策略| C
    V --> B["motor_cmd · 分组发送"]
```

行为层通过 `chassis_behavior_input_t` 读取观测，向 `chassis_reference_t` 写目标。`speed_owner` 和 `length_owner` 分别记录速度、腿长的最后写入者。控制器直接读取提交后的目标与里程。姿态里的旧目标镜像由 `chassis_reference_commit` 集中发布。俯仰偏置和俯仰角速度参考仍保留在姿态结构中。

## 本轮变化

| 可检查项 | `c40eb75` | `b8ab371` |
| --- | ---: | ---: |
| `module/` 直接使用 `chassis_move_t` 的 C 文件 | 4 | 1 |
| 控制与恢复之间的直接包含方向数 | 2 | 0 |
| 不带应用和硬件头文件搜索路径编译的 C 模块 | 8 | 11 |
| `chassis_reference_t` 中的目标来源字段 | 2 | 12 |
| [输出映射](../src/chassis/module/control/chassis_control.c#L343) | 64 行 | 50 行 |

[状态接口](../src/chassis/module/state/chassis_io.h) 定义 PID 状态、摆腿请求和本拍输出。[恢复模块](../src/chassis/module/behavior/chassis_recovery.c#L356) 消费上一拍平衡角。[单周期入口](../src/chassis/application/runtime/chassis_step.c) 在恢复更新后构造策略，再执行控制计算、恢复交接与输出映射。控制算法通过 `chassis_output_t` 返回结果，由任务侧写回设备缓存。观测模块仍持有硬件绑定和完整的 `chassis_move_t`。

本轮底盘核心样本包含 17 个 C 文件，共 132 个函数，最长 77 行。计数从定义名到闭合花括号，含空行与注释，不含头文件内联函数。图中 `src/` 的 246 个文件包含库与元数据。

- [攀爬](../src/chassis/module/behavior/chassis_climb.c#L292) 与[退离](../src/chassis/module/behavior/chassis_collision.c#L126) 的阶段逻辑保留在行为目录。跟随、锁位和退离的持久状态由 `chassis_motion_state_t` 传入。
- [现车配置](../src/chassis/config/profiles/balance_04.h) 统一维护跨模块使用的底盘标定。其他车型需单独准备参数和验证记录。
- 控制入口复位范围、硬件初始化边界与共享实例限制见[开发规范](development.md#复位边界)。

## 添加或移动文件

1. 公共默认值放在 `config/`。单一功能的实现、接口和专用 `*_config.h` 保持同级。无需为每个函数增加文件。
2. 同步检查 [ChassisSources.cmake](../cmake/ChassisSources.cmake) 的源文件列表、头文件搜索路径和末尾按路径设置的调试选项。云台和板级代码分别由 [GimbalSources.cmake](../cmake/GimbalSources.cmake) 与 [CubeMxSources.cmake](../cmake/CubeMxSources.cmake) 维护。
3. 更新 [主机回归](../tests/run.py)、交互目录和文档链接。在工程目录执行 `python tests/run.py --firmware`。主机检查包括底盘应用头文件依赖、11 个可移植模块编译、独立链接与行为回放。
4. 大范围迁移后核对调试器所用的 ELF。变量在 RAM 中的绝对地址可能改变。旧监视字段迁移见[字段对照](function-renames.md#底盘字段迁移)。

## 迁移前历史评审

以下为 `3abe4b2` 的等权主观评分，供回看当时的改造依据。代码细读范围为底盘核心，目录统计覆盖双板。当前结果以上方实测变化为准。

| 维度 | 得分 | 主要依据 |
| --- | ---: | --- |
| 数据结构 | 80 | 行为输入只读，速度和腿长目标能追踪来源。聚合结构仍混合观测、目标、PID 和设备指针 |
| 目录结构 | 60 | 两板、公共层和生成代码边界清楚。底盘 68 个文件平铺在两处，专用配置和实现分离，目录之间存在双向引用 |
| 函数结构 | 76 | 调度与控制入口简洁。部分状态机和输出函数职责集中，局部又有大量细小辅助函数 |
| 书写格式 | 88 | 核心样本 46/46 符合排版配置。全工程抽查一致性较低，历史字段的拼写和单位仍需逐步统一 |
| **等权平均** | **76** | **首要问题是同一功能的代码难以一起找到** |

## 云台板与双板声音模块

[云台与公共组件索引](architecture.html#board-index) 可以逐组展开。云台板的 `application/communication`、`application/display`、`application/sensors` 依次收纳通信、显示和传感器任务。板级配置位于 `config`。`components/devices` 仅保留设备驱动和标定文件，通用滤波算法进入 `components/algorithm`，控制器组件进入 `components/controller`。`IMPORT.json` 记录原始导入位置，当前构建路径以 [CMake 清单](../cmake/GimbalSources.cmake) 为准。

[云台基础组件与依赖](gimbal-foundation.md) 说明界面数据、内存池、声音队列的职责及独立测试入口。

公共声音任务与节拍状态位于 [common/application/sound](../src/common/application/sound/)，两板共用 [蜂鸣器驱动](../src/common/bsp/boards/bsp_buzzer.c)。[提示音对照表](sound.md) 包含试听与采样限制。
