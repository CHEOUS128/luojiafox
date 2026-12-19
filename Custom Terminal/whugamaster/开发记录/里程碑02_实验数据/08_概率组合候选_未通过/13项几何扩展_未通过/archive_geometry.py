"""Archive one failed geometry extension; no test input or new projectile."""
import hashlib
import json
import shutil
from pathlib import Path

TASK=Path(r'C:\Users\CH\Documents\ChatGPT\robomaster自定义客户端开发\whuga-milestone2-20261129')
SOURCE=TASK/'geometry-candidate'
REPO=Path(r'C:\Users\CH\Desktop\robot记录\luojiafox\whugamaster')
DEST=REPO/'开发记录/里程碑02_实验数据/08_概率组合候选_未通过/13项几何扩展_未通过'
report=json.loads((SOURCE/'tree-validation-report.json').read_text(encoding='utf8'))
selected=report['selected'];metrics=report['selectedEvaluation'];train=report['selectedTrainMetrics']
assert report['testDataRead'] is False and not report['validationStrongSignal']
assert selected['violationCount']>0 and report['nearbyPassingImprovedCandidates']==[]
sources=[
 ('uncertaintyNorm / aimYawNorm / aimPitchNorm / observationAge / innovationNorm / switchRecency / speedFlightNorm / turnRateAbs',
  'quality.features[0:8]', '既有原输入观测、跟踪估计、时间和当前云台角派生，沿用原8项定义。'),
 ('estimatedRange','norm(evaluation.estimatedImpactPosition)',
  '这是worker预测的装甲板三维点，不是评分器真值；线上等于quality.distance。'),
 ('observedPanelWidth / observedPanelHeight','min(observation.armors[].width / height)',
  '原输入装甲尺寸配置；线上等于quality.panelWidth / panelHeight。'),
 ('plannedFutureSeconds','output.flightTime + output.predictionDelaySeconds',
  '仅有效当前匹配帧，lastMatchAge=0；等于quality.futureSeconds。不再加入HUD年龄，不重复加入delay。'),
 ('estimatedIncidenceCos',
  'abs(dot(pointXY - futureCenterXY, pointXY)) / (norm(pointXY - futureCenterXY) * norm(pointXYZ))',
  'point是worker预测装甲点；futureCenter=output.center+output.velocity*plannedFutureSeconds。线上由4块对称预测装甲板均值得中心，非4块或无值为unknown。'),
]
rows=[]
for group in metrics['badGroups']:
 rows.append(f"- {group['groupType']} {group['condition']}：支持样本{group['supportedCount']}，预测均值{group['meanPredicted']:.6f}，实际命中率{group['observedRate']:.6f}，均值误差{group['absoluteMeanError']:.6f}。")
