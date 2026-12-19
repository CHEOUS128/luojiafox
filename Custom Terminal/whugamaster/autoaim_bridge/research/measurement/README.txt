固定观测噪声研究候选（2026-12-02）

这是一项固定R参数对照，尚未实现像素误差协方差传播，也未建立“传感噪声输入”字段。
只改变由PnP导出的板XYZ和法向观测在EKF中的权重。未修改观测关联门、状态模型、规划、镜头或弹丸物理。

独立构建：autoaim_bridge/build-research-measurement.cmd
运行：autoaim_bridge/bin-research-measurement/whuga-autoaim-game.exe
编译选项WHUGA_RESEARCH_MEASUREMENT默认OFF，与INTERCEPT/GEOMETRY研究宏互斥。

稳定命令行
--measurement=baseline：5mm位置sigma、1deg法向sigma，与现版数值相同；不给参数也为baseline。
--measurement=scaled --measurement-position-sigma=0.05 --measurement-yaw-sigma-deg=5
scaled默认工程候选为5cm、5deg。sigma是标准差，进入R时平方。名称scaled表示固定参数候选，不表示已随像素大小在线缩放。
配置只来自进程启动参数，不接受场景标签、引擎真值、本帧真实噪声或评分结果。
允许位置sigma为0.00001到1米，角度sigma为0.01到45度；非有限、超界和含单位尾缀均拒绝。

输出
measurementDiagnostics标明版本、实际采用的固定标准差及“非像素协方差传播”的意义。
scaled的build和quality.workerBuild为whuga-game-measurement-research-20261202-v1，不冒充原校准上下文。
baseline仍保留原v6既有字段；研究诊断是额外字段。

功能验证：node autoaim_bridge/tests/measurement-research.cjs
使用E1同输入逐帧档案的5组各120帧，不新发弹。
测试默认与显式baseline既有字段一致、scaled参数生效、非法参数拒绝、隐藏输入拒绝以及独立build上下文。
WHUGA_WORKER_EXE/WHUGA_BASELINE_WORKER可指定两端，WHUGA_MEASUREMENT_REPORT和WHUGA_MEASUREMENT_ARTIFACTS控制归档。
这些验证不证明命中改善。必须再用固定发弹与真实计算成本闭环比较，结果不稳定则继续保留为未通过候选。
