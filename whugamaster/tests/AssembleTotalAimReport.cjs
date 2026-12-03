'use strict';
// Document assembly only: reads completed evidence, never starts a worker/game,
// emits shots, edits production files, or appends history. PDF is a separate step.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto'),assert=require('node:assert/strict');
const game=path.resolve(__dirname,'..');
const argv=Object.fromEntries(process.argv.slice(2).map(a=>{assert.ok(a.startsWith('--'));const i=a.indexOf('=');assert.ok(i>2,'Use --name=value');return[a.slice(2,i),a.slice(i+1)];}));
const root=path.resolve(argv.root??path.join(game,'开发记录/自瞄总评_20261202'));
const date=argv.date??'2026-12-03';assert.match(date,/^\d{4}-\d{2}-\d{2}$/);
const inputs=new Map(),sha=b=>crypto.createHash('sha256').update(b).digest('hex');
function read(file){const full=path.resolve(root,file),b=fs.readFileSync(full);inputs.set(full,{path:full,sha256:sha(b),bytes:b.length});return b.toString('utf8').replace(/^\uFEFF/,'');}
const json=file=>JSON.parse(read(file));
const slash=s=>s.replaceAll('\\','/'),fmt=(n,d=2)=>Number(n).toFixed(d),pct=x=>fmt(x*100)+'%',pp=x=>(x>0?'+':'')+fmt(x*100)+' 个百分点';
const shot=x=>`${x.hits}/${x.shots}（${pct(x.hits/x.shots)}）`;
const sections=[];
function add(title,paragraphs=[],table=null){sections.push({title,paragraphs,...(table?{table}:{}),orientation:'portrait'});}
function table(headers,rows,caption='',notes=[]){return{headers,rows,caption,notes};}
const labels={
 'target-reversal-5m':'5米目标全速往返','target-reversal-8m':'8米目标全速往返','self-lateral-5m':'自身横移打5米静止目标','both-moving-5m':'双方运动5米','random-reversal-5m':'5米随机折返','static-3m':'3米静止','static-5m':'5米静止','static-8m':'8米静止','spin-5m':'5米小陀螺','self-fore-aft-5m':'自身前后移动5米','self-diagonal-5m':'自身斜向移动5米','variable-spin-5m':'5米变速旋转',
 'noise015-target-5m':'0.15像素噪声：目标往返','noise05-target-5m':'0.5像素噪声：目标往返','noise015-self-5m':'0.15像素噪声：自身横移','noise05-self-5m':'0.5像素噪声：自身横移','latency80-target-5m':'80±20毫秒传输：目标往返','latency80-self-5m':'80±20毫秒传输：自身横移','drop20-target-5m':'20%丢帧：目标往返','occlusion150-target-5m':'150毫秒遮挡：目标往返','focal-plus2-target-5m':'声明焦距+2%：目标往返','size-minus2-target-5m':'声明板尺寸−2%：目标往返','normal-ideal-self-5m':'正常几何/理想面尺寸：自身横移','normal-front-self-5m':'正常几何/统一前板声明：自身横移',
 'role1-stationary-5m':'目标角色1：静止','role1-fullspeed-reversal-5m':'目标角色1：往返','role1-spin-5m':'目标角色1：旋转','role4-stationary-5m':'目标角色4：静止','role4-fullspeed-reversal-5m':'目标角色4：往返','role4-spin-5m':'目标角色4：旋转','role7-stationary-5m':'目标角色7：静止','role7-fullspeed-reversal-5m':'目标角色7：往返','role7-spin-5m':'目标角色7：旋转','role4-reversal-5m':'目标角色4：往返','normal-reversal-5m':'正常几何/理想尺寸：往返','public-front-spin-5m':'正常几何/统一尺寸声明：旋转'};
