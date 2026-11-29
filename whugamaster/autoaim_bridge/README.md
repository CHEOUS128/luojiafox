# whugamaster 游戏观察、追踪与预测进程

这是 whugamaster 的独立游戏观察进程。输入来自游戏投影的可见四点、镜头参数与公开的自身镜头位置，输出只用于虚拟视角。程序不含相机采集、串口、网络、实体控制或发射输出。旧 `bin/whuga-autoaim-worker.exe` 保留给既有实验页；新版本构建为 `bin/whuga-autoaim-game.exe`，不覆盖旧进程。

## 实际复用与适配

复用 `../../autoaim/my_lf_INF_20261025` 中的算法。2026-11-29 已按用户授权修复原目录的 Target 观测时间、单板速度覆盖和 EKF 三维诊断越界；原观测噪声和比赛运行参数保留。游戏继续使用单独生成的适配副本。直接编译 `armor.cpp`、`extended_kalman_filter.cpp`、`math_tools.cpp`、`trajectory.cpp` 及 TinyMPC 的 `admm.cpp/tiny_api.cpp/rho_benchmark.cpp`；未引入原任务整体的 CUDA/IO 依赖。

原 Solver 通过 CMake 生成游戏副本：按每块实际板的 `width/height` 解算，板面倾角为游戏直立板的 0。姿态拟合保留原 PnP 候选，比较观测射线周围可见的整个半球。IPPE 在特定正面视角产生非有限结果时，改用 ITERATIVE 备用解并校验，避免合法板污染跟踪。生成文件在 `build-utf8/generated/game_solver.cpp`。站姿与低姿尺寸由同一个模型 Catalog 导出，刚性板的物理尺寸不会随车身高度压缩。

`game_tracking.cmake` 生成 Tracker/Target 与对应头文件。辅助单板 KF 按相邻成功观测的实际时间更新，切板或长间隔时重置；它仅作诊断，不覆盖整车中心速度。整车 11 维 EKF 保留，游戏观测改为笛卡尔板位置和法向角，关联也使用位置及法向误差，消除围绕地图原点计算球坐标的依赖。针对当前理想四角采用 5 mm 位置标准差、1°法向标准差；这些数值不能用于评价图像识别误差。

游戏确认要求至少 3 帧且经过 120 ms；短失从最后匹配起最多 180 ms，间隔超过 350 ms 重新确认。输出 `matchedThisFrame`、`lastMatchAge`（秒，无匹配为 null）、`controlEligible`。`valid` 仍仅表示有数值结果，不能代替可靠锁定状态。

浏览器 `web/aim-control.js` 在动画帧里驱动镜头：只有确认后的可靠输出能首次接管，短失减弱并在 180 ms 内退出，重新捕获平稳衔接。正常结果之间最多等待 400 ms，解决低帧率时尚未收到下一次结果就频繁退出的问题；这与已确认的观测丢失分开处理。采用最短转角、180°/s 转速和 900°/s² 加速度上限，异常大跳需要后续一致观测；用原 Planner 的 `yawRate/pitchRate` 做前馈。Host 已补偿的延迟从结果年龄中扣除，避免重复计龄。失锁时 R 保持开启，玩家可手动找目标；再次 R 完全关闭。

原 Planner 生成 `build-utf8/generated/game_planner.cpp/.hpp`：保留原运动预测、候选板选择、重力轨迹和 TinyMPC 计算；只在候选板取位置时减去规划起点，使位置相对当前弹丸起点而速度仍是固定世界速度。另加原首次飞行时间计算缺少的无解/零距离守卫，以及 TinySolver 资源析构。CMake 对每一处替换检查匹配数量，原文件漂移时停止构建。

Tracker 原头文件会间接包含不参与本任务的相机和 CUDA 类型；`shims/tasks/omniperception/perceptron.hpp` 只转发原 `DetectionResult` 定义，避免这些无关依赖。MSVC 额外预包含原代码实际使用的标准库 `numeric/tuple`。日志实现改为 stderr，保持 stdout 为 JSON。

