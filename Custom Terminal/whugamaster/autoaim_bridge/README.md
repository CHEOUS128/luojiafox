# 当前适用范围｜2026-12-03

本仓库的原参赛代码用于RM虚拟比赛；这里的图像、镜头、云台、通信与裁判接口按比赛软件协议理解。

本文下方保留已有算法结构、构建、协议和历史实验说明。本轮是建筑游戏规则整合：**正常车辆自瞄链路保持；建筑R不接；飞镖/无人机岗位算法不接。** 协议能接受前哨/基地类别号，不代表正常浏览器已向R接入建筑观测。

QQ包中的本文件供查阅；下方研究、vendor源码和原始实验链接以[GitHub完整源码](https://github.com/CHEOUS128/luojiafox/tree/main/Custom%20Terminal/whugamaster)为准，普通运行包不附带这些大数据和构建缓存。

目前正常HUD显示“命中参考”：按当前误差、估计平动和转动预测量用统一公式计算，静止跟准可到100%；失锁、确认中、过期或姿态重置清空。原`quality.probability`与`validated:false`校准失败证据仍保留，历史段落的“校验未通过”不是现在参考值的显示门槛；它也没有变成统计概率。定义见[数据边界与自瞄研究](../docs/04_数据边界与自瞄研究.md)。

- 新队员先看[运行包教程](../docs/01_运行包新手教程.md)，无需编译worker。
- 开发者看[源码与构建](../docs/02_GitHub源码与构建.md)。`OPENCV_ROOT/SPDLOG_ROOT`是CMake缓存项，已有脚本不会自动把同名Windows环境变量转成这些参数。
- 建筑的渲染/碰撞/规则合同与车辆算法输入分开，实际新实现见[本轮规则说明](../docs/03_建筑规则与当前实现.md)和[发布记录](../开发记录/建筑规则整合_20261202/发布记录.txt)。
- 三阶段全部研究的旧报告/源码快照/原始记录保留，所有候选仍未发布；见[自瞄研究统一入口](../开发记录/自瞄研究/README.md)。九类研究构建宏互斥，同一family内部运行选项才可按CMake允许范围组合。

## 以下为既有进程说明（原文保留）

# whugamaster 游戏观察、追踪与预测进程

这是 whugamaster 的独立游戏观察进程。输入为可见装甲四点、采图时间、镜头朝向与配置，输出只用于虚拟视角。程序不含相机采集、串口、网络、实体控制或发射输出。旧 `bin/whuga-autoaim-worker.exe` 保留给既有实验页；新版本构建为 `bin/whuga-autoaim-game.exe`，不覆盖旧进程。

**v6 输入对齐。** 正式链路只接受原比赛已有的装甲观测、采图时间、镜头朝向和配置。v5 旧适配曾接收自身镜头位置；v6 已移除它，且拒绝 `observer`、`prediction.origin`、己方真实速度和敌方真值。坐标参考为 `rotation-stabilized-camera-origin`，不再称固定地图世界坐标；多帧估计速度为表观相对运动，不能唯一拆出双方世界平移。输出 `inputProfile=competition-observation-v1`，新质量域为 `whugamaster-original-input-v2`，旧 v5 校准不能据此显示百分比。原参赛目录及 vendor 快照未改。

## 实际复用与适配

游戏持有 `vendor/luojiafox_autoaim` 的独立算法副本，来自仓库提交 `bf4094f1752e6aafc74a0a758bdb6f07a9be7ff7` 的 `autoaim/my_lf_INF_20261025`。32 个必要源码、头、配置和 LICENSE 的复制时 SHA256 记录在 `vendor/source-manifest.json`；本轮不修改外层原参赛目录，构建也不再读取它。先前时间修复已包含在此基线里。游戏几何、噪声和时间适配继续显式生成，不写进上游快照。未引入原任务整体的 CUDA/IO 依赖。

原 Solver 通过 CMake 生成游戏副本：按每块实际板的 `width/height` 解算，板面倾角为游戏直立板的 0。姿态拟合保留原 PnP 候选，比较观测射线周围可见的整个半球。IPPE 在特定正面视角产生非有限结果时，改用 ITERATIVE 备用解并校验，避免合法板污染跟踪。生成文件在 `build-stage/generated/game_solver.cpp`。站姿与低姿尺寸由同一个模型 Catalog 导出，刚性板的物理尺寸不会随车身高度压缩。

`game_tracking.cmake` 生成 Tracker/Target 与对应头文件。辅助单板 KF 按相邻成功观测的实际时间更新，切板或长间隔时重置；它仅作诊断，不覆盖整车中心速度。原整车 11 维 EKF 动态模型保留，游戏观测仍明确适配为笛卡尔板位置和法向角；这些量仅由四角与已有朝向推导，不使用地图位置。该观测方程与原比赛球坐标观测仍有区别，不能把它直接当成原数学组件完全未变。针对当前理想四角采用 5 mm 位置标准差、1°法向标准差；这些数值不能用于评价图像识别误差。

游戏确认要求至少 3 帧且经过 120 ms；短失从最后匹配起最多 180 ms，间隔超过 350 ms 重新确认。输出 `matchedThisFrame`、`lastMatchAge`（秒，无匹配为 null）、`controlEligible`。`valid` 仍仅表示有数值结果，不能代替可靠锁定状态。

浏览器 `web/aim-control.js` 在动画帧里驱动镜头：只有确认后的可靠输出能首次接管，短失减弱并在 180 ms 内退出，重新捕获平稳衔接。正常结果之间最多等待 400 ms，解决低帧率时尚未收到下一次结果就频繁退出的问题；这与已确认的观测丢失分开处理。采用最短转角、180°/s 转速和 900°/s² 加速度上限，异常大跳需要后续一致观测；用原 Planner 的 `yawRate/pitchRate` 做前馈。Host 已补偿的延迟从结果年龄中扣除，避免重复计龄。失锁时 R 保持开启，玩家可手动找目标；再次 R 完全关闭。

原 Planner 生成 `build-stage/generated/game_planner.cpp/.hpp`：保留原运动预测、最近板选择、重力轨迹和 TinyMPC 计算。v6 移除 v5 的地图起点相减适配，与原 Solver 一致使用旋转稳定的相机原点。保留首次飞行时间无解/零距离守卫、TinySolver 资源析构；另导出同一原参考轨迹采样点的角速度作质量诊断，不把 MPC 执行轨迹导数冒充参考导数。CMake 对每处替换检查数量，源码漂移时停止构建。

Tracker 原头文件会间接包含不参与本任务的相机和 CUDA 类型；`shims/tasks/omniperception/perceptron.hpp` 只转发原 `DetectionResult` 定义，避免这些无关依赖。MSVC 额外预包含原代码实际使用的标准库 `numeric/tuple`。日志实现改为 stderr，保持 stdout 为 JSON。

没有接入 YOLO 网络：可见四点代替识别输出，敌方位置、速度、对象 ID 不会进入输入。无 `prediction` 时仍输出当前估计装甲的纯视线方向；有 `prediction` 时输出原 Planner 的 MPC 角度及预测参考角。`Plan.fire` 不作为输出，也不接自动发射。合成四点是游戏理想观测，不能把结果称为真实图像识别验证。

## 构建

本机复用 `C:/Users/CH/Downloads/opencv/build` 的 OpenCV 4.12 Windows x64 和仓库中已有 spdlog 1.17.0。Eigen 3.4.0、yaml-cpp 0.8.0、nlohmann/json 3.11.3 只下载到本目录 `_deps`，不会安装系统包。

先运行 `prepare-dependencies.ps1`，再运行 `build.cmd`。后者使用 VS2022 Community x64、CMake 和 Ninja，只构建这个进程。可传入独立输出目录，不影响正在使用的 `bin`。构建使用 UTF-8 控制台、独立 `build-stage` 目录，并显式跟踪生成头文件，避免类布局改变后复用旧对象。Eigen/OpenCV/yaml-cpp/spdlog 仍按构建依赖准备；原算法目录已经独立，未额外复制第三方依赖。异地 OpenCV/spdlog 路径可用 `OPENCV_ROOT/SPDLOG_ROOT` 指定。

新产物是 `bin/whuga-autoaim-game.exe`、`planner-standard3.yaml` 和同目录 OpenCV DLL。`--help`/`--version` 显示 `whuga-game-original-input-20261129-v6`。`record-build.ps1` 把输入合同、来源、适配、生成文件、配置和二进制 SHA256 写入 v6 `game-source-manifest.json`；旧 `source-manifest.json` 保留。运行时临时配置在本进程 `runtime/PID` 下，退出时清理。

## 本轮实验开关与可靠率依据

进程默认维持基线；若同目录存在 `game-tracking.json` 则读取 `mode`（baseline/adaptive）、`motionGate`、`qMax`、`gain`、`attackSeconds`、`recoverySeconds`。命令行 `--tracking=baseline|adaptive`、`--motion-gate|--no-motion-gate` 可明确覆盖模式；`--q-max/--q-gain/--q-attack/--q-recovery` 使用等号传值，供独立基准扫参。新模式是否用于正常房间，由逐发命中验收决定，不能仅凭加入开关宣称有提升。

自适应仅在成功匹配观测后依据正确的更新前创新调整平动过程噪声，换板/相位跳变重置；规划或质量评估预测按值副本时不再次适应。旧后验 `last_nis` 仅保留原行为，新增 `innovation.kind=prior_innovation` 区分。机动关联门独立启用，以自身估计速度、角速度及观测间隔给空间门有限增量，空间上限 0.6 米；角度门不变，不接收目标脚本或真值。

预测结果增加 `quality`：有效标志、固定顺序特征、采集/评估时间、帧号、上下文、板宽高、参考角和概率模型。`referenceYaw/Pitch` 是光轴参考角；`referenceYawRate/PitchRate` 来自原 `traj(1/3, HALF_HORIZON)`，与参考角属同一采样，标为 `original-reference-trajectory-derivative`。浏览器和逐发基准都用当前光轴重算角误差，不能把采图前误差当发弹时误差。

固定特征顺序：`uncertaintyNorm, aimYawNorm, aimPitchNorm, observationAge, innovationNorm, switchRecency, speedFlightNorm, turnRateAbs`。它们来自估计未来板不确定性、当前视线偏差、观测年龄、先验创新、换板与表观运动估计。v6 的 `selectedFutureArmor` 按原 Planner 同样的未来最小平面距离规则选板；`estimatedFutureArmorsAuto/predictedImpactPosition` 在旋转稳定相机原点参考中，只是估计诊断，不能直接和地图真值相减或当命中。

同目录可放 `hit-calibration.json`（`whuga-hit-calibration-v1`）：`profileId/featureNames/mean/scale/coefficients/intercept/bounds/sampleCount/validated/conditions`。`bounds` 是与特征同顺序的 `[min,max]` 数组；`conditions` 至少限定 domain、targetNumbers、speed、gravity，另可限定 trackingMode、motionGate、workerBuild。模型未验证、上下文不匹配、失锁、观测超 200ms 或超出标定范围时，`probability=null`。未经校准的质量等级不是百分比，游戏标定也不能直接声称是比赛命中率。

可选 `calibrationPoints:[[rawProbability, calibratedProbability],...]` 在 sigmoid 后作单调分段线性校准，两端取端点值。至少两点，X 必须严格升序且在 0..1，Y 必须单调不减且在 0..1；任何非法点会使完整模型拒绝输出百分比，不能仅跳过坏点。插值和概率合法性由 `tests/probability_mapping_test.cpp` 检查，浏览器和逐发基准使用相同语义。

可选 `supportedProbabilityBins:[[lo,hi],...]` 进一步限制可显示百分比的区间，边界均包含。区间由校准数据的样本支持量确定；校准后的概率未落入任何支持区间时保留模型及 rawProbability，返回 `probability=null`、`calibrated=false`、`reason=insufficient_calibration_support`。空数组意味着没有可显示区间；缺省字段兼容旧模型。非法区间会拒绝模型。

本轮自适应 Q 的训练没有显示收益，因此正式选型不启用它。迁回补丁仍仅为默认关闭的实验候选；机动空间门主要修复游戏适配，不把其收益直接当作原比赛收益。

`planner-standard3.yaml` 是原配置的只读拷贝。进程仅从中读取 `max_yaw_acc/Q_yaw/R_yaw/max_pitch_acc/Q_pitch/R_pitch/fire_thresh/decision_speed`，分别保持原标准配置的 MPC 数值。理想游戏的 yaw/pitch 标定偏置明确设为 0，原高低速附加延迟设为 0；本次请求的延迟由 Host 以模拟秒显式提供。Planner 实例在进程内持久复用，跟踪 reset 不会反复创建两套 TinySolver；退出析构释放。

### 里程碑02的概率发布决定

正式发布的 `hit-calibration.json` 为 `validated:false`，保留 `rejectionReasons`，界面显示“--／校验未通过”。旧规则与继承规则各14700发的线性校准均未通过；复用新规则训练/验证的8项小树及13项合法几何扩展也未通过，没有读取测试集反复调参、放松门限或发布失败分数。研究文件在 `../开发记录/里程碑02_实验数据/08_概率组合候选_未通过`；研究新增发弹0，v2候选没有加入运行时解码。

最终显示以共享 `web/aim-quality.js` 为准：它用当前光轴、尚未补偿的结果年龄，以及公开弹丸规则重新检查。C++原始 `quality.probability` 不能绕过这层检查直接显示。v6输入域必须匹配 `competition-observation-v1` 和 `muzzle-relative-with-motion`；游戏真实平移速度仅叠加到弹丸，永不进入评估器。自身已知C站姿变化只清除旧会话/质量，保留R，不作为数值运动观测。

## 进程协议

stdin 每行一个 JSON，stdout 对应返回一行 JSON，UTF-8。协议 `schema` 固定为 `whuga-observation-v1`；每个进程只处理一个 session，切换 session 必须 `reset:true`。Host 以 session 隔离进程。

输入字段：

- `session`：32 位十六进制字符串；`seq`：递增整数；`time`：递增模拟秒；`reset`：是否重建跟踪状态。
- `camera`：`width,height,fx,fy,cx,cy`，都是本张观测的像素坐标参数。内部同比例映射到原 Tracker 固定的 1280×1024 中心参考，不改变射线。
- `yaw,pitch`：镜头实际光轴的游戏弧度；yaw=0 看 +X，正 yaw 朝 +Z，正 pitch 向上。游戏控制值中的 5°偏置由浏览器适配层处理，本进程不再减/加。
- `armors`：最多 64 块，字段为 `points`（TL、TR、BR、BL 的四点像素）、`color`（blue/red）、`number`（游戏类别：1/2/3/4/5/7哨兵/8前哨/9基地）、`type`（small/big）、`width,height`（这块游戏面板实际米数）。同帧只传敌方同一种颜色。
- 可选 `prediction:{speed:22,gravity:9.7833,delaySeconds:0..0.5}`：由 Host 注入公开弹道参数及观测年龄，不含位置或速度。复制 Target，按一次 delaySeconds 预测，再调用原 `plan(Target, speed)`，不使用读墙钟的 optional 重载。
- `observer`、`prediction.origin`、相机对象里的位置以及装甲对象里的 ID/速度/真值均拒绝，不能仅忽略多余字段。旧实验观察模式仍可不带 prediction。

不接受己方或敌方游戏真值位置、平移速度或持久对象 ID。坐标轴约定为 `(forward,-right,up)`，已有 yaw/pitch 只作朝向旋转。输出 position/center/velocity/armors 都是相机原点的旋转稳定参考；自身移动会反映为表观相对运动。不能仅凭四角唯一判断哪一方在世界中移动，也不能因此宣称已经修好所有自身移动弹道提前量。

输出字段：`schema,build,source,seq,time,status,valid,processingMs,coordinateFrame,predictionApplied`；有目标时另有 `yaw,pitch,position,center,velocity,number,selectedArmor,armors`。无预测 source 为 `luojiafox-cpp-game-geometry`。有预测为 `luojiafox-cpp-game-geometry-planner`，yaw/pitch 为原 Plan 的 MPC 角度，两轴均取负转换成游戏光轴；`predictedTargetYaw/Pitch` 为原 `target_yaw/target_pitch` 的同一转换。游戏控制 pitch 的 +5° 仍由浏览器适配，worker 不重复处理。

预测附带 `planControl,predictionStatus,projectileSpeed,gravity,predictionDelaySeconds,plannerConfigSource`。`flightTime` 是桥接在原 Planner 首次 `Trajectory` 计算处记录的飞行时间诊断，不是原 Plan 字段，也不是另一次迭代后的精确相交时间。无解返回 `valid:false,predictionStatus:unsolvable`，不输出 yaw/pitch。非法输入返回 `status:error,valid:false,error`，进程仍可接下一帧。没有 `fire/shoot` 输出。

`detecting/temp_lost` 也可能 `valid:true`；前端同时检查状态、匹配年龄及 `controlEligible`。游戏时间推进估计，电脑实际耗时只进入 `processingMs`；镜头控制使用浏览器单调时钟，避免混用两种时钟。

## 验证

历史 v5 独立副本与旧 v4 曾比较 92207 个既有字段一致。这证明当时两份游戏适配基线一致，不证明输入与原比赛完全一致；v6 改变了输入与坐标语义，不能沿用该数量作新版本等价结论。历史脚本需配历史冻结程序；新版本以无位置合同和独立几何、时序、逐发数据验收。

`tests/check-core.cmd` 验证先验创新、基线状态不变、有界适应及帧元数据槽契约；包含上一图结果故意绑定当前时间/姿态的负对照和重复延迟补偿负对照。该 CPU 检查没有修复或替代原 YOLO 完整入口。`tests/motion-gate.cjs` 用真实 worker 验证全速反向新旧门的区别，以及错相位和远离群仍被拒绝。迁回候选与范围说明见 `migration/README.txt`，没有自动应用到原参赛源码。

运行本目录 `tests/verify.cmd` 可复查游戏姿态、采样率、旋转、观测时间、预测和镜头闭环。`game-pose.cjs` 覆盖 1921 种站立/低姿、四兵种板面和相机姿态（含精确正面退化回归），`game-tracking.cjs` 覆盖 542 条断言（含整体平移和穿过地图原点），`AimControlTest.cjs` 覆盖镜头接管与转动边界。几何读取实际 C# 模型 Catalog，不另写一套尺寸。

`game-closed-loop.cjs` 用上一帧实际镜头生成下一帧观测，覆盖往返、100/120/200 ms、抖动、自身移动、遮挡、3 秒一圈的四板旋转启停及低姿板。2026-11-29 的 15 场共 3079 帧：14 场规定精度通过，突然反向压力场景稳定性通过、精度未过。角点几何可见性并非 GPU 遮挡，未来板中心残差也不是实际游戏命中率。另用 `../tests/ObservationTest.cjs` 和浏览器实际执行 WebGL，共 42 项画面检查通过。详细过程和结果持续记在 [开发历史](../开发记录/自瞄开发历史.txt)。

测试只启动独立本地进程，不建房、不联网。`node tests/worker-smoke.cjs` 默认检查保留的旧 worker；设置 `WHUGA_WORKER_EXE` 为新 game.exe 可跑同一 61 项旧观察回归，包括投影恢复、镜头旋转、面板尺寸、原状态机、模拟时间重复和非法输入恢复。

`node tests/game-prediction.cjs` 在 v6 下检查无位置输入、两种不可区分运动产生相同输出、14类隐藏/非法字段拒绝、22/g独立重力轨迹、规划不污染 live Target、一次延迟、同参考导数和旧观察模式。当前 1123 条断言通过，不能把断言数当独立场景数。Pose 1921、Tracking 542 与运动关联 13 条也已按新参考复查；HTTP与真实命中另行记录。

## 依赖许可与来源

`bin/licenses` 保留所用依赖的许可文本。Eigen 基础代码为 MPL2，yaml-cpp、nlohmann/json、spdlog 及其 bundled fmt 为 MIT；OpenCV 使用其所附许可和第三方声明。原自瞄源码继续遵循原项目的许可与来源说明。

新下载文件的固定来源和 SHA256 写在 `prepare-dependencies.ps1`，构建过程核验哈希。`_deps/build` 是本机准备文件，不应当成需要人工转移到车上的材料；游戏运行只需本进程产物及运行依赖。
