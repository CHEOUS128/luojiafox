# 2027 上位机准备版

此目录由 2026 上位机完整复制后单独升级。原版本保存在仓库 `2026_infantry`。

## 已落实的部分

1. A1 检测槽配对：完成的 GPU 结果带回它自己的帧号、采集时间和采集姿态；Tracker 与 Solver 使用这些值。预热/提交失败不再冒充“检测到空画面”。真正完成但没有装甲的观测仍送入 Tracker。
2. `Planner::plan_at`：从观测时刻预测到显式决策时刻与配置延迟，随后使用非 optional Planner 只补飞行时间。避免外部补完年龄又走 optional overload 重补。对首轮零距离、不可解或非有限弹道停止输出有效控制。
3. `reference_header` 从已有 Target 估计、Planner 结果、云台板 IMU 姿态及配置装甲尺寸计算 `aim-reference-v1`。参考视线使用决策前最新反馈快照，不再次消耗采图姿态队列；超过 200ms 没有新姿态便清空分数。它只是“命中参考”，不是统计校准概率；不参与开火或转头决策。没有加入游戏真值。
4. 工业视频与分数使用同一捕获帧号。主循环保留有限图像缓存，编码用 AVPacket.pts 回查源帧，不能拿当前循环图像顶替上一检测槽。视频线程独立编码；输入仅留最新，发送仅允许一个完整访问单元在途。丢弃已编码参考帧后强制下一 I 帧。
5. typed 数据放在原 `0x0310` 的 300B 内：64B 固定头和最多 236B H264 分片。继承 309B 外帧校验和透明转发，所有分片共用原包率预算，逐包至少间隔 20ms。offset32 的 `basis_ns` 是参考所需最老观测的源时间，即 `min(图像采集时间,最新姿态接收时间)`，不是计算完成时间。源端在最后出队按这个最老时刻更新源处理年龄；图像或姿态任一超过 200ms 清除分数有效位。
6. 2027 固件控制接口已适配为 `SP + mode + 6个rad浮点 + CRC16`，共 29B；反馈 43B。反馈 yaw 为 rad、pitch 为 degree，分别转换，弹速保持固件实际返回值，不伪造 22m/s。CRC 覆盖帧头和载荷、不含尾部 CRC，低字节在前。

默认入口仍是 `src/standard_mpc.cpp`；部署时显式传 `configs/standard3.yaml`。其中开启 `video_typed_payload:true`。`bash scripts/run_2027.sh` 只从自身项目目录启动这个入口，历史自启脚本已转入此处，未实际安装或启动服务。历史 compression-war profile 仍使用 legacy 格式，不与 typed 混用。2027副本禁用旧二进制回退，旧版完整留在2026归档。

## 与游戏的对应边界

- 保留原 2026 Target 成功观测计时修复和跟踪/预测主体。
- 本次没有硬搬游戏笛卡尔关联距离门：原 Tracker 的混合评分及 YPD 噪声与游戏不相同。
- 没有把 JS 镜头执行器覆盖到固件。新固件目前只消费 yaw/pitch，传送的速度/加速度字段尚未被下位机执行；不能称完整 MPC 执行链与游戏同构。
- 反馈姿态当前按上位机收到时刻打戳，下位机没有源姿态时戳。A1 解决检测图像槽配对，不证明所有 IMU 时间已完全同步。
- 当前 `standard3.yaml` 内外参继承原工程，新虚拟相机内参、相机与云台板 IMU 方向、控制角原点必须在比赛环境核对。固件默认缺省弹速为 19.9，而游戏历史测试为 22；应按官方配置一致设置两端。
- 不把历史游戏命中率附会为此版本已在正式比赛测得的成绩。候选关联门、UV、IMM 等未合并。

## 本机验证

Windows 运行 `tests/host_2027/verify_windows.cmd`，参数1是可选外部 build 目录，参数2是 OpenCV 目录（包含 `OpenCVConfig.cmake`）。也可设 `OPENCV_ROOT` 或 `OpenCV_DIR`；未指定时只尝试当前用户的 `Downloads/opencv/build`，不再固定 CH 路径。自定义DLL目录可设 `OPENCV_RUNTIME_DIR`。默认 build 在 `%TEMP%`，测试不写回归档。

脚本先调用游戏既有 `prepare-dependencies.ps1 -SkipJson` 下载固定Eigen3.4.0、yaml-cpp0.8.0并核对原SHA，再开始配置；新clone不需要维护机已有 `_deps`。此宿主不使用json，游戏准备脚本不加开关时仍包含原json3.11.3。默认缓存仍是游戏 `_deps`，可设 `LUOJIAFOX_DEPENDENCY_ROOT` 隔离。下载到临时文件，校验成功才替换缓存；yaml-cpp主网址连接失败时可使用GitHub官方codeload端点，版本和SHA均不变。Windows PowerShell的哈希/ZIP实现不依赖从另一版本继承的模块自动发现。