没有接入 YOLO 网络：可见四点代替识别输出，敌方位置、速度、对象 ID 不会进入输入。无 `prediction` 时仍输出当前估计装甲的纯视线方向；有 `prediction` 时输出原 Planner 的 MPC 角度及预测参考角。`Plan.fire` 不作为输出，也不接自动发射。合成四点是游戏理想观测，不能把结果称为真实图像识别验证。

## 构建

本机复用 `C:/Users/CH/Downloads/opencv/build` 的 OpenCV 4.12 Windows x64 和仓库中已有 spdlog 1.17.0。Eigen 3.4.0、yaml-cpp 0.8.0、nlohmann/json 3.11.3 只下载到本目录 `_deps`，不会安装系统包。

先运行 `prepare-dependencies.ps1`，再运行 `build.cmd`。后者使用 VS2022 Community x64、CMake 和 Ninja，只构建这个进程。可传入独立输出目录，不影响正在使用的 `bin`。构建用 UTF-8 控制台和 `build-utf8` 目录重新探测 MSVC 的依赖输出前缀，并显式跟踪生成头文件，避免类布局改变后复用旧对象。异地 OpenCV/spdlog 路径可用 `OPENCV_ROOT/SPDLOG_ROOT` 指定。

新产物是 `bin/whuga-autoaim-game.exe`、`planner-standard3.yaml` 和同目录 OpenCV DLL。`--help`/`--version` 显示 `whuga-game-rigid-armor-20261129-v4`。`record-build.ps1` 把来源、适配、生成文件和二进制 SHA256 写入 `game-source-manifest.json`；旧 `source-manifest.json` 保留。运行时临时配置在本进程 `runtime/PID` 下，退出时清理。

`planner-standard3.yaml` 是原配置的只读拷贝。进程仅从中读取 `max_yaw_acc/Q_yaw/R_yaw/max_pitch_acc/Q_pitch/R_pitch/fire_thresh/decision_speed`，分别保持原标准配置的 MPC 数值。理想游戏的 yaw/pitch 标定偏置明确设为 0，原高低速附加延迟设为 0；本次请求的延迟由 Host 以模拟秒显式提供。Planner 实例在进程内持久复用，跟踪 reset 不会反复创建两套 TinySolver；退出析构释放。

## 进程协议

stdin 每行一个 JSON，stdout 对应返回一行 JSON，UTF-8。协议 `schema` 固定为 `whuga-observation-v1`；每个进程只处理一个 session，切换 session 必须 `reset:true`。Host 以 session 隔离进程。

输入字段：

- `session`：32 位十六进制字符串；`seq`：递增整数；`time`：递增模拟秒；`reset`：是否重建跟踪状态。
- `camera`：`width,height,fx,fy,cx,cy`，都是本张观测的像素坐标参数。内部同比例映射到原 Tracker 固定的 1280×1024 中心参考，不改变射线。
- `yaw,pitch`：镜头实际光轴的游戏弧度；yaw=0 看 +X，正 yaw 朝 +Z，正 pitch 向上。游戏控制值中的 5°偏置由浏览器适配层处理，本进程不再减/加。
- `armors`：最多 64 块，字段为 `points`（TL、TR、BR、BL 的四点像素）、`color`（blue/red）、`number`（游戏类别：1/2/3/4/5/7哨兵/8前哨/9基地）、`type`（small/big）、`width,height`（这块游戏面板实际米数）。同帧只传敌方同一种颜色。
- 可选 `observer:{position:[gameX,gameY,gameZ]}`：本张观测的镜头自身位置，单位米。仅该公开自身位姿用于坐标转换，不提供敌方真值。新增/取消此字段会自动重建跟踪，防止混合两个坐标约定。
- 可选 `prediction:{speed:22,gravity:9.7833,delaySeconds:0..0.5,origin:[gameX,gameY,gameZ]}`：必须同时提供 observer。由 Host 注入单一游戏 profile，速度及重力与当前原 `Trajectory` 严格一致，无阻力。origin 是规划请求时的自身镜头/弹丸起点，可不同于观察时位置。进程复制 Target，按 delaySeconds 预测，再调用原 `plan(Target, speed)`；不用读取墙钟的 optional 重载。