const label=s=>labels[s]??s;
const campaigns=[];
for(const d of fs.readdirSync(root,{withFileTypes:true}).filter(x=>x.isDirectory())){
 const f=path.join(d.name,'summary.json');if(!fs.existsSync(path.join(root,f)))continue;
 const s=json(f);if(s.schema!=='whuga-campaign-manifest-v3'||!s.finishedAt)continue;
 assert.ok(Number.isInteger(s.totalEmissions)&&s.totalEmissions>=0);
 assert.equal(s.totals.reduce((n,t)=>n+Object.values(t.variants).reduce((m,v)=>m+v.shots,0),0),s.totalEmissions,`Emission mismatch: ${d.name}`);
 const protocol=json(path.join(d.name,'protocol.json'));const runs=json(path.join(d.name,'runs.json'));
 assert.equal(runs.reduce((n,r)=>n+r.shots,0),s.totalEmissions,`Run sum mismatch: ${d.name}`);
 assert.equal(runs.length,protocol.runs*protocol.scenes.length*protocol.variants.length,`Matrix count mismatch: ${d.name}`);
 campaigns.push({name:d.name,s,protocol,runs});
}
campaigns.sort((a,b)=>a.name.localeCompare(b.name));
function campaign(name){const c=campaigns.find(c=>c.name===name);assert.ok(c,`Required completed campaign missing: ${name}`);return c;}
const final=campaign('velocity-diagonal-independent-failure-check');
const screen=campaign('radius-independent-clean-screen');
const smoke=json('audit/smoke-independent-count.json');
const smokeCount=smoke.roots.reduce((n,r)=>n+r.runs.reduce((m,v)=>m+v.shots,0),0);assert.equal(smokeCount,smoke.totalOriginalShots);
const campaignShots=campaigns.reduce((n,c)=>n+c.s.totalEmissions,0),archiveShots=campaignShots+smokeCount;
const weakScenes=['target-reversal-5m','target-reversal-8m','self-lateral-5m','both-moving-5m','random-reversal-5m'];
const aggregate=(scenes,variant)=>scenes.reduce((a,name)=>{const x=screen.s.totals.find(t=>t.scene===name).variants[variant];a.hits+=x.hits;a.shots+=x.shots;return a;},{hits:0,shots:0});
const weakBefore=aggregate(weakScenes,'original'),weakAfter=aggregate(weakScenes,'radius'),diag=screen.s.totals.find(t=>t.scene==='self-diagonal-5m').variants;
const finalValues=final.s.totals[0].variants,finalCandidate=finalValues['position-velocity-continuity'];
assert.ok(finalCandidate&&finalValues.original);assert.ok(finalCandidate.hits/finalCandidate.shots<finalValues.original.hits/finalValues.original.shots-.02,'Conclusion needs manual review: final protection result changed');
const stats=json('audit/radius-screen-statistics/summary.json');
const allStats=json('全批次成对统计/summary.json');
const evidence=json('evidence-index/evidence-summary.json');
const historyProof=json('history-append-proof.json');assert.equal(historyProof.priorPrefixUnchanged,true);
assert.equal(evidence.primary.actualShots,campaignShots);assert.equal(evidence.archiveTotalShots,archiveShots);
assert.equal(evidence.allRequiredRecordsVerified,true);assert.equal(evidence.problems.length,0);
const splitTotals=new Map();for(const c of campaigns){const k=c.protocol.split??'未标记';const v=splitTotals.get(k)??{batches:0,rounds:0,shots:0};v.batches++;v.rounds+=c.runs.length;v.shots+=c.s.totalEmissions;splitTotals.set(k,v);}
const splitNames={'exploration':'候选探索','mechanism-exploration':'速度连续机制探索','screen':'独立12场筛选','normal-geometry-screen':'正常几何筛选','size-mismatch-check':'尺寸错配检查','realtime-integration-clock-check':'墙钟整合检查','stress-screen':'扰动筛选','role-geometry-check':'目标角色检查','timing-check':'真实耗时检查','independent-protection-check':'独立失败场景核验'};
const timing=json('audit/same-input-timing/summary.json');assert.equal(timing.completed,true);
const sourceIndex=json('../自瞄研究_20261202/来源索引.json');assert.equal(sourceIndex.sources.length,sourceIndex.sourceCount);
const methods=json('sections-detailed-methods.json');assert.equal(methods.sections.length,18);
const baseText=read('最终汇报_基础链路与迁移说明正文.txt');
const baseSections=[];for(const block of baseText.split(/(?=^[一二三四五六]、)/m)){if(!block.trim())continue;const lines=block.trim().split(/\r?\n/);const title=lines.shift().replace(/^[一二三四五六]、/,'');baseSections.push({title,paragraphs:lines.join('\n').trim().split(/\n\s*\n/)});}assert.equal(baseSections.length,6);
function parseCsv(text){const rows=[];let row=[],cell='',quoted=false;for(let i=0;i<text.length;i++){const c=text[i];if(c==='"'){if(quoted&&text[i+1]==='"'){cell+='"';i++;}else quoted=!quoted;}else if(c===','&&!quoted){row.push(cell);cell='';}else if((c==='\n'||c==='\r')&&!quoted){if(c==='\r'&&text[i+1]==='\n')i++;row.push(cell);if(row.some(Boolean))rows.push(row);row=[];cell='';}else cell+=c;}if(cell||row.length){row.push(cell);rows.push(row);}assert.equal(quoted,false);const head=rows.shift();return rows.map(r=>{assert.equal(r.length,head.length);return Object.fromEntries(head.map((h,i)=>[h,r[i]]));});}
const routes=parseCsv(read('motion/本轮方案覆盖总表.csv'));assert.equal(routes.length,36);
const coverage=json('motion/本轮方案覆盖来源索引.json');
const protection=argv['protected-result']?json(path.resolve(argv['protected-result'])):null;
const protectText=protection?`结束保护核验：${protection.status==='passed'?'通过':protection.status}；未变化 ${protection.unchanged??'?'} / ${protection.actualProtectedCount??'?'} 项，历史原字节前缀 ${protection.history?.status==='passed'?'通过':protection.history?.status??'未核验'}。`:'结束保护核验：待主任务最终核对。起始清单登记579项，本报告不把起始冻结直接写成结束验证通过。';
function rows2(name,baseline='original',candidate='radius'){
 return campaign(name).s.totals.map(t=>{const a=t.variants[baseline],b=t.variants[candidate];return[label(t.scene),shot(a),shot(b),pp(b.hits/b.shots-a.hits/a.shots)];});
}
function roundsText(name){const p=campaign(name).protocol;return`${p.runs}轮×每轮${p.shots}发/方案/场景；${p.common?.['geometry-mode']??'逐场景指定'}；${p.common?.clock??'fixed'}`;}
function resultTable(name,title,paras=[]){add(title,[...paras,`原始批次：${name}；${roundsText(name)}。`],table(['场景','正常基线','位置连续半径','变化'],rows2(name)));}

add('先看结论：本轮不替换正常游戏自瞄',[
 `正常游戏继续使用当前基线；本轮研究候选全部保持关闭。较有希望的位置连续半径候选，在独立干净筛选的五个预先指定弱项中，从${weakBefore.hits}/${weakBefore.shots}提高到${weakAfter.hits}/${weakAfter.shots}，增加${pp(weakAfter.hits/weakAfter.shots-weakBefore.hits/weakBefore.shots)}；但自身斜向移动从${diag.original.hits}/${diag.original.shots}退到${diag.radius.hits}/${diag.radius.shots}，下降${fmt((diag.original.hitRate-diag.radius.hitRate)*100)}个百分点，六轮全部回退。总体提高不能抵消保护场景失败。`,
 `我们没有停在这一版。随后推导并实现“同时保持当前板位置与速度”的新约束，数学及同输入检查通过，再做干净、0.15像素和0.5像素三档探索，以及新种子的斜移独立失败核验。最后一组仍为基线${finalValues.original.hits}/${finalValues.original.shots}、仅位置连续${finalValues['position-continuity'].hits}/${finalValues['position-continuity'].shots}、位置与速度连续${finalCandidate.hits}/${finalCandidate.shots}。它没有解决已知保护项，不能称为修复成功。`,
 `本轮完成${campaigns.length}个顶层V3批次，实际生成并完成碰撞统计${campaignShots}发；独立冒烟检查${smokeCount}发另列，合计${archiveShots}发。这是实验记录账，不是“所有方案共同命中率”。同输入回放、模块数学检查、旧数据再分析均不增加发弹数。`,
 '预先协议要求通过筛选的候选才参加12类×20轮×100发，即每版24000发的最终确认。本轮没有候选达到这个条件，因此没有启动该最终组。原因是已发现明确回退；不能为了凑数，把未通过方案包装为最终验收方案。',
 '本轮收获是形成可复现的候选实现、明确哪些变化在什么条件下有效或失败，以及建立了能阻止“平均分好看但正常体验退步”的筛选链。下一步优先处理小目标噪声造成的几何/关联问题和几何约束的长期预测一致性，仍需用新数据验证。'
],table(['判断项','本轮结论'],[['发布状态','保留现有正常自瞄；研究候选不启用'],['值得保留的候选线索','半径约束在部分运动弱项有效，但未过保护'],['明确未解决','斜移回退；噪声下稳定跟踪；完整官方入口'],['最终确认','未启动，未达到协议准入条件']]));

