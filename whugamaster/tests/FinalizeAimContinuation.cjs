'use strict';
// Aggregate completed, independently indexed experiments. Never create shots,
// infer missing tests, or promote a candidate from the highest observed score.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{createHash}=require('node:crypto');
const root=path.resolve(__dirname,'..'),stage=path.join(root,'开发记录/自瞄研究续作_20261202');
const read=p=>JSON.parse(fs.readFileSync(path.join(stage,p),'utf8'));
const sha=p=>createHash('sha256').update(fs.readFileSync(p)).digest('hex');
const campaigns=[];
for(const e of fs.readdirSync(stage,{withFileTypes:true})){
  if(!e.isDirectory()||!fs.existsSync(path.join(stage,e.name,'comparison.json')))continue;
  const summary=read(e.name+'/summary.json'),comparison=read(e.name+'/comparison.json'),protocol=read(e.name+'/protocol.json');
  assert.equal(summary.totalEmissions,comparison.totalEmissions);
  assert.equal(comparison.validatedRuns,protocol.runs*protocol.scenes.length*protocol.variants.length);
  assert.equal(comparison.validatorSha256,sha(path.join(root,'tests/CompareCausalCampaign.cjs')),'Refresh derived comparison before finalizing');
  campaigns.push({name:e.name,split:protocol.split,clock:protocol.common.clock,noisePixels:protocol.common['noise-pixels'],
    geometryMode:protocol.common['geometry-mode']??'ideal',initialYaw:protocol.common['initial-yaw']??0,
    runs:comparison.validatedRuns,shots:comparison.totalEmissions,workerSha256:summary.workerSha256,
    comparison:e.name+'/comparison.json',promotion:false});
}
assert.equal(campaigns.length,14,'Do not silently drop a completed registered campaign');
const accepted=campaigns.reduce((n,c)=>n+c.shots,0),failed=read('realtime-v2/summary.json').totalEmissions,
  smoke=read('smoke-variable-spin/report.json').actualEmitted;
assert.equal(accepted,70960);assert.equal(failed,40);assert.equal(smoke,10);
const decisions=[
  {id:'C1',candidate:'IPPE历史多解',decision:'未晋级',reason:'四场景平均-1.50pp，区间跨0；没有显示稳定命中收益。',evidence:['pnp-measured-screen/comparison.json']},
  {id:'C3',candidate:'有界yaw搜索',decision:'未晋级',reason:'平均+2.00pp且区间跨0，局部搜索不保证全局最优。',evidence:['observation-measured-screen/comparison.json']},
  {id:'C4',candidate:'像素线性化近似R',decision:'保留研究',reason:'平均+5.125pp主要来自自身前后；三个已测运动弱项平均仅约+0.167pp，不足以进入五弱项最终确认。',evidence:['observation-measured-screen/comparison.json']},
  {id:'D1',candidate:'不确定性关联',decision:'未晋级',reason:'更新可用率增加不等于命中增加；自身前后回退，旧失锁窗口仍存在。',evidence:['observation-measured-screen/comparison.json']},
  {id:'D2',candidate:'白化Huber-like更新',decision:'未晋级',reason:'相对pixel-mahal平均+0.792pp，区间跨0；不是全局有界稳健损失。',evidence:['huber-measured-screen/comparison.json']},
  {id:'C5',candidate:'PnP初始化加UV更新',decision:'保护失败，不发布',reason:'有噪measured四场景+7.333pp，公开尺寸加初偏角五弱项+6.667pp；但干净保护自身前后113→41/150，不能替代现有程序。',evidence:['uv-measured-screen/comparison.json','public-geometry-measured/comparison.json','plate-clean-fixed-guard/comparison.json']},
  {id:'D3',candidate:'同帧多板联合',decision:'未晋级',reason:'相对UV平均+1.125pp，区间跨0；多目标身份问题仍未解决。',evidence:['joint-measured-screen/comparison.json']},
  {id:'C6',candidate:'单板Schmidt几何保护',decision:'保护失败',reason:'自身前后123→59/600；单帧弱可观测不代表应丢弃所有历史几何学习。',evidence:['joint-measured-screen/comparison.json']},
  {id:'D4',candidate:'双CV过程噪声IMM-v3',decision:'保护失败，不发布',reason:'公开尺寸有噪五弱项+9.733pp后追加独立干净捕获保护；自身前后113→56/150，-38pp，区间[-42,-36]pp，未进入每版24000最终确认。',evidence:['imm-v3-measured-screen/comparison.json','public-geometry-measured/comparison.json','imm-clean-acquisition-guard/comparison.json']},
  {id:'E2',candidate:'估计可见板选择',decision:'保留研究，不发布',reason:'observed-visible相对UV nearest平均+3.375pp，但未修复UV整体干净保护退步。旧v1板相关质量解释错位已单独修正v2，命中数据保留。',evidence:['plate-measured-screen/comparison.json','plate-clean-fixed-guard/comparison.json','uv-corrections-v2/修复说明.txt']},
];
const out={schema:'whuga-continuation-final-decisions-v1',createdAt:new Date().toISOString(),
  scope:'完成本机第一批与选定结构候选的研究验证；不是35项全部实施或比赛完整入口通过。',
  totalActualEmissions:accepted+failed+smoke,completedComparisonEmissions:accepted,
  failedTimingDevelopmentEmissions:failed,separateSmokeEmissions:smoke,oldAuditedEmissionsNotNew:8400,
  campaignCount:campaigns.length,campaigns,decisions,productionPromoted:false,finalConfirmationExecuted:false,
  allOffParityFrames:read('default-off-final/report.json').parityFrames,
  productionProtected:read('audit/final-protection.json').passed,
  milestone:'里程碑02仍暂缓收口；本轮不改正常EXE、不计作F11验收、不自动提交或上传。',
  limitations:['已知类别的解析四角仍非RGB识别；ideal尺寸层与public-front公开固定尺寸层分开。',
    'measured只计worker RPC服务成本；realtime仍由单机宿主推进物理，非完整渲染/识别入口。',
    '所有后验挑选与参数试探标探索，组内区间不覆盖跨全部研究路线的选择偏差。',
    '停止最终确认的依据是已触发保护回退；模块正确和更多锁定均不能替代命中。',
    'Ubuntu当前不可连接；原A1候选只通过应用检查和CPU合同，未编译运行原完整CUDA入口。'],
  next:['优先拆解单板情况下半径、相位和相对运动之间的混淆，保留半径不确定性而非填真实半径。',
    '把UV观测更新和旧后验失锁策略变化拆开消融，检查真实检测噪声后再确定R/Q。',
    '继续验证因果时间与捕获初始偏差，避免静止100%或锁定率造成错误归因。',
    '原第二批未实施的旋转模型、轨迹过渡、时间序列执行等按35项状态表继续，不能包装成本轮已完成。']};
fs.writeFileSync(path.join(stage,'最终准入与总计.json'),JSON.stringify(out,null,2)+'\n');
console.log(JSON.stringify({campaigns:campaigns.length,accepted,failed,smoke,total:out.totalActualEmissions,promotion:false}));