不接受敌方游戏真值位置、真值速度或持久对象 ID 作为估计输入。游戏世界到原算法世界为 `(gameX,-gameZ,gameY)`。提供 observer 时 position/center/velocity/armors 都在固定 auto 世界；不提供时保持旧版当前相机原点约定，只用于兼容原观察实验。正式移动镜头的预测必须提供 observer。

输出字段：`schema,build,source,seq,time,status,valid,processingMs,coordinateFrame,predictionApplied`；有目标时另有 `yaw,pitch,position,center,velocity,number,selectedArmor,armors`。无预测 source 为 `luojiafox-cpp-game-geometry`。有预测为 `luojiafox-cpp-game-geometry-planner`，yaw/pitch 为原 Plan 的 MPC 角度，两轴均取负转换成游戏光轴；`predictedTargetYaw/Pitch` 为原 `target_yaw/target_pitch` 的同一转换。游戏控制 pitch 的 +5° 仍由浏览器适配，worker 不重复处理。

预测附带 `planControl,predictionStatus,projectileSpeed,gravity,predictionDelaySeconds,plannerConfigSource`。`flightTime` 是桥接在原 Planner 首次 `Trajectory` 计算处记录的飞行时间诊断，不是原 Plan 字段，也不是另一次迭代后的精确相交时间。无解返回 `valid:false,predictionStatus:unsolvable`，不输出 yaw/pitch。非法输入返回 `status:error,valid:false,error`，进程仍可接下一帧。没有 `fire/shoot` 输出。

`detecting/temp_lost` 也可能 `valid:true`；前端同时检查状态、匹配年龄及 `controlEligible`。游戏时间推进估计，电脑实际耗时只进入 `processingMs`；镜头控制使用浏览器单调时钟，避免混用两种时钟。

## 验证

运行本目录 `tests/verify.cmd` 可复查游戏姿态、采样率、旋转、观测时间、预测和镜头闭环。`game-pose.cjs` 覆盖 1921 种站立/低姿、四兵种板面和相机姿态（含精确正面退化回归），`game-tracking.cjs` 覆盖 542 条断言（含整体平移和穿过地图原点），`AimControlTest.cjs` 覆盖镜头接管与转动边界。几何读取实际 C# 模型 Catalog，不另写一套尺寸。

`game-closed-loop.cjs` 用上一帧实际镜头生成下一帧观测，覆盖往返、100/120/200 ms、抖动、自身移动、遮挡、3 秒一圈的四板旋转启停及低姿板。2026-11-29 的 15 场共 3079 帧：14 场规定精度通过，突然反向压力场景稳定性通过、精度未过。角点几何可见性并非 GPU 遮挡，未来板中心残差也不是实际游戏命中率。另用 `../tests/ObservationTest.cjs` 和浏览器实际执行 WebGL，共 42 项画面检查通过。详细过程和结果持续记在 [开发历史](../开发记录/自瞄开发历史.txt)。

测试只启动独立本地进程，不建房、不联网。`node tests/worker-smoke.cjs` 默认检查保留的旧 worker；设置 `WHUGA_WORKER_EXE` 为新 game.exe 可跑同一 61 项旧观察回归，包括投影恢复、镜头旋转、面板尺寸、原状态机、模拟时间重复和非法输入恢复。

`node tests/game-prediction.cjs` 对新进程检查固定世界估计、移动相机不虚构目标速度、观察与规划起点分离、运动目标提前量、22/g独立重力轨迹、规划不污染 live Target、无解/异常 profile 和兼容观察模式。当前 39 项通过；移动相机且世界目标静止的估计速度约 `3.9e-7 m/s`。这是软件接口与已知游戏几何测试；Host/浏览器正式入口联调另行记录。

## 依赖许可与来源

`bin/licenses` 保留所用依赖的许可文本。Eigen 基础代码为 MPL2，yaml-cpp、nlohmann/json、spdlog 及其 bundled fmt 为 MIT；OpenCV 使用其所附许可和第三方声明。原自瞄源码继续遵循原项目的许可与来源说明。

新下载文件的固定来源和 SHA256 写在 `prepare-dependencies.ps1`，构建过程核验哈希。`_deps/build` 是本机准备文件，不应当成需要人工转移到车上的材料；游戏运行只需本进程产物及运行依赖。