add('当前链路与本轮到底改了哪里',[
 '当前链路：画面可见四角与类别/尺寸 → PnP位置姿态 → 装甲关联与整车11维估计 → 未来选板与重力弹道 → 参考轨迹/TinyMPC → 有速度及加速度限制的镜头控制 → 弹丸实际飞行与碰撞。相对目标速度、角速度和未来板点都由观测计算，不能直接拿引擎运动状态代替。',
 '本轮新增实现位于独立研究源码副本：健康判据、半径连续约束、CA/Singer加速度模型、双预测器、直接参考/MPC消融、有界选板滞回、完整时标序列，以及可组合和原YPD观测数学副本。旧PnP、UV、IMM、多板与噪声候选进行了本轮复测。研究开关和EXE均单独留存。',
 '正常worker、正常镜头控制器、游戏弹丸物理与原参赛目录按协议冻结。此报告和研究程序的新增，不代表把试验候选安装进了正常房间。没有新改UI，也没有重新定义已经保留的命中参考百分率。',
 protectText,
 '原参赛自瞄是电脑接入官方RM UA虚拟比赛的数据和控制程序。游戏复用其核心数学组件，但识别输入、观测噪声、时间组织及镜头执行入口经过适配；源码同源不等于完整入口同构。Ubuntu CUDA/TensorRT完整入口尚未实跑，不能用本机worker通过代替。'
],table(['范围','本轮工作','正常使用状态'],[['研究算法','独立源码、开关、EXE与组合验证','不自动启用'],['测试平台','V3合法输入、时钟、均匀发弹及来源记录','与正常游戏分开'],['正式控制/物理','保护清单冻结','继续当前基线'],['原参赛完整入口','原YPD数学交叉检查；完整运行待环境','未宣称已验收']]));

add('公平性：输入从哪里来，结果能说明什么',[
 '算法白名单只有当前可见装甲四角、已有颜色/类别、公开板尺寸和相机参数、采集时间与云台朝向及历史估计。自身地图位置、对方位置/速度、真实板身份、未来轨迹、动作标签和评分真值只可存在于独立场景/物理/评分侧，不能喂给跟踪或选板。均匀发弹不看命中参考或quality，不因失锁删掉难打的弹。',
 '三档几何必须分开读。public-uniform在独立研究世界把同类四面板统一为公开前板尺寸，碰撞和传感共用该模型；ideal保留正常前/侧板几何，声明该面的理想已知尺寸；public-front保留正常几何但统一声明前板大小，专门测试尺寸错配。三档都假定类别已知，不是RGB识别成功率。',
 'V3固定射手角色3，改变role改的是目标。60Hz物理、默认15Hz观测、2发/秒，热身120 tick；22米/秒相对枪口、重力9.7833，继承发射瞬间自己的平移只在物理端。单目标、平地、无限生命/弹药，不代表整局真人联机、热饱和最高射速或所有岗位。射手移动脚本与瞄准方向隔离，确保不同控制器面对同一种运动考题。',
 '正常浏览器还有逐角点GPU遮挡、动画帧、WebGL读回、HTTP、50毫秒操作发送和约60毫秒状态轮询；V3不覆盖这些全部成本。正常与夹具极端俯仰限位还存在显示角/光轴5度偏置差异，近水平测试不能宣称极限角行为一致。',
 '相同种子保证外部运动规则与噪声规则相同；控制不同会改变视野、可见板和收到的帧，所以闭环不要求逐字输入相同。同输入性能回放另行建立。独立审计已确认：主筛静止六次运行只有1种真实轨迹，自身横移/前后/斜移各只有2种起步方向轨迹，其余场景虽然有6种轨迹摘要，也多是同一模板的起点/初相变化。不能将六个种子称为六种广泛独立的运动策略，区间仅描述这组有限模板。见audit/六种子实际变化范围.txt。'
],table(['时钟','如何计时间','适用边界'],[['fixed','只计事先固定的传输与计算成本','隔离数学效果，不能证明提速'],['measured','计真实worker/RPC耗时，再加显式注入项；向16.67ms量化','本机闭环成本，不是完整官方入口'],['realtime','异步worker与墙钟推进，迟到结果不回填过去','独立小检查，非硬实时保证']]));

