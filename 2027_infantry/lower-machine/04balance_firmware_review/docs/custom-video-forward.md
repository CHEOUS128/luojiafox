# 2027 自定义数据与第二视角转发

本目录来自 `whu-rm-luojiafox/whu_legged_wheeled_robot` 的 `04balance_firmware_review`，基准提交 `497736532e6b3d938a88dd84a12b813f8126e1e0`。2026-12-19 在此基础上接入 2026 工程已经使用过的透明转发。这里交付源代码和 Windows 本机验证；没有连接比赛平台、串口设备，没有烧录或部署。

## 数据怎样走

```text
上位机 USB CDC 发送
  ├─ SP + 原控制载荷 + CRC16（29 B）→ 原 inputdata
  └─ A5 + 0x0310 + 自定义300 B + CRC（309 B）
       → 完整帧校验 → 有界队列 → USART6 TX DMA → 官方转发链路 → 自定义终端
```

“双视频”沿用原架构：官方视频和上位机编码后走自定义字节通道的第二视角。固件没有新增两个视频编码器，也不理解 H.264、命中参考或内层消息类型。上位机把视频分片与命中参考组织成合法 `0x0310` 帧，固件逐字节原样转发。命中参考由上位机算，不能让 C 板编造。

## 本次改动

| 文件 | 用途 |
|---|---|
| `src/gimbal/application/communication/video_forward.c/.h` | 复用 2026 稳定 DMA 状态机；构建标记改为 `0x271219D1` |
| 同目录 `video_usb_mux.c/.h` | 单状态机互斥分离 SP 控制和 A5 视频，跨 USB 分包收齐；视频载荷不能送入控制解析 |
| `src/gimbal/application/self_aim.c/.h` | 用原 SP/CRC16 校验更新原 inputdata；5 ms 原任务里调用非阻塞转发 |
| `platform/stm32f407/gimbal/cubemx/Src/usbd_cdc_if.c` | 接收实际 `Buf/*Len`，替代固定拷贝 40 B；保留 USB 重新挂接 |
| `src/gimbal/application/communication/remote_control.c` | 仅增加头文件和 IRQ 末尾独立 TX 完成入口；原接收分支保持原样 |
| `cmake/GimbalSources.cmake` | 将两份新 C 文件纳入云台构建 |

上游已有 USART6 `PG14`、921600/8N1、TX DMA2_Stream6/channel5 和中断链接，因此本轮没有改这些初始化。底盘、平衡、运动控制、云台控制、IMU、任务优先级、5 ms 间隔、弹速反馈生成均原样保留。与基准逐文件核对时，原有文件 1142 份完全一致，5 份源码/构建文件有接入改动，另 README 只追加本说明入口；其余为新增转发/测试/说明。

## 必须保留的 2026 经验

- USB 是字节流，不能认为一次回调等于一整帧。控制和视频必须由一个分流器处理；不能把任意 H.264 中的帧头像控制帧再解析一次。连续多帧也必须全部处理，不能读完第一帧就 `return` 丢掉其余数据。
- 上位机控制与自定义帧共串口，写入必须互斥，遇到短写从剩余偏移继续发送；不能从头重发半包。这个职责在上位机，固件不能修好一个被并发写乱的流。
- 不用阻塞整包发送。转发队列与 DMA 私有发送缓冲分开，DMA 释放前不得覆盖。名义队列深度为 8，环形队列实际可排 7 帧，另有独立待发/在发帧；满载丢最旧排队帧，不覆盖在发数据。
- DMA 搬完内存不等于串口发完；必须等 UART TC 最后字节发完才增加 `forwarded/dma_completed`。USART6 原先主要管遥控接收，必须在 RXNE/IDLE 之外补独立 TC 收尾。
- 不调用全量 `HAL_UART_IRQHandler` 接管手动 RX，也不整口 abort；TX 错误恢复仅停止自己持有的 TX。无法确定 DMA 停下时保留缓冲并进入故障态。
- 每次实际启动、重试之间至少 20 ms，最多 50 包/秒，整个自定义通道共用预算。DWT 不可用时保守回退 21 个 HAL tick；调度迟到不突发补发。100 ms 是异常看门狗，不是一次阻塞发送允许时间；待发超过 200 ms 可以放弃。
- 2026 控制 CRC 表与视频 CRC 表有过差别，保留转发模块自带的视频表。本次 2027 控制 CRC 源已逐项查看，与反射多项式 `0x8408`、初值 `0xFFFF` 一致。

## 2027 SP 接口，不能套 2026 的 32 B