2026-12-19 已实际编译本目录 Target、Planner、TinyMPC 核心和命中参考适配，运行 **9579 项检查**：1712 次成功提交、288 次拒绝提交、245 次完成空观测；并检查延迟只计一次、SP 29/43B 与 CRC、64/236B typed 结构、图像和姿态过期清空、参考分连续单调及 Planner 非法弹道保护。实际 `video_sender.cpp`、`gimbal.cpp` 也完成 MSVC 编译。

先把实际 `video_sender.cpp` 与终端现有 FFmpeg 静态库链接并执行，发现该依赖只带解码，明确报 `VideoSender: no H.264 encoder available (need libx264)`。随后从 [FFmpeg 官网列出的 Windows 分发来源](https://ffmpeg.org/download.html) 获取 [Gyan full-shared 9.1 开发包](https://www.gyan.dev/ffmpeg/builds/)，核对发布 SHA256，依赖和 GPLv3 LICENSE 只保存在外部测试目录，没有替换终端依赖或加入仓库。

用该外部 libx264 亲自运行本目录实际 VideoSender，最终独立批次记录 **150 个 309B 包、65 个源帧号，最短出队间隔 29.4814ms**。每包检查外层 CRC、PTS 对应的源帧号/采集时间以及参考值 0.73。额外验证 **27 个过龄输出包清空有效位、1 次编码 AU 超限后重新出现完整 IDR NAL5**；模拟下游拒收触发 `request_keyframe()` 后也实际出现完整 IDR。末尾未收齐的 AU 应由终端直接丢弃，不能凑成假完整画面。

首个共享 fixture 与后续扩展测试使用不同文件并固定 SHA256，不能把不同批次包数拼接成同一实验。最终批次 `typed-encoder-v3.bin` 与 `video-v3-result.json` 保存在外部验证目录；工程中的验证总报告提供固定输入索引。

本机没有编译/运行完整 CUDA/TensorRT 识别入口，也没有连接官方环境。这些不在上述“通过”范围内。宿主测试使用仓库 Custom Terminal 下既有 Eigen/yaml-cpp/spdlog 和本机 OpenCV；`CMakeLists.txt` 可调整 OpenCV 位置。`video_checks.cpp` 只构造测试图像；成功后的 309B 逐包记录用于解码验收，不进入正式输入。

本机排障记录：TinyMPC 的代码导出器依赖 POSIX `dirent.h`，Windows 宿主测试不编译该导出器，只编译实际 MPC 运行核心；Linux 原入口没有因此删减。MSVC 对队列构造函数默认 lambda 的实例化报错，改为显式空回调，行为不变；旧 FF 辅助结构改用跨编译器 `#pragma pack` 保持原 16/32B 布局，正常 SP 传输仍使用明确的字节编码。外部 FFmpeg 下载单连接缓慢，采用 12 个 HTTP 字节范围并发下载，合并后完整 SHA256 匹配才解压。

超限测试第一次错误地只等待后续空白画面中的 I 帧，忽略恢复已在前面的噪声画面发生，因而误报测试失败。修正为在超限之后检查任意完整访问单元中的真实 NAL5，再单独请求一次 IDR 验证下游拒收恢复；上述最终统计来自修正后的独立批次，不回填之前失败批次。

## 部署前待验

- Ubuntu x86_64/CUDA/TensorRT 版本和模型 engine 重建；原工程 IO/TensorRT 仍有 aarch64 SDK、库路径硬编码，需按官方接口选裁剪后的依赖，不能直接把 Jetson 二进制放在 4060 电脑运行。
- 新固件与上位机 SP 实际串流、两种数据混流、断连恢复及手动开火模式；原固件缺少指令年龄超时清空，保留本体时应作为联调项确认。正常短写仍从已知偏移继续；若 serial.write 抛异常且前缀是否已写出未知，上位机锁定传输并退出，检查后重新启动，禁止假设写出 0B 后继续重发。
- 官方链路的 typed H264 时延、丢片 IDR 恢复和带宽；本机实际编码/转发替身/终端解码已通过，不能替代官方通道。终端新源码支持 legacy 与 typed 两种格式，原1.8.0成品不能直接识别新 typed，尚未以候选覆盖发布版。
- 源处理年龄加“终端接收后经过时间”仍只覆盖已知年龄，不能包含未知网络传输时间；没有跨机时钟映射时不声称总采集年龄已低于 200ms。时间字段是源单调时钟，禁止跨机直接相减。
- 用官方视频和反馈回放检查识别四角约定、IMU/图像时序、参考分表现；通过后再部署参赛。