for(let i=0;i<baseSections.length;i+=2){add(`基础说明：${baseSections[i].title}；${baseSections[i+1].title}`,[...baseSections[i].paragraphs,`【${baseSections[i+1].title}】`,...baseSections[i+1].paragraphs]);}
add('历史已确认收益单独保留，不能与本轮叠加',[
 '以下是先前里程碑/阶段报告的原口径，本轮没有重跑这些发数，也没有改写旧结论。下午版本的收益属于关联门与镜头时刻对齐联合变化；后续万发收益属于游戏弹丸规则修正，不能写成这次研究候选的收益。',
 '原报告入口：开发记录/20261129_自瞄提升与命中参考阶段汇报.txt；里程碑02_实验数据/数据索引.txt；自瞄开发历史.txt。旧批使用当时的输入、板尺寸、物理和测试条件，不能和本轮public-uniform独立筛选拼接成连续提升曲线。'
 ,`本轮过程及结论已追加到开发记录/自瞄开发历史.txt的记录${historyProof.record}。本目录history-append-proof.json证明原${historyProof.priorBytes}字节前缀保持不变，历史由${historyProof.priorBytes}增至${historyProof.newBytes}字节；本报告组装不覆盖或改写历史。`
],table(['历史对照','原结果','可归因范围'],[['5米往返，每版1000发','309→408，+9.9个百分点','机动关联门＋镜头子步时刻对齐的联合收益'],['独立验证，每组400发','142→169→205','分别支持镜头修正和关联门有效；不能拆分上组99发增量'],['同算法、只换弹丸规则，每规则10000发','5592→6819，+12.27个百分点','弹丸继承发射瞬间车速的物理规则修正收益']]));

add('主筛选：12类场景完整结果',[
 `批次radius-independent-clean-screen；每场景每方案${screen.protocol.runs}轮×${screen.protocol.shots}发；公开统一板型、无角点噪声、fixed，传输20毫秒、计算成本5毫秒。第一列五类是预先指定的弱项，后七类含保护与扩展场景。`,
 '只保持当前匹配板位置的半径变换，确实使目标8米往返和自身横移明显改善。但双方运动几乎不变，随机折返略退，自身斜移明确回退。静止、前后、两种旋转没有因此变好，不能只摘前三项展示。'
],table(['场景','正常基线','位置连续半径','变化'],rows2(screen.name),screen.name+'/summary.json'));
const intervals=stats.results.filter(r=>r.scene==='__weak_five_equal_mean__'||r.scene==='self-diagonal-5m');
const diagRuns=screen.runs.filter(r=>r.scene==='self-diagonal-5m');const diagSeeds=[...new Set(diagRuns.map(r=>r.seed))];
add('主筛选统计：收益可信也不能越过保护失败',[
 '统计以整轮为单位做配对重采样，各场景等权；不把同一轮相邻弹丸当成独立样本。主筛统计登记14个声明，并给出Bonferroni调整区间。这里仍是筛选阶段的描述性证据，不是最终确认胜出。',
 `随后全批次成对统计统一登记${allStats.family.familyTests}个声明。弱五项的全家族区间为[${allStats.results.find(r=>r.campaign===screen.name&&r.scene==='__weak_five_equal_mean__').allClaimsFamily95.map(x=>fmt(x*100,3)).join(', ')}]个百分点；斜移为[-8.00,-4.00]个百分点。下表保留先前14声明筛选分析的区间，不能把两种家族口径混用。最终完整表见全批次成对统计/comparison-table.csv。`,
 `五弱项合计${shot(weakBefore)}→${shot(weakAfter)}；改善${pp(weakAfter.hits/weakAfter.shots-weakBefore.hits/weakBefore.shots)}。但斜移下降6个百分点，违反“不出现超过2个百分点明确退步”的保护要求。六轮逐轮差为：${diagSeeds.map(seed=>{const a=diagRuns.find(r=>r.seed===seed&&r.variant==='original'),b=diagRuns.find(r=>r.seed===seed&&r.variant==='radius');return`${seed}: ${a.hits}→${b.hits}/${a.shots}`;}).join('；')}。`,
 '不能用总体加分覆盖保护失败，也不能在看到失败后删掉斜移场景、修改权重或降低门槛。后续速度连续候选是新假设，采用新三臂对照，旧失败记录保留。'
],table(['声明','变化','未校正95%区间','14声明校正区间'],intervals.map(r=>[r.scene==='__weak_five_equal_mean__'?'预先指定五弱项':'自身斜移',pp(r.difference),r.unadjusted95.map(x=>fmt(x*100)).join(' ～ ')+' pp',r.allClaimsFamily95.map(x=>fmt(x*100)).join(' ～ ')+' pp']), 'audit/radius-screen-statistics/summary.json；100000次整轮重采样'));
resultTable('radius-normal-geometry-screen','回到正常几何：收益仍有场景边界',[
 '这里恢复正常游戏的前/侧板几何，并使用理想已知面尺寸。它比统一板型更接近正常模型，但仍没有RGB识别、完整浏览器或真人操作链。',
 '5米往返出现回退，自身斜移仍回退；8米往返和自身横移仍改善。这说明第一组收益不是可以不加区分地套到所有正常玩法。']);
resultTable('radius-public-size-mismatch-check','尺寸声明错配：旋转保护也会受影响',[
 '正常物理几何保持不变，但所有板都按前板尺寸声明。该层是尺寸模型不匹配的压力测试，不代表已有分类器能分辨真实板宽。',
 '小陀螺从71/100降到55/100，不能凭统一板型下旋转持平便宣布抗尺寸误差。不同批次种子与板几何不同，不比较绝对分数高低。']);
resultTable('radius-role-geometry-check','目标角色检查：不是所有角色都改善',[
 '此处role改变目标，射手仍是角色3；正常几何/理想尺寸下比较目标1、4、7。各目标的静止、往返和旋转分别列出。',
 '角色4往返41/100→28/100是另一项回退。这里没有验证全部射手发射器、全角色碰撞配置或多人策略。']);
resultTable('radius-robustness-screen','噪声、延迟、漏帧与标定扰动完整结果',[
 '每行只改协议登记的扰动，不能将不同扰动混为同一种噪声。80毫秒传输另带20毫秒抖动，遮挡150毫秒与20%随机丢帧也分开。正常几何两行同样单列。',
 '角点噪声层的绝对命中仍很低，位置连续约束并未解决小像素目标几何和关联的困难。部分延迟、漏帧和标定扰动改善是有用线索，不能抵消既有干净保护回退。']);