所有数值按当前 STM32 packed 小端布局传输。CRC 覆盖含 SP 的全部前置字节，不含最后两字节；CRC16 小端、初值 `0xFFFF`、反射多项式 `0x8408`、无最终异或。实际函数在 `src/common/components/algorithm/crc8_crc16.c`。

| 方向 | 顺序 | 总长 |
|---|---|---:|
| 上位机→云台 | `SP`；u8 mode；float yaw、yaw_vel、yaw_acc、pitch、pitch_vel、pitch_acc；u16 CRC | 29 B |
| 云台→上位机 | `SP`；u8 mode；float q[4]、yaw、yaw_vel、pitch、pitch_vel、bullet_speed；u16 bullet_count；u16 CRC | 43 B |

输入 yaw/pitch 被原程序按弧度转成角度使用；mode 0/1/2 对应原代码失锁/跟踪/发弹语义。反馈 mode 是操作者是否开启自瞄的 0/1 标志。反馈的 yaw 已转成弧度，**pitch 原样为角度**；原代码两项速度填 0、bullet_count 未赋值，弹速读不到时回退 19.9。这里保留这些上游语义，上位机需兼容，不能把缺省值当实测信息。

q 为云台板 INS 的 wxyz，来自该板 BMI088 姿态估计；安装方向、相机外参仍要用实际比赛输入确认，不能取游戏引擎姿态代替。2026 的 `0xFF/32 B/0x0D` 控制帧不作为本工程控制协议接受。

## 本机验证与边界

在本目录打开 PowerShell，安装 Visual Studio 2022 的 C++ 桌面工具和 CMake 后运行：

```powershell
./tests/video_forward/run.ps1
```

2026-12-19 实际运行 **34/34 通过**：33 个 DMA 主机用例，加 1 个混流综合用例。混流用例执行 6391 次断言，覆盖同一混合流全部 706 个两段切分点、逐字节、64 B 分包、连续控制帧、视频内完整 SP/CRC 控制样本、坏 CRC、残包、漏字节后恢复。DMA 用例覆盖启动失败/假成功、错误回调顺序、超时停止、停不下来保留缓冲、队列保护、TC 与 RX 共存、50 包限速、DWT/HAL 时间回绕。

测试编译实际转发源码和实际 2027 CRC 源；IRQ 从实际 `remote_control.c` 原样提取。`build/video-forward-host/Testing/Temporary/LastTest.log` 和 `source_hashes.json` 可复查；生成物统一留在被忽略的 `build/`，不散落到工程根目录。汇总见 [验证记录](video-forward-validation-20261219.json)。这是 HAL/IRQ 替身的确定性测试，不是 STM32 全部时序、整车控制或官方转发的实测证明。

本机实际尝试 `cmake --preset gimbal`，被缺失的 `D:/Keil5/ARM/ARMCLANG` 及原 Ninja 路径阻塞；未完成 ARM 整固件编译。原 `tests/run.py --foundation-only` 也因无主机 GCC/Clang 被阻塞，新增 PS 主机测试使用 MSVC 已通过。之后在有 ARMClang/Ninja 的环境更新本机 preset，再构建云台和底盘；不要把这里的主机测试当成可直接部署结论。

另有两个范围边界需保留：

1. 上游 `remote_control.c` 第二接收缓冲分支有 `DMA1_Stream1->CR` 清 CT，而实际 USART6 RX 是 DMA2_Stream1。本轮为遵守“保留控制本体”原样留下，测试也不宣称验证该分支；需原固件维护者单独审查。第一 IDLE 分支与 RXNE/TC 共存已经测试。
2. 串流若恰好从载荷中间开始，当前共流协议没有独立通道分隔，不能绝对区分碰巧形成合法 SP+CRC 的任意字节。已识别的视频帧及其坏帧恢复期间不会把载荷重放成控制；接入时应从发送队列边界开始，重连后等待完整帧/后续关键帧。没有为此改原控制协议。

后续比赛平台验收应逐项确认：SP 控制及反馈单位正确；309 B 外层 CRC/序号/字节无改变；视频和命中参考共用 50 包预算；长时间 BUSY 不阻塞状态反馈；重新接收能恢复视频；观看 `VideoForward_Debug` 的 started 与 completed 区分计数。无官方记录前，不填写真实链路帧率、延迟、丢包率或“部署通过”。

## 实际编码记录经过固件源码的串联回放

早期 smoke 另取实际 `VideoSender` 输出的一份冻结记录，**155 包、47895 B**，SHA256 为 `7DCC2754504BACE99B6CD3B0412EF3A01F59309B9E862ACAEA694213644903A1`。输入快照和两个转发输出统一放在本机工作区 `2027下位机串联验证/`，没有把原始记录或构建产物塞入仓库。此轮保留历史，最终串联验收使用下述独立 v3，不能跨轮拼接结果。

