"""Build a fully local, searchable shot viewer from frozen acceptance CSVs."""
import argparse
import csv
import hashlib
import html
import json
import os
from pathlib import Path

p = argparse.ArgumentParser()
p.add_argument('directory', type=Path)
p.add_argument('output', type=Path)
p.add_argument('--expected-shots-per-version', type=int, default=10000)
p.add_argument('--comparison-kind', choices=['controller', 'physics'], default='controller')
a = p.parse_args()
rows = []
files = []
for variant in ('baseline', 'candidate'):
    source = a.directory / f'{variant}-shots.csv'
    with source.open(encoding='utf-8-sig', newline='') as stream:
        part = list(csv.DictReader(stream))
    if len(part) != a.expected_shots_per_version:
        raise ValueError(f'{variant}: expected {a.expected_shots_per_version}, got {len(part)}')
    for row in part:
        row['variant'] = variant
    rows.extend(part)
    files.append({'file': source.name, 'path': os.path.relpath(source, a.output.parent).replace('\\', '/'),
                  'rows': len(part), 'sha256': hashlib.sha256(source.read_bytes()).hexdigest()})
with (a.directory / 'comparison-groups.csv').open(encoding='utf-8-sig', newline='') as stream:
    groups = list(csv.DictReader(stream))
summary = json.loads((a.directory / 'summary.json').read_text(encoding='utf-8-sig'))
raw_links = [{'file': name, 'path': os.path.relpath(a.directory / name, a.output.parent).replace('\\', '/')}
             for name in ('summary.json', 'comparison.json', 'baseline.jsonl.gz', 'candidate.jsonl.gz')
             if (a.directory / name).is_file()]
columns = ['variant', 'scene', 'shooterMotion', 'distance', 'targetRole', 'seed', 'runId', 'shotId',
           'shotTime', 'hit', 'reason', 'panel', 'probability', 'qualityReason', 'tracking',
           'delayTicks', 'observationTicks', 'yaw', 'pitch', 'observationTime', 'qualityValid',
           'inputContract', 'inheritMotion', 'uncertaintyNorm', 'aimYawNorm', 'aimPitchNorm',
           'observationAge', 'innovationNorm', 'switchRecency', 'speedFlightNorm', 'turnRateAbs']
labels = ['版本', '目标动作', '发弹方动作', '距离/m', '目标兵种', '随机种子', '轮次', '弹丸号',
          '发弹时刻/s', '实际命中', '判定原因', '板面', '发弹时估计概率', '概率状态', '跟踪状态',
          '观测延迟/tick', '观测间隔/tick', '方位角/rad', '俯仰角/rad', '观测时刻/s', '质量有效',
          '输入约定', '继承移动规则', '不确定性归一化', '横向偏差归一化', '纵向偏差归一化',
          '观测年龄/s', '创新归一化', '切板近期量', '运动飞行量', '估计转率绝对值']
payload = json.dumps({'comparisonKind': a.comparison_kind, 'columns': columns, 'labels': labels, 'rows': [[r.get(k, '') for k in columns] for r in rows],
                      'groups': groups, 'files': files, 'rawLinks': raw_links, 'summary': summary}, ensure_ascii=False, separators=(',', ':')).replace('</', '<\\/')