add('失败后继续追查：为什么又做位置与速度连续约束',[
 'Target的真实11维状态为[cx,vx,cy,vy,cz,vz,相位,转速,r,l,高差]。板位置p=c−ρu，瞬时板速度v板=vc−ρwt，其中u=(cosθ,sinθ)、t=(−sinθ,cosθ)，四块板的奇数估计编号取ρ=r+l，其他取r。全部来自估计状态，不引入真实板号。',
 '旧位置连续约束把半径改成ρ新时，补c新=c+Δρu，仅保持当前板位置。若车心速度不改，板速度会跳变−Δρwt。新候选补vc新=vc+Δρwt，并按完整雅可比变换P，严格保持当前匹配板此刻的位置与速度。半径仍用原[0.12,0.40]米，未按成绩调参数。',
 '实现使用新独立副本与--radius-policy=continuous-velocity；原legacy与continuous保留。只支持11维，14维明确拒绝。新速度行对相位、转速、r/l的偏导分别为−Δρwu、Δρt、(∂Δρ)wt；即使转速均值0，对转速的导数也不能漏掉。',
 '模块检查13137项通过，最大位置/速度不变量误差约2.5e−15米/7.1e−15米每秒；完整雅可比有限差分误差约4.3e−8。接口检查6488项，通过720帧新默认对正式基线和720帧旧continuous对旧候选一致性，8种隐藏输入被拒绝。这些是模型与接口证据，新增发弹0。',
 '这仍不保持整段未来轨迹：当前恒定转速与车心CV模型下，未来板位置差的二阶项约为Δρw²u·τ²/2；其他板也会变。硬边界协方差降秩、半径零过程噪声、假转动和错误关联都可能继续存在。数学动机正确不等于它是斜移回退的唯一原因。',
 '源码/推导/独立审查见motion/半径位置速度连续候选说明.txt、半径位置速度连续_独立数学审查.txt及radius-velocity-*-result.json。新EXE SHA与构建前后源码一致性在radius-velocity-build-proof.json中留存。'
]);
for(const name of ['velocity-uniform-clean-mechanism-exploration','velocity-uniform-noise015-mechanism-exploration','velocity-uniform-noise05-mechanism-exploration']){
 const c=campaign(name),noise=c.protocol.common['noise-pixels'];
 add(`速度连续三臂探索：${noise===0?'干净层':noise+'像素噪声层'}`,[
  `批次${name}；${roundsText(name)}。每行同一新批次同时比较正常基线、只保持位置、同时保持位置与速度。不是把新结果接到旧批次基线。`,
  noise===0?'自身斜移仍为55→51→51/80，双方运动18→17→15/80；新增速度约束没有在干净探索中消除保护问题。正常几何、角色4和尺寸失配也保留在表中。':'噪声下结果随场景变化：部分格子改善、部分进一步回退，不能按最好的一格决定启用，也不应因此引入动作标签去切换算法。'
 ],table(['场景','基线','位置连续','位置+速度连续'],c.s.totals.map(t=>[label(t.scene),shot(t.variants.original),shot(t.variants['position-continuity']),shot(t.variants['position-velocity-continuity'])]),name+'/summary.json'));
}
const finalSeeds=[...new Set(final.runs.map(r=>r.seed))];
add('速度连续独立失败核验：没有修复斜移退步',[
 `批次${final.name}；${roundsText(final.name)}。新种子从${final.protocol.seed}开始，候选参数保持冻结。这里只检验已知失败场景，不是假装又完成12类筛选或最终确认。`,
 '三个方案同批完整发弹，位置与速度连续的命中与仅位置连续相同，均低于正常基线。均值或总命中相同不等于内部状态、每帧指令或每发结果完全相同；这里只报告数据支持的命中计数。',
 '新增机制未通过失败场景核验，因此不启动更大的最终组。后续应先检查半径约束对未来板轨迹、协方差以及错误转速的影响，制定新假设；不能无限调参后拿同一批失败数据当独立确认。'
 ,'在568声明的全家族统计中，两个半径候选对基线的斜移差均为−6个百分点，区间均为[−8,−4]个百分点。该区间仍受同模板轨迹范围限制。'
],table(['种子','基线命中/发数','位置连续','位置+速度连续'],finalSeeds.map(seed=>{const r=Object.fromEntries(final.runs.filter(r=>r.seed===seed).map(r=>[r.variant,r]));return[String(seed),shot(r.original),shot(r['position-continuity']),shot(r['position-velocity-continuity'])];}).concat([['合计',shot(finalValues.original),shot(finalValues['position-continuity']),shot(finalCandidate)]]),final.name+'/runs.json'));

add('闭环诊断：命中提高与镜头稳定是两个问题',[
 '独立诊断读取192个既有轮次、7680发旧记录，新增发弹0。5米板在默认分辨率下约9×6像素，0.5像素扰动已经足以显著影响法向和深度。这是具体测试尺度，不是对未来检测器误差的实测标定。',
 '在association-health噪声往返对照，放宽为像素R与马氏关联后，有效比例可从约11%升到86%，但命中仍未改善，镜头角速度和参考角变化反而更大。接收更多观测不等于收到更准确的观测，健康判据也可能尚未触发，目标已经先因关联失败丢失。',
 '静止像素R的一批68发命中中，有61发发生在控制未激活而镜头保持旧角度时。静止命中高不能证明持续稳定跟踪。同样，车心误差不等于装甲点误差；当前可见板可能正确，而车心和半径的分解仍不唯一。',
 '半径候选某批自身横移命中18→34/80，却没有同步降低参考角波动或镜头速度。玩家感觉晕与逐发命中必须分别测；后续不能只追求命中合计，把甩头或大角速度隐藏。',
 '具体记录见audit/closed-loop-diagnosis/闭环诊断说明.txt与analysis-summary.json。离线诊断可用真值找误差来源，但这些评分量没有进入算法。该诊断支持下一轮假设，不直接证明某一个变量是全部失误的根因。'
]);

for(const s of methods.sections)sections.push({...s,title:'候选机制｜'+s.title,orientation:'portrait'});

