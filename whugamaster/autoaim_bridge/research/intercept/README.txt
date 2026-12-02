E1：有界拦截飞行时间迭代（研究候选，2026-12-02）

用途与边界
游戏算法独立构建，未应用到正式bin，也未修改vendor或原参赛目录。
输入仍为已有图像四角、采集时间、朝向和公开配置，无自身真实位置/速度、对手真值或未来轨迹。
本候选只研究原来“按当前位置算一次飞行时间，再预测目标”的时间自洽问题，不自动开火，不改变物理、镜头、跟踪模型或活跃Target。

算法
1. 与原Planner一样，按当前估计最近板求初始飞行时间。
2. 在这个初始预测时刻，按原最近板准则选择一个估计板编号。
3. 固定该编号，在每次迭代中从同一个原始估计副本预测，不累计对已经前推的状态再做整段预测。
4. 根据该板预测位置重算Trajectory，比较新的飞行时间与当前时间。
5. 至多5次；时间残差不超过0.0001秒才发布。无解、非有限估计、预算耗尽均明确拒绝，不能标为收敛。
6. 原get_trajectory的逐采样最近板选择保持原样。因此“迭代固定板”不等于额外引入整条轨迹锁板。若后续实际参考换板，单列其残差，不隐藏这个差异。

独立构建和运行
在whugamaster目录运行 autoaim_bridge\build-research-intercept.cmd。
构建目录为autoaim_bridge/build-research-intercept，默认运行目录为autoaim_bridge/bin-research-intercept-next。
首次AEBDEF二进制在bin-research-intercept及交付frozen中保留；新构建不覆盖它。
可将独立运行目录作为该cmd第一个参数。不要把正式autoaim_bridge/bin作为参数。
需CMake选项WHUGA_RESEARCH_INTERCEPT=ON，普通构建默认OFF。
候选命令行 --intercept=iterative；显式基线 --intercept=baseline；未给参数也为基线。

新增诊断
plannerDiagnostics只在研究构建中提供，包含初始和迭代时间、次数、收敛原因、固定的估计板编号、实际参考中点板编号、100个轨迹采样各自使用的板编号，以及实际参考板的时间残差。
编号来自Target估计几何，绝非游戏对象/面ID。selectedArmor仍保留旧Tracker诊断含义，不再将其当Planner实际选板。
基线仍保留全部旧数值输出；新增诊断与耗时变化不能冒充新的算法收益。
后续身份修订：iterative运行时build及quality.workerBuild单列为whuga-game-intercept-research-20261202-v1，避免复用基线校准；默认baseline仍为v6。首次6009检查使用的AEBDEF二进制尚未包含该身份修订，已单独冻结，不得与后续重建的二进制混淆。

验证
node autoaim_bridge/tests/intercept-research.cjs
autoaim_bridge/build-research-intercept/whuga-intercept-model-test.exe
可用环境变量WHUGA_BASELINE_WORKER与WHUGA_WORKER_EXE指定两端程序。
WHUGA_INTERCEPT_REPORT指定报告路径；WHUGA_INTERCEPT_ARTIFACTS指定输入与各组完整输出的JSONL归档目录。

测试含义
同像素5组各120帧：静止、靠近、远离、横向与斜向；默认研究构建及显式baseline与正式程序既有字段一致。
检查候选没有污染live Target，实际参考板诊断准确；检查隐藏字段拒绝。
独立模型覆盖3/5/8/12米、径向和横向速度组合，以及预算、非法状态和弹道无解边界。
这些是解算/接口测试，不是发弹命中率，也不证明真实时间闭环净收益。候选实际耗时和命中提升由独立因果时序基准评估，不发布到正式游戏。