page = r'''<!doctype html><html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>珞珈狐 · 里程碑02逐发实验</title><style>
:root{font-family:"Segoe UI","Microsoft YaHei",sans-serif;color:#dce7e9;background:#101b23;color-scheme:dark}*{box-sizing:border-box}
body{margin:0;padding:28px;line-height:1.6}main{max-width:1500px;margin:auto}h1{font-size:28px;margin:0}h2{font-size:20px;margin-top:30px}
p{color:#b9cbd0}strong{color:#fff}.sub{color:#8fb1bd}.cards{display:grid;grid-template-columns:repeat(3,1fr);gap:14px;margin:22px 0}
.card{border:1px solid #3b5665;border-radius:9px;padding:16px;background:#182b37}.card b{font-size:26px;display:block;color:#9dd8ec}
.table-wrap{overflow:auto;border:1px solid #365362;border-radius:7px}table{border-collapse:collapse;width:100%;font-size:13px;white-space:nowrap}
th,td{padding:9px 12px;text-align:left;border-bottom:1px solid #2e4551}th{background:#233e4d;position:sticky;top:0;z-index:1}tbody tr:nth-child(even){background:#182b35}
tbody tr:hover{background:#244455}.toolbar{display:flex;gap:12px;flex-wrap:wrap;align-items:end;margin:16px 0}label{display:grid;gap:4px;font-size:13px;color:#a9c3cd}
select,input,button{font:inherit;padding:8px 10px;border:1px solid #4f7182;border-radius:4px;background:#1b3443;color:#edf8fb}button{cursor:pointer}
.warning{border-left:4px solid #e0ab68;padding:12px 16px;background:#332b20;color:#f0d8b4}.small{font-size:12px}.pager{display:flex;gap:15px;align-items:center;margin:15px 0}
.long{max-height:650px}.hit{color:#97ddc4}.miss{color:#f4b59b}a{color:#a7d9eb}.hash{overflow-wrap:anywhere;font:12px Consolas,monospace}
@media(max-width:700px){body{padding:16px}.cards{grid-template-columns:1fr}h1{font-size:23px}}
</style><main><h1>珞珈狐 · 里程碑02逐发实验</h1><p class="sub">每颗实际弹丸均可查询 · 数据全部在本文件内 · 不连接网络</p>
<div class="warning">本页是冻结条件下的软件实验记录。可见装甲四角替代识别；游戏真值只在观测生成和评分端，自瞄输入不含引擎位置或真实速度。不同物理规则、输入和版本的结果必须分别比较。该数据不等于正式比赛整局成绩。</div>
<p id="comparison-scope"></p><div class="cards"><div class="card"><span id="before-title">旧镜头基线</span><b id="before"></b><span id="before-count"></span></div><div class="card"><span id="after-title">本轮候选</span><b id="after"></b><span id="after-count"></span></div><div class="card">命中率差<b id="delta"></b><span>单位：百分点；详细区间见分组表与原始报告</span></div></div>
<h2>同工况对照</h2><div class="table-wrap"><table id="groups"><thead><tr><th>目标动作</th><th>发弹方动作</th><th>距离/m</th><th>目标兵种</th><th>延迟/tick</th><th>轮数</th><th>每版发数</th><th id="before-hits">旧版命中</th><th id="after-hits">候选命中</th><th id="before-rate">旧版率</th><th id="after-rate">候选率</th><th>差/百分点</th><th>配对95%区间/百分点</th></tr></thead><tbody></tbody></table></div>
<p class="small">每种条件使用相同种子与路线。置信区间按整轮配对计算；少量探索轮次不并入正式总数。算法输入与弹丸规则见同目录说明和完整报告。</p>
<h2>逐发明细</h2><div class="toolbar"><label>版本<select id="variant"><option value="">全部</option><option value="baseline">旧镜头基线</option><option value="candidate">本轮候选</option></select></label><label>目标动作<select id="scene"></select></label><label>发弹方动作<select id="motion"></select></label><label>实际命中<select id="hit"><option value="">全部</option><option value="1">命中</option><option value="0">未中</option></select></label><label>轮次/种子/判定搜索<input id="query" placeholder="如：62001、armor、body"></label><button id="export">导出当前筛选CSV</button></div>
<p id="count"></p><div class="table-wrap long"><table id="shots"><thead></thead><tbody></tbody></table></div><div class="pager"><button id="prev">上一页</button><span id="page"></span><button id="next">下一页</button></div>
<h2>数据完整性</h2><p>本页展示每一发的主要字段。以下原文件保留完整质量特征、版本与逐发记录；CSV及本页为展示副本，不重复算作新实验。</p><div id="raw-links"></div><div id="hashes"></div>
<p><a href="历史数据说明.txt">历史16000发数据说明</a> · <a href="历史实验.zip">历史原始数据包</a></p><p class="small">统计口径：真实生成弹丸的一次最终装甲命中判定。未知概率以“—”显示，不按0处理。热量等待没有实际发出的尝试不计发数。</p></main>
<script id="data" type="application/json">__PAYLOAD__</script><script>
'use strict';const data=JSON.parse(document.getElementById('data').textContent),$=id=>document.getElementById(id),idx=Object.fromEntries(data.columns.map((k,i)=>[k,i]));
const physics=data.comparisonKind==='physics',versionName=v=>physics?(v==='baseline'?'原弹丸规则':'继承移动规则'):(v==='baseline'?'旧镜头':'本轮候选');
$('before-title').textContent=versionName('baseline');$('after-title').textContent=versionName('candidate');
$('before-hits').textContent=versionName('baseline')+'命中';$('after-hits').textContent=versionName('candidate')+'命中';
$('before-rate').textContent=versionName('baseline')+'命中率';$('after-rate').textContent=versionName('candidate')+'命中率';
$('variant').options[1].textContent=versionName('baseline');$('variant').options[2].textContent=versionName('candidate');
$('comparison-scope').textContent=physics?'对比范围：同一自瞄输入与同一镜头控制，改变游戏弹丸是否继承车辆运动的规则。该差异是物理规则修正效果，不能归为纯算法收益。本页复用两套已完成试验的基线数据，新增发弹0发。':'对比范围：同一输入、同一物理规则下的镜头控制对照；未显示收益的候选保持实验状态。';
const motionNames={stationary:'静止','fullspeed-reversal':'全速往返','random-reversal':'随机反向',spin:'Q旋转','moving-jump':'移动跳跃',lateral:'横移','fore-aft':'前后','diagonal':'斜向'};
const name=x=>motionNames[x]||x,pc=x=>(Number(x)*100).toFixed(1)+'%',pp=x=>(Number(x)*100).toFixed(2),isHit=r=>r[idx.hit]==='1'||r[idx.hit]==='true';
for(const [variant,prefix] of [['baseline','before'],['candidate','after']]){const rows=data.rows.filter(r=>r[idx.variant]===variant),hits=rows.filter(isHit).length;$(prefix).textContent=pc(hits/rows.length);$(prefix+'-count').textContent=hits+' / '+rows.length+' 发';}
const b=data.rows.filter(r=>r[idx.variant]==='baseline'),c=data.rows.filter(r=>r[idx.variant]==='candidate');$('delta').textContent=((c.filter(isHit).length/c.length-b.filter(isHit).length/b.length)*100).toFixed(2);
for(const g of data.groups){const tr=document.createElement('tr');for(const value of [name(g.targetMotion),name(g.shooterMotion),g.distance,g.targetRole,g.delayTicks,g.runs,g.shotsPerVersion,g.baselineHits,g.candidateHits,pc(g.baselineRate),pc(g.candidateRate),pp(g.difference),pp(g.differenceLow95)+' 至 '+pp(g.differenceHigh95)]){const td=document.createElement('td');td.textContent=value;tr.append(td);}$('groups').tBodies[0].append(tr);}
for(const [control,key] of [['scene','scene'],['motion','shooterMotion']]){$(control).append(new Option('全部',''));for(const value of [...new Set(data.rows.map(r=>r[idx[key]]))])$(control).append(new Option(name(value),value));}
const head=document.createElement('tr');data.labels.forEach(label=>{const th=document.createElement('th');th.textContent=label;head.append(th);});$('shots').tHead.append(head);
let filtered=data.rows,page=0;const size=100;
function render(){const first=page*size,part=filtered.slice(first,first+size),body=$('shots').tBodies[0];body.replaceChildren();for(const row of part){const tr=document.createElement('tr');row.forEach((value,i)=>{const td=document.createElement('td'),key=data.columns[i];td.textContent=key==='probability'?(value===''?'—':pc(value)):key==='hit'?(isHit(row)?'命中':'未中'):key==='variant'?versionName(value):key==='scene'||key==='shooterMotion'?name(value):value;if(key==='hit')td.className=isHit(row)?'hit':'miss';tr.append(td);});body.append(tr);}$('count').textContent='筛选 '+filtered.length+' 发，其中命中 '+filtered.filter(isHit).length+' 发；本页 '+part.length+' 行。';$('page').textContent=(filtered.length?page+1:0)+' / '+Math.ceil(filtered.length/size);$('prev').disabled=page===0;$('next').disabled=first+size>=filtered.length;}
function filter(){const q=$('query').value.trim().toLowerCase();filtered=data.rows.filter(r=>(!$('variant').value||r[idx.variant]===$('variant').value)&&(!$('scene').value||r[idx.scene]===$('scene').value)&&(!$('motion').value||r[idx.shooterMotion]===$('motion').value)&&(!$('hit').value||r[idx.hit]===$('hit').value)&&(!q||r.join(' ').toLowerCase().includes(q)));page=0;render();}
for(const id of ['variant','scene','motion','hit'])$(id).onchange=filter;$('query').oninput=filter;$('prev').onclick=()=>{page--;render();};$('next').onclick=()=>{page++;render();};
$('export').onclick=()=>{const escape=x=>'"'+String(x).replaceAll('"','""')+'"',csv='\ufeff'+[data.labels,...filtered].map(r=>r.map(escape).join(',')).join('\r\n'),url=URL.createObjectURL(new Blob([csv],{type:'text/csv;charset=utf-8'})),link=document.createElement('a');link.href=url;link.download='珞珈狐_筛选逐发数据.csv';link.click();URL.revokeObjectURL(url);};
for(const file of [...data.files,...data.rawLinks]){const a=document.createElement('a');a.href=file.path;a.textContent=file.file;a.style.marginRight='16px';$('raw-links').append(a);}
for(const file of data.files){const p=document.createElement('p');p.className='hash';p.textContent=file.path+' · '+file.rows+'行 · SHA256 '+file.sha256;$('hashes').append(p);}render();
</script></html>'''.replace('__PAYLOAD__', payload)
a.output.parent.mkdir(parents=True, exist_ok=True)
a.output.write_text(page, encoding='utf-8')
print(json.dumps({'output': str(a.output), 'rows': len(rows), 'sources': files}, ensure_ascii=False))