const tRows=[];for(const c of timing.comparisons)for(const [key,name] of [['allFrames','全部帧'],['bothValid','双方有效'],['bothControlEligible','双方可控']]){const v=c[key];tRows.push([c.candidate+' / '+name,String(v.frames),fmt(v.beforeProcessingMs.p95,4)+'→'+fmt(v.afterProcessingMs.p95,4),fmt(v.beforeWallMs.p95,4)+'→'+fmt(v.afterWallMs.p95,4),fmt((1-v.afterProcessingMs.p95/v.beforeProcessingMs.p95)*100)+'%']);}
add('同输入耗时：测到的是整worker，不是PnP内核',[
 `audit/same-input-timing使用6段已存基线观测，每段180帧，前20帧预热；5方案共${timing.frameRecords}次调用、${timing.measuredFrameRecords}个计时记录，新增发弹0。每段合法请求除会话ID外一致并记录输入SHA，方案次序轮换。`,
 '同样输入并不保证内部跟踪/关联/规划分支相同。失锁或无效输出可能少算很多步骤，因此同时列全部帧、双方有效和双方可控三种口径；即使双方有效也不能将差值全归因于PnP。worker processing包含各内部步骤，RPC墙钟还包括序列化、进程通信和宿主等待。',
 'SQPnP在本机这批整worker更慢；有界yaw搜索变化很小；UV整worker P95有下降，但尚未达到预先登记20%的提速门槛，且闭环命中存在回退。direct实现仍计算MPC，只换输出，不能把它称为删除MPC后的提速结果。',
 '本表是六个顺序片段的小样本描述，不声称跨CPU、温度或负载通用。处理更快还需让可用年龄下降并保证命中非劣，不能只挑一个耗时百分数作为推荐依据。'
],table(['方案/口径','帧数','worker P95毫秒 原→新','RPC P95毫秒 原→新','worker下降'],tRows,'audit/same-input-timing/summary.json'));
const measured=campaign('timing-uniform-measured');
add('真实耗时入账与墙钟检查：结论仍限于当前夹具',[
 `measured批：${roundsText(measured.name)}，方案串行，在没有编译等高负载并行的窗口运行。按本批protocol.json，传输${measured.protocol.common['transport-ms']}毫秒，extra-compute-ms=${measured.protocol.common['extra-compute-ms']}，计入真实RPC耗时${measured.protocol.common['extra-compute-ms']===0?'，没有再加fixed探索的5毫秒服务成本':'并叠加该项显式额外成本'}；每个16.67毫秒物理tick量化后，数毫秒差别可能根本不改变结果可用tick，所以命中一样不能反推耗时相同。`,
 'direct在该批旋转优于基线，但在其他探索批也出现反向结果，未过完整保护筛选。UV在噪声某些探索中有利，在此干净往返却明显更差。不能跨批择优拼成一个万能方案。',
 'realtime另有2场景、每方案20发的小检查，基线/半径在往返2→5/20，自身横移13→13/20。它证明本地异步时钟链能执行并保留晚到结果，不构成统计提速或完整联机表现结论。'
],table(['场景','基线','SQPnP','有界yaw','direct','UV'],measured.s.totals.map(t=>[label(t.scene),...['original','sqpnp','bounded-yaw','direct','uv'].map(v=>shot(t.variants[v]))]),'timing-uniform-measured/summary.json；realtime另见radius-realtime-clock-check'));

add('正确性、可组合性与生产保护验收',[
 '各新候选先做默认开关对基线逐字段一致性，再做数学和输入边界检查。planner默认600帧一致、序列时标/跨±π/非等到达/过期清空等检查；dynamics默认840帧一致，CA/Singer的F、Q、半群、反向虚拟预测与维数检查；组合默认Cartesian和原YPD各600帧一致。',
 '健康、半径、单板以及速度连续族有各自模型和接口记录。新速度连续又独立验证旧continuous模式与旧冻结实现一致。质量结果不能与实际选板/预测器不一致时冒充有效；滞回和单板模式在未验证范围明确标记quality无效，均匀发弹统计仍不使用该值。',
 '原YPD组合保留原观测雅可比映射，扩维的额外加速度列为零；拒绝尚未变换噪声坐标的pixel-R及Cartesian马氏关联选项。该限制是防止单位/坐标混用，不是默认认为原YPD更差。',
 '所有8类隐藏输入拒绝检查用于守住数据边界；V3版本、候选EXE、配置、控制器和生成源前置记录SHA。源码冻结证明这些被记录文件可追溯，外部MSVC/Windows SDK/OpenCV等环境仍需相符，不能称完整操作系统可复现。',
 protectText,
 '本报告组装只读取证据。每个“通过”对应上述具体模块范围，不能把断言数量写成命中效果、F11正常房间验收或官方完整入口成功。'
],table(['证据入口','证明范围'],[['planner/module-v2-final','规划与控制序列合同/默认一致性'],['dynamics/module-v2','14维模型数学/默认CV一致性'],['combo/cartesian-v1；combo/native-v1','组合和原YPD数学路径'],['motion/*-model-result.json、*-interface-result.json','健康/半径/双预测器/速度连续'],['baseline/protected.json；evidence-index/protected-source-verification.json','起始保护清单/最终复核（后者须实际完成）']]));

for(const group of [['A','B','C'],['D','E','H']]){
 const subset=routes.filter(r=>group.includes(r['路线ID'][0]));
 add('36条路线覆盖登记：'+group.join(' / '),[
  `36是主路线登记数，不是36个已实现、有效或晋级的算法。覆盖快照记录本轮新增代码触及${coverage.newCodeRouteCount}条主路线（${coverage.newCodeRoutes.join('、')}），有${coverage.routesWithExploratoryEmissionEvidence}条对应探索发弹证据；组合和参数变体不重复增加路线数。`,
  '表中保留覆盖快照的实施状态；后续C6半径完成独立筛选并失败，位置+速度子项也未修复保护。E3仍只是direct/MPC消融，不冒充五次过渡完成。所有最终启用判断以本报告前面的保护结果为准。完整旧阶段事实、资料和批次在motion/本轮方案覆盖总表.csv，不因汇总删去未完成项。'
 ],table(['ID/路线','已做或当前状态','尚缺'],subset.map(r=>[r['路线ID']+' '+r['路线'],r['当前状态']+'；'+r['本轮实际内容'],r['限制与尚缺']])));
}

