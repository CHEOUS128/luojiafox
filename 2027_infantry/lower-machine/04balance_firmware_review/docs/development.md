# 双板固件开发规范

适用范围为 `src/` 下的手写代码、工程构建清单和主机回归。底盘示例对应 `b8ab371`。从[项目总览](architecture.html)定位代码，从[模块职责](architecture.md)查看调用关系。

## 1. 代码放置

- `application/` 负责 RTOS 入口、模块装配和调度顺序。`module/` 保留单板业务、目标计算和状态转换。`service/` 处理设备及通信接口。
- `components/` 放可独立测试的算法和设备实现。两块板使用同一套数据语义、单位和生命周期时，再把实现抽到 `src/common/`。保留各板独立的源码清单。
- `platform/` 放 CubeMX 生成代码，手写的初始化接入点放在 `USER CODE` 区域。`third_party/` 和厂商库保持原有结构与格式。
- 同一功能的实现、接口与专用配置放在同级。实现私有的声明保留在 `.c` 内，公开头文件应能独立包含并可重复包含。
- 增删文件时检查 [ChassisSources.cmake](../cmake/ChassisSources.cmake)、[GimbalSources.cmake](../cmake/GimbalSources.cmake) 和 [run.py](../tests/run.py)。移动可监视变量时一并迁移按文件设置的编译选项。

## 2. 依赖与状态

[任务入口](../src/chassis/application/runtime/chassis_task.c) 负责启动硬件。[单周期入口](../src/chassis/application/runtime/chassis_step.c) 负责按顺序调用各模块。业务模块不能反向包含底盘应用头文件。控制与恢复之间的数据交接经过单周期入口，禁止相互调用或读取对方的私有状态。

| 数据 | 写入方 | 生命周期 |
| --- | --- | --- |
| 原始串口帧、硬件反馈 | 对应接收通道 | 接收事件之间保留 |
| `chassis_command_t` | 每拍输入采样 | 行为模块只读 |
| 姿态、接地、里程 | 观测模块 | 采样后供当前周期读取 |
| `chassis_parameters_t` | `chassis_tuning_sample` | 整个周期使用同一份快照 |
| `chassis_reference_t` | 规划、行为覆盖及最终提交 | 每拍清零并重新生成 |
| `chassis_pid_bank_t` | 控制和恢复按阶段共享 | 跨周期，进入指定阶段或初始化时复位 |
| `chassis_control_policy_t` | 恢复更新后由调度层组装 | 仅本周期有效 |
| `chassis_output_t` | 输出映射 | 本拍临时值，随后由调度层写入设备缓存 |

传递本拍输入时优先使用 `const` 指针。状态与结果通过具名参数或帧内成员显式传出。不得缓存栈上帧指针。新增行为覆盖目标时，数值和对应 `*_owner` 必须一起更新，覆盖顺序在单周期入口可追踪。

### 复位边界

- `chassis_step_init` 用于任务启动与离线回放。清理模式、标志、行为历史、PID、输出、诊断用控制分量和参数验收状态。保留外设绑定、已采集反馈、输入命令和原始在线调参值。下一拍重新采样在线参数。
- 设备握手、观测滤波和计时追踪分别由 `chassis_motor_init`、`chassis_observer_init`、`chassis_timing_init` 初始化。需要完整冷启动回放时，由测试夹具另外准备反馈和时钟。控制复位不会清空接收中断的缓存。
- `chassis_motion_state_t` 支持多套独立跟随、锁位和退离状态。当前固件的攀爬、恢复、反馈矩阵及诊断仍按单车保留一份实例。不同车型分别构建，不能在一个进程内并发运行两套完整闭环。

## 3. 命名与格式

采用仓库 [.clang-format](../.clang-format)，缩进四个空格，花括号另起一行，目标行宽 110。函数使用 `模块_动作`，公共类型使用 `_t` 或 `_e`，枚举值和宏使用大写下划线。新字段用 `left`、`right` 标明左右，物理量带单位。

| 含义 | 推荐写法 |
| --- | --- |
| 本拍间隔、时间戳 | `dt_s`、`now_ms` |
| 长度、速度、加速度 | `length_m`、`speed_m_s`、`accel_m_s2` |
| 角度、角速度 | `pitch_rad`、`yaw_rate_rad_s` |
| 力、力矩 | `support_n`、`joint_nm` |

注释说明坐标系、单位、阶段切换条件、所有权与保留旧逻辑的原因。短函数只承担明确的换算、条件或状态转换。避免无语义的参数转发。HAL、FreeRTOS 注册名、板间协议布局及在用调试符号需要兼容时，记录在[迁移对照](function-renames.md)。

## 4. 车型配置

当前提供一份实车配置 [balance_04.h](../src/chassis/config/profiles/balance_04.h)，包含安装零位、轮端参数、质量、几何与运行范围。`CHASSIS_PROFILE` 必须是由字母、数字或下划线组成的现有配置名。未知名称会在 CMake 配置阶段报错。配置单独使用构建目录，避免切换车型后沿用上次的缓存。

```powershell
cmake --preset chassis -B build/chassis-balance_04 -DCHASSIS_PROFILE=balance_04
cmake --build build/chassis-balance_04 --parallel 6
```

新增同平台车型时，在 `src/chassis/config/profiles/` 增加同名头文件，定义唯一的 `CHASSIS_PROFILE_NAME`，逐项核实物理参数、单位及坐标约定。与车型无关的默认值放在 `chassis_config.h`，功能专用常量随模块维护。配置切换不自动重新生成 LQR 拟合系数、机构模型或状态机参数。当前没有第二套实车标定，测试中的临时配置仅验证选择与传递。

## 5. 提交前检查

在工程根目录执行以下命令。

```powershell
python tests/run.py
python tests/run.py --firmware
```

第一条运行主机回归。第二条包含主机回归并全量构建两板。主机编译器可用 `--cc`、`CC` 或 `build/host-cc.txt` 指定。复查变更时执行 `git diff --check`，对手写 C 文件运行 `clang-format --dry-run --Werror --style=file`。

- [行为测试](../tests/host/behavior.c) 独立链接行为模块，检查运动实例互不影响、恢复复位、攀爬与退离。 [控制器测试](../tests/host/controller.c) 独立链接控制算法并检查输出清空及 PID 初始化。两个程序均不提供另一侧的实现。
- [单周期回放](../tests/host/control.c) 验证参数、来源、阶段交接、时钟、同步与重复初始化。[串口测试](../tests/host/uart.c) 覆盖两种板间帧宽。
- 修改结构体后核对 ELF 类型布局和关键符号，记录旧字段的兼容方式。主机回放无法验证任务栈余量、实际通信间隔及机械响应。验证数据见[本轮构建结果](chassis-startup.md#本轮构建结果)。
