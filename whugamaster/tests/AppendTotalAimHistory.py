"""Append the completed evaluation without rewriting any previous history bytes."""
from pathlib import Path
import json
import hashlib

root = Path(__file__).resolve().parents[1]
evaluation = root / '开发记录/自瞄总评_20261202'
history = root / '开发记录/自瞄开发历史.txt'
evidence = json.loads((evaluation / 'evidence-index/evidence-summary.json').read_text(encoding='utf-8-sig'))
assert evidence['archiveTotalShots'] == 65739 and evidence['allRequiredRecordsVerified']
assert evidence['protectedVerificationPassed']
before = history.read_bytes()
assert before == (evaluation / 'baseline/history-before.txt').read_bytes(), 'History changed: inspect before appending'
assert '记录 34' not in before.decode('utf-8-sig')
entry = '''
记录 34 回到UA自瞄：广泛候选、组合消融与保护场景验收
日期：2026-12-02夜至2026-12-03；研究标记 aim-total-20261202。
目标：游戏结构工作完成后，按用户要求回到自瞄，实际实现并比较多种方案，交付原理、来源、命中、稳定性、耗时及使用建议。原程序由电脑处理官方UA虚拟环境的数据并输出虚拟指令；本轮没有实体执行链。

阶段一，基线与公平性。起点whugamaster分支8bee9d6cecad11c4201bb2bdbbd76f52f729fdc9。冻结正常EXE、worker、控制与物理及原参赛/vendor源码共579项，结束核验SHA全部一致。算法只接收可见角点、已有类别、公开尺寸/标定、帧时间与既有姿态；引擎双方位置、真实速度、真实板身份和未来动作只用于传感生成及独立评分。增加V3独立研究宿主，保留旧V2与旧数据。public-uniform把研究世界四面板统一为公开同类尺寸，物理/传感一致；正常几何ideal与public-front尺寸失配另测，不能混称为正常游戏或官方几何。

阶段二，广泛候选。整理旧35条路线并增加健康生命周期H1，形成36条覆盖清单；17条路线对应本轮实际探索发弹，7条路线有新的核心实现，配置组合不重复算新路线。实际比较SQPnP、PnP历史多解、有界法向搜索、固定/像素近似R、马氏关联、Huber、UV/IMM/同帧联合/Schmidt/估计可见板、迭代拦截，以及新增健康门、连续半径约束、CA/Singer、单板与整车双预测、直接规划参考、选板滞回、完整时标序列。Cartesian与原YPD数学副本及组合分别消融。未实施的RGB检测、ROI/光流、全局后端等按所缺条件列明，不称36条全部做完。31组既有来源及本轮数学依据分别保留；飞书完整文档仍未能通过访问工具取得，不伪称逐章读完。

阶段三，模块与闭环。各新候选在独立目录构建、编译前后封存源码/二进制/配置。缺省路径对原基线逐字段一致，跨维度/Jacobian/PSD/非法输入检查与命中实验分开计数。60Hz物理、默认15Hz观测、2发/秒均匀发弹；失锁也发弹，每发实际飞行并碰撞。相对枪口22m/s、发出瞬间继承车速、重力9.7833规则未改；自身车速仍仅在物理/评分端。fixed用于等成本消融，measured计入实际服务成本，realtime另验异步墙钟。

阶段四，失败与收益分开。后验健康队列关闭/改正确先验NIS，在所测六场没有带来命中收益；不能据此说旧统计定义正确。0.5像素压力下，pixel→pixel-mahal有效结果约11.1%→86.2%，但5m往返命中6/80→3/80，15Hz视角速度P95约41.45→158.73度/秒。静止pixel 68次命中中61次发生在控制无效、保持旧方向时。UV与IMM在部分噪声/横移层有收益，但存在干净前后/折返回退；CA/Singer、规划序列、滞回、直接参考和双预测均未形成全场景可靠优势。完整逐场景表保留，不能只挑有利数字。

阶段五，连续半径约束的独立筛选。位置连续方案在五弱项每版3000发中由818→1112，增加9.8个百分点；主要收益是5/8m往返及自身横移，双方运动近似不变，随机折返略退。12类、每类6轮100发的保护检查却发现自身斜移423→387/600，六种子全退，差值-6个百分点；因此不晋级，不发布。该主筛静止3/5/8m各600/600，spin与前后保持原成绩，不能以这些守住项抵消斜移回退。正常几何、其他类别和尺寸失配又揭示条件依赖，全部留档。

阶段六，针对性因果修正。由p=c-r*u与v_plate=v_center-r*omega*t推导出仅保持位置会改变板瞬时速度，新增continuous-velocity研究候选，同时保持匹配板位置/速度并完整传播协方差；只用估计量、固定旧半径范围、不调门限，14维明确拒绝。13137项数学检查、两条720帧parity与6488接口断言通过。三档噪声探索后再做新种子的独立斜移保护：基线423/600、位置连续387/600、位置与速度连续仍387/600。该数学一致性没有解决实际回退，不称修复了正常游戏的命中问题。

阶段七，最终证据与结论。本轮23个完整对照批次1468轮65720发，另11轮smoke 19发，共65739发；探索、筛选、时钟检查分别标记，最终确认组为0。回放、索引、阴性副本与模块检查均不重复计数。全批次568个比较声明按整轮配对重采样并给多重比较区间；不是把相邻弹丸当独立样本。静止六种子仅1种轨迹，自身周期移动仅2种，其余多为固定模板的初相变化；区间只描述这些条件，不能宣传覆盖所有比赛运动。65739条实际记录去重核验无问题。
耗时另做6段同输入回放、5400条worker帧记录（含热身、0新弹），区别总帧/双方有效/双方可控口径。结果没有方案同时满足预声明速度与命中准入条件；整worker/RPC成本不能称为PnP内核成本。当前测试不包含浏览器WebGL、完整正常房间网络和人工F11体验；原Ubuntu/CUDA完整入口仍未验。
使用建议：继续使用当前正常基线。所有研究候选保留供复核，但没有候选通过全部准入，不启动每版24000发最终确认，也不自动替换日常游戏。旧309→408/1000的联合收益、142→169→205/400的独立支持、5592→6819/10000的物理收益仍按各自历史条件保存，不能与本轮加总。里程碑02继续暂缓收口，没有改写旧结论或终端UI历史。
留档：开发记录/自瞄总评_20261202。详细报告、36路线覆盖、23批逐场景/逐轮表、全批次成对统计、evidence-index中的逐发与文件SHA索引、源代码封存、复放准备工具及失败记录均保留。最终待决问题包括噪声下几何/转速可观测性、半径约束引起的状态耦合，以及官方输入与时间链的完整验收；不能继续靠放宽关联或增加转头速度代替这些问题。
'''
after = before + b'\r\n' + entry.strip().replace('\n', '\r\n').encode('utf-8') + b'\r\n'
history.write_bytes(after)
assert history.read_bytes().startswith(before)
result = {'record':34,'priorBytes':len(before),'newBytes':len(after),'priorPrefixUnchanged':True,'newProjectileEmissions':0,
          'beforeSha256':hashlib.sha256(before).hexdigest(),'afterSha256':hashlib.sha256(after).hexdigest()}
(evaluation / 'history-append-proof.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
print(json.dumps(result,ensure_ascii=False))