for(let offset=0;offset<sourceIndex.sources.length;offset+=16){const ss=sourceIndex.sources.slice(offset,offset+16);add(`31组来源索引：${offset+1}—${offset+ss.length}`,[
 '来源包括国内多校RM开源、国外RM以及视觉/估计一手资料；不是穷尽所有互联网，也不把作者成绩当成本机成绩。固定commit只在索引已有核验时填写，未固定者保留其限制。',
 '上科大GitHub源码可作为已读实现依据；飞书完整文档再次访问失败，尚未完整读取，相关内容不能写成已经逐章掌握。其他作者标记未完成的模块，也不能当现成成熟算法直接照搬。详细文件和原始URL保留在自瞄研究_20261202/来源索引.json。'
 ],table(['来源/版本','关联思路','原始链接与限制'],ss.map(s=>[`${s.owner??s.id}\n${s.id}\n${s.commit?'commit '+s.commit.slice(0,12):'未在索引固定commit'}`,(s.topics??[]).join('、'),`${s.url}\n${s.limits??''}`])));}

add('哪些工作没有完成，为什么没有继续硬做',[
 '没有候选通过完整准入，所以没有每版24000发最终确认，也没有替换正常游戏。未完成不等于遗失：失败、未实现和缺条件分别登记，原数据保留。',
 '官方完整比赛环境未提供，Ubuntu CUDA/TensorRT完整入口当前不能远程运行。本机已经做CPU合同与原观测数学交叉检查，但图像/姿态同槽、真实推理耗时、输出接口、官方执行器和状态反馈仍需完整入口验收。不能以“同一份核心代码”保证迁回无需工作。',
 '当前识别替代入口没有真实RGB，因此角点精修、检测噪声实测拟合、YOLO关键点新板数据集、分类错误和复杂遮挡无法在这组四角数据上证明。多目标交会、目标身份切换、最大射速和完整F11真人对战也不在当前单目标宿主成绩里。',
 '尚未实现或尚不完整：迟到观测的有界历史重算、真正持续突变检测、原方案中的五次换板过渡、逐未来样本的迭代拦截、实测执行器反馈/前馈优化、更多时间相关误差模型。已尝试的双CV-IMM不能冒充CA/Singer；新增CA/Singer也没有因维数更大而自动产生收益。',
 '本轮修复过生成/测试层的问题：早期规划序列覆盖不足被改为400毫秒后重新冻结；dynamics早期质量预测漏Q在正式候选前修正；组合CLI插入顺序冲突修复于新准备脚本；双预测器首版准备器遇到构造锚点命中两处后保护性失败，其日志保留。早期怀疑旧V2缺少CupGeometry编译依赖，实际检查V2可以编译，不能写成修好了旧编译bug。这些不是命中改善；速度连续也只是研究候选的一致性变化，不能写成修复了正常游戏已有的速度bug。',
 '下一轮建议先做两条窄而可验证的工作：一是用同一批合法角点研究法向不确定性、关联与假转动，二是研究保持可观测板轨迹且不过度确信的几何约束。仍保持正常基线，先以固定协议验证弱项与斜移/前后/旋转保护，再考虑组合与正式启用。'
]);

add('按实际登记类别计数：最终确认组为0',[
 '65720发包含探索、筛选、机制核验、尺寸/角色/压力与时钟检查，不能统称为正式确认发数。下表直接按protocol.split分组，不用结果好坏重新分类。另有19发独立smoke，不加入候选命中对照。',
 '最终确认阶段每版24000发未启动，实际发数0。研究任务完成了本轮已登记探索、筛选与失败检查；并未完成一个可发布候选的最终验收。'
],table(['协议split / 类别','批次','轮数','实际发弹'],[...splitTotals].map(([k,v])=>[k+' / '+(splitNames[k]??k),String(v.batches),String(v.rounds),String(v.shots)]).concat([['最终确认', '0','0','0']])));
add('本轮总账：发弹、回放、旧数据各算各的',[
 `自动读取${campaigns.length}个已完成顶层V3 summary，逐场景shots与runs.json求和交叉一致，共${campaignShots}发；${smoke.totalRounds}轮原始smoke共${smokeCount}发，合计${archiveShots}发。没有使用预期总数作为程序输入，也没有把同一基线在多个比较表里重复计算。`,
 '下表是各独立批次的原始发弹量。不同批次即使结果完全一致，只要确实重新运行并生成弹丸，仍是独立运行记录；同一个记录被离线重算、比较或复制为负对照，不新增发弹。各批次不能汇总为算法胜率。',
 '此前8400发与续作71010发是旧阶段档案，未计入本轮。后者包含70960发有效对照、40发时序失败和10发smoke，沿用旧报告边界；本轮也不会重新包装成成功。',
 `本组装器交叉核对summary与run汇总；独立evidence-index已完成原始JSONL/逐发计数与文件来源检查：${evidence.primary.campaigns}批、${evidence.primary.rounds}轮、${evidence.primary.actualShots}发，独立smoke ${evidence.smoke.independentlyVerifiedRounds}轮${evidence.smoke.independentlyVerifiedShots}发，记录问题${evidence.problems.length}项，所有所需记录计数一致。最终保护核验见独立protected-source-verification.json；输入/时序合同仍由V3校验与独立审计提供，不能仅靠文件哈希推导。`
],table(['批次','轮数','原始发弹数'],campaigns.map(c=>[c.name,String(c.runs.length),String(c.s.totalEmissions)]).concat([['独立smoke',String(smoke.totalRounds),String(smokeCount)],['合计（不是共同胜率）',String(campaigns.reduce((n,c)=>n+c.runs.length,0)+smoke.totalRounds),String(archiveShots)]])));

