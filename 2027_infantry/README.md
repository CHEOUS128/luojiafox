# 2027 轮腿步兵参赛准备

旧全向轮版本在 [2026_infantry](../2026_infantry/README.md)，此目录是独立的新版本。本轮准备源码和本机验证，尚未连接官方比赛环境。

| 部分 | 位置 | 本轮用途 |
| --- | --- | --- |
| 上位机 | [autoaim/my_lf_INF_20261025](autoaim/my_lf_INF_20261025/README_2027.md) | 图像识别、跟踪、预测、SP 指令、工业视频和命中参考 |
| 下位机 | [lower-machine/04balance_firmware_review](lower-machine/04balance_firmware_review/README.md) | 指定轮腿版本，保留控制本体，加入云台转发 |
| 接收端 | [Custom Terminal/luojiamaster](../Custom%20Terminal/luojiamaster/README.md) | 兼容旧视频，解复用新视频，显示对应帧的命中参考 |

## 本轮到底接了什么

“双视频”仍沿用 2026 架构：官方图传是一条；上位机编码的工业相机视频经自定义数据通道到终端，是另一条。没有把两条视频都挤进新转发模块。终端原有两路切换、地图、队内标点与游戏玩法保留。

```text
官方相机接口 → 识别四角 → PnP → Target 跟踪 → Planner → SP 29B 控制
                同帧图像与帧号、参考分 ↓
             H264 编码 → typed 300B → 0x0310 外帧 309B
                                      ↓
                         云台 USB 混流接收、USART6 DMA 透明转发
                                      ↓
                     官方自定义字节块 → 终端重组、解码、显示
```

`SP` 控制与视频共流但分别校验；下位机不计算命中参考，也不解析 H264。所有视频分片共用原来的包率预算，不另开无限带宽通道。

## 上位机相对 2026 的改动

1. **帧与时间配对**：上一 GPU 槽返回的识别结果，带回它自己的帧号、时间和姿态；不再拿当前帧的时间配给上一帧结果。
2. **预测时间**：明确从观测补到决策时刻与配置延迟，只补一次，再计算弹丸飞行时间；无效弹道不输出有效计划。原 Target 已有的成功观测计时修复保留。
3. **命中参考**：用估计的瞄准误差、平动预测负担、转动预测负担，复用游戏统一公式。它是参考分，不能写成经过统计校准的命中概率，不参与控制和开火。
4. **视频同步**：发送与该次识别对应的原图；编码后用 PTS 找回源帧信息，终端也用解码 PTS 找回同帧参考分。
5. **新控制协议**：匹配轮腿固件的 SP 29B 命令与 43B 反馈。不能把 2026 的 32B 命令直接发给新固件。

没有往算法里增加自己的引擎位置、对手真值、真实速度、未来动作。没有将游戏专用的笛卡尔关联门、理想噪声或 JS 镜头执行器硬搬进参赛代码；因此不能称完整参赛程序已经和游戏同构。详见 [上位机边界](autoaim/my_lf_INF_20261025/README_2027.md#与游戏的对应边界)。

## 下位机来源和改动范围

来源：[whu_legged_wheeled_robot](https://github.com/whu-rm-luojiafox/whu_legged_wheeled_robot/tree/497736532e6b3d938a88dd84a12b813f8126e1e0/04balance_firmware_review)，固定提交 `497736532e6b3d938a88dd84a12b813f8126e1e0`。只取 `04balance_firmware_review`，没有放入另外几个旧版本。

底盘、平衡、云台控制参数、IMU 与任务调度本体保留。接入修改集中在 USB 实际收包长度、SP/视频分帧、DMA 转发、UART TC 收尾及构建清单。具体文件与测试见 [转发说明](lower-machine/04balance_firmware_review/docs/custom-video-forward.md)。原有上游文档、第三方许可证仍保留；其中的历史实车文字不代表本次任务进行了实车部署。

## 在这台 Windows 上复核

进入本目录后：

```powershell
# 原归档与上游控制本体完整性
python tools/verify_layout.py
# 上位机核心，不需要 CUDA；需要 VS2022 x64 C++、CMake、Ninja、Windows x64 OpenCV
# 首次自动下载固定版本Eigen/yaml-cpp并核对SHA；把第二个参数改成自己的OpenCV目录
cmd /c autoaim\my_lf_INF_20261025\tests\host_2027\verify_windows.cmd "$env:TEMP\luojiafox-2027-checks" "C:\opencv\build"
# 下位机转发的宿主测试，不是 ARM 整固件编译
powershell -ExecutionPolicy Bypass -File lower-machine\04balance_firmware_review\tests\video_forward\run.ps1
```

若 `python` 打开商店，使用已安装的 Python 解释器，不要把空别名当成测试通过。终端源码和测试入口见 [命中参考接收说明](../Custom%20Terminal/luojiamaster/部署教程/2027命中参考接入.md)。本次实测结果、阻塞及部署检查统一见 [开发记录](开发记录.md)。

上位机宿主检查的两个可选参数依次为输出目录、包含 `OpenCVConfig.cmake` 的 OpenCV 目录；不传第二项时依次读取 `OPENCV_ROOT`、`OpenCV_DIR`，最后尝试当前用户的 `Downloads/opencv/build`。自定义DLL布局可设 `OPENCV_RUNTIME_DIR`。第一次需要联网，准备好的缓存保留后可离线重跑；默认依赖落在游戏的 `_deps`（不会提交Git），也可设 `LUOJIAFOX_DEPENDENCY_ROOT` 使用独立缓存。原维护机缓存不是新电脑的前提。

## 后续进入比赛环境的顺序

先核对官方输入输出接口、相机参数和 IMU 坐标方向，再构建 CUDA/TensorRT 识别程序与 ARM 固件。上游缺省弹速是 19.9，游戏历史实验为 22；必须以官方实际配置为准，让反馈与弹道一致，不在上位机伪造反馈值。

然后验 SP 控制/反馈、部分写入、断线、双视频、丢包恢复与真实端到端延迟，最后才进行官方视频回放和命中对照。原 IO/CMake 的 aarch64 依赖不能直接用于 4060 的 x86_64 Ubuntu。原下位机的导数字段未被控制器使用、指令超时处理及 RX 分支问题也需在联调前确认。当前准备版不能据本机测试直接宣布“已部署可参赛”。