两轮分别按 64 B 和 1 B 切入实际 `video_usb_mux.c`，每个视频包前混入一个有序、CRC 正确的 SP/29 B 控制帧，再运行实际 `video_forward.c` 的队列及 DMA 状态机。每轮均接收正确的 155 条控制、155 个视频包，并完成 155 次 UART TC；输出逐字节等于冻结输入，SHA256 相同，CRC 错误、队列溢出、TX 错误、DMA 超时均为 0。每轮 13990 次断言。这里只新增回放测试入口，没有修改固件实现，也没有将两轮回放算作新编码或硬件采集。

需要复现时，在本目录执行，两个参数使用自己的冻结记录和**仓库之外的工作目录**：

```powershell
./tests/video_forward/replay.ps1 -InputPackets '输入记录绝对路径.bin' -OutputDirectory '工作目录绝对路径'
```

脚本会只构建主机测试，运行两种分包回放，并在指定工作目录生成 `forwarded-64.bin`、`forwarded-1.bin`、`replay-summary.json`。输出还可送入终端真实组帧器与解码器，完成同一 SHA 的上下游串联核验。HAL/DMA/IRQ 仍为主机替身；不能把虚拟发送时刻当真实串口吞吐或官方延迟。

最终 **v3** 使用独立冻结输入 `2027上位机本机验证/typed-encoder-v3.bin`，**150 包、46350 B**，SHA256 为 `34437D232BAAE38B698E6C7B2FEE9190F1E23A22F02EA8697C5F8F16AC73C3E9`。按同样的 64 B / 1 B 切分各运行一轮，每轮 150 条 SP 控制全部按序通过、150 个视频包完成 TC、13530 次断言；输入和两份输出 SHA256 相同，CRC/溢出/TX 错误/DMA 超时均为 0。输出单独保存在 `2027下位机串联验证-v3/`；本说明的验证 JSON 以 `final_v3` 单列记录，不覆盖早期 155 包轮。v3 仍为实际源码配合主机 HAL/DMA/IRQ 替身，没有修改固件实现，也不扩大原 34 用例的结论范围。

## Luojiafox 1.0.0 收尾时补充的构建验证

2026-12-19 后续核验找到 Windows Visual Studio 自带的 Ninja 1.12.1，因而“本机没有可用Ninja”已解除。使用此真实Ninja显式配置云台、底盘，两板均仍在工具链 `find_program(armclang)` 失败；Windows常见安装位置与现有Ubuntu维护VM都未找到 ARM Compiler 6 的 `armclang/armar/armlink/armasm/fromelf`。没有换用另一套工具链就称ARM固件通过。

维护VM是Ubuntu22.04.5、GCC11.4，已进一步执行上游原 `tests/run.py`：独立头文件、UI与内存池通过，随后因Linux LP64的64位typedef与固件手写类型冲突失败。只加测试侧LP64适配后，全部既有用例的21个PASS组通过，但原 `invSqrt` 在LP64上有3条 `long`宽度引起的警告，保留这轮局限。

最终又完成无类型替身的ILP32/SSE入口：`python3 tests/host_portable/run_ilp32.py --cc gcc --sysroot <隔离32位开发目录> --out <JSON路径>`。它先真实编译并运行探针，确认 `pointer=4,long=4,int64=8,FLT_EVAL_METHOD=0`，然后执行不改断言、不改源码的原有全部宿主用例；**21个PASS组全部通过，0警告**，包含272采样/2712ms起立轨迹导出。仅默认x87的32位试跑在原 `control.c:784` 精确float断言失败，明确SSE声明精度后完整通过，失败日志仍保留。

这次没有往系统安装multilib元包或升级现有编译器。普通apt模拟会移除aarch64交叉工具，未执行；最小开发包初次下载因旧索引404失败，未安装；更新索引后模拟又会升级基础库，仍未执行。最终仅下载5份Ubuntu dev/runtime包，解到独立 `/tmp` sysroot；aarch64与native GCC版本不变。复现、明确参数和早期LP64入口见 [宿主验证说明](../tests/host_portable/README.md)。

生产1148份上游基准文件没有因这次补测再改动，新增的只是测试入口和说明。以上解除宿主组件验证的旧GCC阻塞，不表示ARM代码生成/链接、STM32中断时序或官方平台已经验收；原 `invSqrt` 也没有新增独立数值精度实验。