add('复现与逐发证据：从哪里查一发、一个方案和一次失败',[
 '建议先读本报告结论和正式12场表，再按候选章节找到批次。在每个批次下，protocol.json是预先参数，manifest.json是来源与实际二进制，runs.json是一轮一行，summary.json是按场景汇总，comparison.json记录V3校验。每轮目录有report.json、shots.jsonl、frames.jsonl、scorer-truth.jsonl等原始记录。',
 '逐发索引已生成并通过计数核验。入口：evidence-index/证据索引说明.txt、rounds.csv、shot-files-index.csv、shot-record-index.csv。最后一项可定位原JSONL、行号、shotId、发射时间和命中判定；smoke-*分开登记。全部成对统计见全批次成对统计/comparison-table.csv。',
 '复现应使用封存候选EXE、对应DLL/配置和当批协议，先验证SHA，再在空闲本机跑同一V3脚本。tests/PrepareFrozenCampaignReplay.cjs和motion/封存实验重放准备工具说明.txt给出准备流程；该工具仅准备运行目录，11用例192断言已通过，0子进程/0新发弹，不能说历史批次已经全部重跑。不要从今天的源码重新编译后声称复现了旧二进制。默认不开启任何研究候选。',
 '报告重组：node tests/AssembleTotalAimReport.cjs --date='+date+'，同时传入--protected-result=<已完成核验JSON绝对路径>。组装器只生成正文JSON/TXT与来源清单，不启动实验、不改历史。交付PDF、逐页图像和渲染清单由tests/BuildTotalAimReport.py --sections <sections-final.json> --date '+date+'单独生成并核验；以对应交付清单记录为准。',
 '本轮结论仍是保留正常基线、保留有价值但未过关的候选和完整失败证据。后续任何“启用”应对应新冻结版本、合法输入、同批保护通过和独立确认，不能只引用这里最好的某个百分数。'
],table(['文件入口','用途'],[['本轮协议.txt；协议补充_速度连续约束.txt','范围、门槛与停止条件'],['sections-final.json；sections-final.txt','可重组最终正文'],['sections-final-assembly.json','正文输入SHA、动态计数与保护状态'],['evidence-index/evidence-summary.json','最终逐文件/逐发核验总账'],['motion/本轮方案覆盖总表.csv','36路线完整状态与未完成项'],['../自瞄研究_20261202/来源索引.json','31组原始来源'],['planner、dynamics、combo、motion','候选实现、生成工具和模块记录']]));

const report={title:'whugamaster 自瞄全链路研究与对照验收报告',subtitle:`任务起于2026-12-02夜，报告日期${date}｜研究候选、失败保护与可追溯证据｜正常游戏继续使用原基线`,
 executiveSummary:[
  '使用结论：继续使用当前正常自瞄。本轮实现并对照了多类研究候选，但没有方案通过全部准入条件，因此没有替换正常房间，也没有启动最终确认组。',
  '主要发现：位置连续的半径约束在五个弱项中从818/3000提高到1112/3000，增加9.8个百分点；自身斜移却从423/600退到387/600。补充速度连续后仍未消除这项退步。报告保留收益，也保留失败。',
  `证据规模：${campaigns.length}个对照批次${campaignShots}发，独立smoke ${smokeCount}发，共${archiveShots}发。回放与副本不重复计数。覆盖清单有36条主路线，其中17条对应本轮探索命中记录；不是36条都已实现或有效。`,
  '阅读指引：第1—3节看结论、现有链路与数据边界；第8—18节看独立筛选及回退；第20—37节逐项解释候选原理、来源和同条件效果。最后附覆盖状态、来源、未完成事项与逐发复核入口。',
  '正式程序保护：579项文件保持一致；原参赛完整Ubuntu入口与官方环境尚未验收。自瞄历史已追加记录34，旧记录与旧里程碑全部保留。'
 ],author:'珞珈狐开发记录',footer:'RM UA 虚拟比赛研究；不同批次不可拼接；候选未启用',sections};
const out=path.resolve(root,argv.output??'sections-final.json');assert.ok(!inputs.has(out),'Refuse to overwrite an input');
const txt=out.replace(/\.json$/i,'.txt');assert.notEqual(txt,out);assert.ok(!inputs.has(txt));
const lines=[report.title,'报告日期：'+date,report.subtitle,'',...report.executiveSummary,'','目录',...sections.map((s,i)=>`${i+1}. ${s.title}`)];
sections.forEach((s,i)=>{lines.push('',`${i+1}. ${s.title}`,'',...s.paragraphs.flatMap(p=>[p,'']));if(s.table){if(s.table.caption)lines.push(s.table.caption);lines.push(s.table.headers.join('\t'));for(const r of s.table.rows)lines.push(r.map(v=>String(v).replace(/\r?\n/g,' / ')).join('\t'));lines.push(...(s.table.notes??[]));}});
fs.writeFileSync(out,JSON.stringify(report,null,2)+'\n');fs.writeFileSync(txt,lines.join('\n')+'\n');
const manifest={schema:'whuga-final-report-assembly-v1',date,assembledAt:new Date().toISOString(),newProjectileEmissions:0,root,sections:sections.length,campaigns:campaigns.length,campaignShots,smokeShots:smokeCount,archiveShots,protectedVerification:protection?{status:protection.status,overallPassed:protection.overallPassed}: {status:'pending-final-review'},inputs:[...inputs.values()],outputs:[out,txt].map(p=>({path:p,sha256:sha(fs.readFileSync(p))})),scope:'Document only; no PDF rendering, no experiment, no production/history changes.'};
fs.writeFileSync(out.replace(/\.json$/i,'-assembly.json'),JSON.stringify(manifest,null,2)+'\n');
console.log(JSON.stringify({out,txt,sections:sections.length,campaigns:campaigns.length,campaignShots,smokeShots:smokeCount,archiveShots,protected:manifest.protectedVerification,newProjectileEmissions:0}));
