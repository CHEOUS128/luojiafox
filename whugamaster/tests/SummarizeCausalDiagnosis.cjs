'use strict';
// Derive a compact Chinese report from the offline audit; never starts a worker.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const root=path.resolve(__dirname,'..'),out=path.join(root,'开发记录/自瞄总评_20261202/audit/closed-loop-diagnosis');
const file=path.join(out,'diagnosis.json'),d=JSON.parse(fs.readFileSync(file));
const short={health:'health-uniform-fixed-exploration',planner:'planner-uniform-fixed-exploration',association:'association-health-uniform-fixed-exploration',radius:'radius-uv-uniform-clean-fixed-exploration'};
const rows=(campaign,scene)=>d.grouped.filter(r=>r.campaign===short[campaign]&&r.scene===scene);
const f=(n,k=2)=>n==null?'--':Number(n).toFixed(k),pct=n=>f(100*n,1)+'%',m=(r,k,p='p95')=>r.metrics[k][p];
const lines=['闭环离线诊断：能持续输出，不等于持续瞄准准确','日期：2026-12-02','',
'本文件只复算已经完成的记录。没有启动游戏或自瞄进程，没有新发弹，没有修改生产代码或已冻结的 V3 测试源。',
`本次读取 ${d.runs.length} 个既有轮次、${d.grouped.length} 个场景/候选组合。引用的 ${d.runs.reduce((s,r)=>s+r.shots,0)} 发仍属于原实验，不能再计为新增样本。`,
'',
'一、比较条件必须分开',
'health、association：角点各坐标独立高斯噪声标准差 0.5 像素。planner、radius：0 像素噪声。',
'全部采用公开统一板型研究夹具、每组 2 轮×40 发、15Hz 观测、60Hz 物理、统一 2Hz 发弹。固定计入服务时间 5ms、传输 20ms；这不是实际计算速度比较。',
'同批候选使用配对轨迹与种子；不同批种子不同。不能把跨批命中差直接归因到算法，更不能把无噪声基线与 0.5 像素压力层拼成回退/提升曲线。',
'以相机 fx≈299.57、公开板宽 0.1463m 和板高 0.103664m 估算，5m 处正对板只有约 9×6 像素。半像素角点误差会显著扰动平面深度与法向；它不是可以忽略的几何误差。这里只说明量级，尚未通过专门消融量化每种误差的独立贡献。',
'',
'二、0.5 像素压力下，放宽关联显著延长输出，但没有相应提高命中',
'association / 5m 全速往返（各 80 发）',
'方案 | 命中 | 有效结果占比 | 发弹时控制有效/命中 | 丢失转换次数 | 有效段中位秒'];
for(const r of rows('association','target-reversal-5m'))lines.push(`${r.variant} | ${r.hits}/${r.shots} | ${pct(r.eligibleRatio)} | ${r.activeShots}/${r.activeHits} | ${r.lostTransitions} | ${f(m(r,'activeSegmentSeconds','p50'),3)}`);
lines.push('',
'pixel 的有效输出占比约 11%，pixel-mahal 约 86%，但命中从 6/80 变为 3/80。这里的 controlEligible 只说明软件允许使用结果，不能解释成跟踪准确率。',
'这组 legacy/pixel/pixel-mahal 的 262/260/29 次 lost 转换均伴随 noMatch；没有观测到“接受了更新后由健康检查判失”的同类证据。health 批单独关闭旧后验健康检查或改 prior95，在全部六场景均与各自 legacy 命中和失锁统计相同。这支持此压力层主要堵在关联之前/关联阶段，不能据此说健康检查永远没问题。',
'',
'三、深度与法向噪声仍在，假转速会进入后续预测',
'association / 5m 往返：所有方案都是目标真实车身角速度为 0 的记录，评分端逐 tick 核查成立。',
'方案 | 解算距离误差中位 m | 解算法向误差中位/P95 度 | 中心水平误差中位 m | 估计|转速|>0.5rad/s比例 | 半径恰在0.12/0.40m边界比例');
for(const r of rows('association','target-reversal-5m'))lines.push(`${r.variant} | ${f(m(r,'solvedRange','p50'),3)} | ${f(m(r,'solvedNormalDeg','p50'))}/${f(m(r,'solvedNormalDeg'))} | ${f(m(r,'centerHorizontal','p50'),3)} | ${pct(r.falseSpinFraction)} | ${pct(r.radiusBoundFraction)}`);
lines.push('',
'pixel-mahal 放行更多结果后，解算距离误差中位仍约 0.25m，法向 P95 约 85°；有效结果中的假转速比例约 90%。这说明“更少丢失”没有修复单帧几何与车辆状态估计。',
'这些是关联、平面解算、滤波状态相互影响后的记录。仅凭现有输出不能唯一断言每一帧是 PnP 双解、法向搜索选错、板间身份切换或滤波器某一项错误，也不能把 90% 解释成 90% 的误弹由转速造成。半径触边只作异常线索，不是独立失败证明。',
'中心误差尤其不能直接代替瞄点误差：radius 批静止场景 cart 中心误差中位 5.66cm，但 80/80 全中。正对单板时，未知半径与车中心并不完全可辨识，板的位置可以仍然正确。',
'',
'四、把“晕、甩头”单独列成验收指标',
'association / 5m 往返，视野由记录的 yaw/pitch 复算。',
'方案 | 相邻15Hz视角变化P95 度 | 视角速度P95 度/秒 | 二阶差分P95 度/秒² | 发弹实际方向对当前持有参考差中位/P95 度');
for(const r of rows('association','target-reversal-5m'))lines.push(`${r.variant} | ${f(m(r,'sampledStepDeg'))} | ${f(m(r,'sampledSpeedDegSec'))} | ${f(m(r,'sampledAccelerationDegSec2'))} | ${f(m(r,'executionGoalErrorDeg','p50'))}/${f(m(r,'executionGoalErrorDeg'))}`);
lines.push('',
'pixel-mahal 的 15Hz 视角变化 P95 从 pixel 的 2.76°升至 10.58°，速度从 41.45 升至 158.73°/s。持续输出错误或跳动的参考会使镜头持续动作；当前记录支持它存在明显更大的晕动风险，但没有真人主观量表，不能直接宣布玩家体验的量化幅度。',
'实际方向与参考方向之差还同时受参考突然变化、控制器速率/加速度限制、有限时延与采样时刻影响。这里没有证明“只是控制器太慢”；不能为了追上不准的参考就直接提高转头速度。',
'所有控制输出只用原记录重放，并逐发核对到已有发弹方向，最大差小于 1e-9rad。速度/二阶差分只来自通常 15Hz 的请求帧，不是完整 120Hz 控制 jerk，也不是舒适度的充分统计量。',
'',
'五、静止目标的高命中也要检查是否只是失锁后刚好保持原角度',
'association / 静止5m（各80发）',
'方案 | 总命中 | 控制有效时发弹/命中 | 控制无效时命中 | 有效占比 | 视角速度P95 度/秒');
for(const r of rows('association','static-5m'))lines.push(`${r.variant} | ${r.hits}/${r.shots} | ${r.activeShots}/${r.activeHits} | ${r.hits-r.activeHits} | ${pct(r.eligibleRatio)} | ${f(m(r,'sampledSpeedDegSec'))}`);
lines.push('',
'pixel 的 68 次命中中有 61 次发生在控制器无效而沿用此前视角时。因此该静止总命中不能证明连续稳定跟踪。pixel-mahal 几乎一直有效，却仅 27/80，视角速度 P95 升到 54.49°/s。必须同时看总命中、有效时命中、视角波动、失锁次数与持续段。',
'',
'六、干净角点层的候选也存在取舍',
'radius 批，表中“车中心误差变小”不是优胜判据。',
'场景 | cart | cart-radius | uv | uv-radius');
for(const scene of ['target-reversal-5m','target-reversal-8m','self-lateral-5m','self-fore-aft-5m','static-5m','spin-5m'])lines.push(`${scene} | ${rows('radius',scene).map(r=>`${r.hits}/${r.shots}`).join(' | ')}`);
lines.push('',
'cart-radius 自身横移从 18/80 到 34/80，但该场景实际方向对持有参考差 P95 从 23.86°增至 38.83°，视角速度 P95 从 160.95 至 163.56°/s；需要留出场景与更细的执行轨迹验收。',
'UV 自身横移 38/80，却在目标5m往返只有 5/80；UV 加 radius 也不是简单叠加，横移反降至 14/80。现阶段不能选一个“部分场景最高”的组合直接替换正常游戏。',
'planner 批的小陀螺为 mpc-point 67/80、mpc-sequence 61/80、direct-point 74/80、direct-sequence 67/80。sequence 的执行/参考差能减小但命中不一定上升；参考选择和预测准确性仍需一起验证。每种仅两轮，属于探索结果，不构成稳定优势证明。',
'',
'七、评分坐标、信息边界及仍无法唯一归因的部分',
'1. 真值只用于本离线评分。算法收到的仍是四角、公开标定/板型、帧时间、既有云台姿态；重放控制器只接原输出，未接目标或自身引擎真值。',
'2. 游戏坐标到算法旋转稳定相机原点的转换为 [ΔX,-ΔZ,ΔY]。目标中心 z 比较的是“板安装高度−本帧眼高”，不是车身地面原点；自身位移不能冒充滤波器已知信息。',
'3. 已解算板的误差按最近可见真板作离线乐观匹配；这不是在线身份识别。车身相位按四块等间隔板取模，只能描述等价姿态，不能证明真实板编号被正确跟踪。',
'4. 没有把未来命中位置直接与捕获时世界车中心相减。当前相机原点与未来相机原点不同，自身平移未分离；这种错误比较会制造虚假的“估计误差”。',
'5. “lost 后伴随 noMatch”是日志证据，不是逐分支执行证明。没有记录到的内部异常不能靠场景标签补出。',
'6. 各帧高度相关，帧分位数只是描述；没有把它们当新增独立实验计算显著性。不同批次、不同噪声层、不同种子也未拼成算法连续进步。',
'',
'八、下一轮应当检验的假设（本报告未新增测试）',
'优先在相同噪声与相同轨迹内比较：更稳的平面法向/联合多板几何→更合理的观测协方差和关联→运动状态估计→参考选择/执行。每次只变一个因素，再检验可组合性。',
'把“可用率提升但命中不升”和“命中上升但镜头波动明显扩大”单独标记，不能只做总命中排序。针对静止目标，报告控制有效阶段与保留角度阶段；针对高速折返，分别列折返点附近、匀速段和恢复阶段。',
'保留无噪声层用于检查接口/模型数学一致性，0.5像素层作为小目标几何压力；公开同尺寸夹具、普通游戏侧板尺寸错配和实际官方尺寸/输入应分开验收。',
'当前全部为研究记录，未替换正常游戏 EXE，不代表官方比赛入口验收。',
'',
'复现与文件索引',
'在 luojiafox 根目录运行（使用可用 Node）：',
'node whugamaster/tests/DiagnoseCausalClosedLoop.cjs health-uniform-fixed-exploration planner-uniform-fixed-exploration association-health-uniform-fixed-exploration radius-uv-uniform-clean-fixed-exploration',
'node whugamaster/tests/SummarizeCausalDiagnosis.cjs',
'diagnosis.json：96组与192轮的统计、源文件SHA、完整条件；summary.csv：便于筛选的同一份统计。',
'time-series.json：选定轮次逐帧估计/状态曲线；view-series.json：相应记录视角曲线。两者都是旧数据派生文件，不是新增射击实验。',
'analysis-summary.json：精简判断与数据量。每轮原 frames.jsonl/scorer-truth.jsonl/shots.jsonl 仍留在对应 campaign 目录；未改写。',
'运行环境附记：本机 bundled Python 未安装 matplotlib；原始曲线数据另附，静态 SVG 由本诊断的独立绘图脚本生成。');
fs.writeFileSync(path.join(out,'闭环诊断说明.txt'),lines.join('\r\n')+'\r\n');
const summary={schema:'closed-loop-diagnosis-summary-v1',newProjectileEmissions:0,reusedRuns:d.runs.length,reusedShotRecords:d.runs.reduce((s,r)=>s+r.shots,0),groups:d.grouped.length,maxControllerReplayErrorRadians:Math.max(...d.runs.map(r=>r.controllerReplayMaxRadians)),sourceDiagnosisSha256:crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex'),analysisSourceSha256:crypto.createHash('sha256').update(fs.readFileSync(path.join(__dirname,'DiagnoseCausalClosedLoop.cjs'))).digest('hex'),findings:['Availability is not tracking accuracy.','Noisy geometry, false turn estimates and reference movement remain after permissive association.','Static hits can mostly occur while control is inactive.','Faster/choppier 15Hz view motion must accompany hit-rate reporting.','Center error is not aim error when single-panel radius is weakly observable.','Different noise tiers and campaign seeds cannot be pooled into a causal algorithm improvement.'],selectedGroups:d.grouped.filter(r=>(r.campaign===short.association&&['target-reversal-5m','static-5m'].includes(r.scene))||(r.campaign===short.radius&&['self-lateral-5m','target-reversal-5m'].includes(r.scene))),conditions:d.conditions};
fs.writeFileSync(path.join(out,'analysis-summary.json'),JSON.stringify(summary,null,2)+'\n');
console.log(JSON.stringify({newProjectileEmissions:0,report:path.join(out,'闭环诊断说明.txt'),summary:path.join(out,'analysis-summary.json')}));