result='''13项几何扩展研究结论：未通过，保持命中率未知

本次仅复用既有train/validation，没有新增发弹，没有读取test。沿用原8项输入，增加5项可由同一原比赛合法观测推导的几何量；未增加定位、引擎位置、己方速度、敌方运动脚本或评分真值。

几何一致性先验验证：直接向冻结worker输入静止、平动、小陀螺、移动观察者四组像素序列，每组delay为0/0.05/0.1秒；共960输入帧，924有效帧，8316项检查。JS线上basis与离线重建五项最大误差1.7763568394002505e-15，未来时刻误差2.7755575615628914e-17。Python再对相同924帧逐项验证通过。没有创建Game或弹丸。

固定一次候选格：depth=2/3/4，minleaf=40/80，trees=30/60/100/160，temperature=1/1.25/1.5；共72候选。训练/验证按完整run分开，无交集。各模型只用13项数值；scene/shooterMotion/role/记录的真实distance等只用于既定分组验收，从未作为拟合特征。
'''
result+=f"\n训练{report['counts']['train']}条、验证{report['counts']['validation']}条。唯一预定格选出的最好候选：{selected['id']}，{selected['nodeCount']}节点。\n"
result+=f"训练Brier={train['brier']:.12f}；验证全体Brier={selected['fullBrier']:.12f}；支持域Brier={selected['supportedBrier']:.12f}；支持域ECE={selected['ece']:.12f}；覆盖率={selected['coverage']:.12f}。\n"
result+=f"同13项逻辑回归基线验证全体Brier={report['baseline']['fullValidation']['brier']:.12f}。原8项已归档树候选全体验证Brier=0.065511600531；这两项使用相同有效训练/验证行，但支持域不同，不直接比较支持域分数。\n"
result+=f"门限仍失败{selected['violationCount']}项："+'；'.join(selected['violations'])+'。附近通过且有收益的候选0。\n\n'
result+='\n'.join(rows)
result+='''

结论：整体平均评分改善不足以覆盖具体条件失准，不发布此概率模型，不启动额外test采集，正式界面显示未知。不能由本次失败推断原比赛全部输入无法校准；这里只否决本轮原8项与一次13项候选。

特征来源及时间语义：
'''
for name,path,meaning in sources:result+=f'- {name}\n  来源：{path}\n  说明：{meaning}\n'
result+='''
referenceYawRate/referencePitchRate未进入扩展：现有逐发记录未保留同参考轨迹的完整导数，不能用近似重建冒充线上同值。没有采用record.distance、scene、shooterMotion、角色标签、physics、scorerOnly或engine真值特征。

输入契约负对照：924帧探针中，对场景/移动标签、引擎位置/速度、评分真值投毒，五项特征不变；缺少预测装甲点或非四板online basis必须unknown。9574条训练/验证可用行逐行做同样的真值投毒检查均通过。原10500训练/验证行中926条不满足有效原输入/几何条件，与已有有效样本数一致。

模型tree-candidate-v2.json保留validated=false，只是研究产物。没有写入正式bin、概率JSON、worker、算法或游戏冻结源码。档内输入哈希和归档文件哈希便于核对；脚本保留实际运行绝对路径，异机复查需先恢复同哈希train/validation与依赖快照，不能把研究模型直接发布。
'''
(SOURCE/'RESEARCH_RESULT.txt').write_text(result,encoding='utf8')
(SOURCE/'feature-sources.json').write_text(json.dumps(dict(schema='whuga-legal-geometry-feature-sources-v1',
 testDataRead=False,newProjectiles=0,allowedFeatures=report['allowedFeatures'],
 sourceTable=[dict(feature=n,path=p,meaning=m) for n,p,m in sources],
 omittedUnreconstructableFeatures=['referenceYawRate','referencePitchRate'],
 engineTruthFeatures=False,onlineFourArmorRequired=True),ensure_ascii=False,indent=2)+'\n',encoding='utf8')
DEST.mkdir(parents=True,exist_ok=True)
files=['fit_geometry_candidate.py','geometry_features.py','prepare_extended.py','geometry-features.cjs',
 'verify_geometry.cjs','geometry-equivalence-report.json','geometry-equivalence-cases.jsonl',
 'python-geometry-equivalence.json','geometry-check.log','extraction-audit.json',
 'features-train.jsonl','features-validation.jsonl','tree-candidate-v2.json',
 'tree-validation-report.json','validation-predictions.jsonl','research.log',
 'feature-sources.json','RESEARCH_RESULT.txt','archive_geometry.py']
for name in files:shutil.copy2(SOURCE/name,DEST/name)
shutil.copy2(REPO/'autoaim_bridge/tests/calibrate-hit-rate.py',DEST/'calibrate-hit-rate.snapshot.py')
inputhash={str(path):hashlib.sha256(path.read_bytes()).hexdigest() for path in (
 TASK/'calibration-inherited/train.jsonl',TASK/'calibration-inherited/validation.jsonl')}
manifest=dict(schema='whuga-failed-geometry-candidate-archive-v1',testDataRead=False,newProjectiles=0,
 status='rejected-do-not-deploy',inputSha256=inputhash,
 archivedSha256={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(DEST.iterdir()) if p.is_file() and p.name!='archive-manifest.json'})
(DEST/'archive-manifest.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
print(json.dumps(dict(archive=str(DEST),selected=selected,trainBrier=train['brier'],newProjectiles=0,
 testDataRead=False,badGroups=metrics['badGroups']),ensure_ascii=False))
