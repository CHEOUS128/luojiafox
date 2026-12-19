"""Build the single user-facing report from the three preserved stage records."""
from pathlib import Path
import csv,json,hashlib,sys

root=Path(__file__).resolve().parents[1]
out=root/'开发记录/自瞄研究'
work=Path(sys.argv[1]).resolve()
load=lambda p:json.loads(p.read_text(encoding='utf-8-sig'))
prior=load(work/'sections-prior-stages.json')
latest=root/'开发记录/自瞄总评_20261202'
current=load(latest/'sections-final.json')
sections=current['sections']
sections[0]['title']='使用结论：三阶段研究均未替换正常游戏自瞄'
sections[0]['paragraphs'].insert(0,'本报告合并正常版本之后的三轮全部研究：第一轮底座与8400发主对照、扩展续作71010发实际运行记录，以及最后总评65739发。已完成对照批次可相加为145080发；首轮另有中断、合同和试跑记录，完整历史实际发弹总数仍需按来源复核，不能把三个标题数字的和当总账。')
for section in sections:
    section['paragraphs']=[p.replace('本轮','最后总评阶段') for p in section.get('paragraphs',[])]
    # Keep old report text byte-for-byte in archive; only the consolidated reading copy gets live references.
    section['paragraphs']=[p.replace('复现与逐发证据','复现与逐发证据') for p in section['paragraphs']]
tail={
 'title':'统一归档以后怎样复核：先读总报告，需要时恢复原路径',
 'paragraphs':[
  '从现在起正常阅读只看本目录的总报告与方案总表。三份旧报告、全部原始数据、脚本快照、失败/撤回候选、源码和程序封存集中存于原始归档；内容相同的文件只存一份对象，恢复时仍还原每个原路径。这是存储去重，不是样本数去重。',
  '归档中的原manifest、绝对路径、逐发索引和旧结论保持原字节。默认恢复工具将它们解到本机AppData下，避免在工程重新铺开十万份文件。只需阅读某阶段，可用--stage选择原目录名。',
  '复跑旧脚本时，需要在对应同版本仓库中恢复旧位置：python tests/RestoreUnifiedAimResearch.py --destination <whugamaster绝对路径>。旧脚本保留原默认路径和源哈希，恢复以后再按原协议运行；回放准备器可从封存artifact重映射当前runtime目录。恢复本身不运行算法、不发弹。',
  '归档索引记载全部原文件路径、大小和SHA；每个40MiB分卷有独立SHA，恢复时校验压缩卷与解压内容，遇到已有不同文件会停止。原解压态还保留在维护机的本机文档归档中。Git历史也可查看整理前结构。',
  '这次整理没有更改自瞄控制或物理。游戏基地提示、弹丸球形外观属于另外的游戏维护；不得记成自瞄命中提高。原参赛完整Ubuntu/官方入口仍待后续验收。'
 ],
 'table':{'headers':['入口','用途'],'rows':[
  ['正常版之后全部自瞄研究汇总.pdf / .txt','完整链路、三阶段方法、所有关键对照与未完成项'],
  ['方案与实验总表.csv','各阶段原始场景/对照记录；不跨批拼收益'],
  ['原始归档/归档清单.json','阶段文件数、原大小、分卷SHA与恢复工具'],
  ['原始归档/原路径与逐文件SHA.json.gz','全部旧文件的原路径、字节数和SHA'],
  ['tests/RestoreUnifiedAimResearch.py','只校验或恢复原记录，不执行实验']
 ]}}
# The overview and stage history come before current-stage details, all within one artifact.
combined=sections[:3]+prior['sections']+sections[3:]+[tail]
report={'title':'正常版之后全部自瞄研究汇总','subtitle':'2026-12-02—12-03｜首轮、续作、总评统一整理｜正常游戏继续使用现有自瞄',
 'author':'珞珈狐开发记录','footer':'三阶段研究完整归档；原条件与失败结论保留',
 'executiveSummary':[
  '本报告集中解释正常版之后做了什么、为什么做、实际效果、组合取舍和最终去留。原来的三轮资料不再作为三套平行入口。',
  '使用结论：当前正常自瞄继续使用。最后阶段的半径约束五弱项818→1112/3000，但斜移423→387/600；补速度连续仍未消除退步。其他候选也没有通过全部准入。',
  '计数边界：已完成对照批次共145080发。续作实际71010发、总评实际65739发各自已分清失败与试跑；首轮8400是主对照口径，其余开发记录另保留，尚不填一个冒充完整的历史实际发数。',
  '原始资料集中为可校验分卷归档，需要复核时恢复原路径。方案来源、未完成项和访问阻塞均保留，不把源码阅读、模块检查或旧数据复算算成命中提升。'
 ],'sections':combined}
work.mkdir(parents=True,exist_ok=True)
(work/'统一总报告正文.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
out.mkdir(parents=True,exist_ok=True)
rows=[]
stage1=load(root/'开发记录/自瞄研究_20261202/阶段交付.json')
for suite in stage1['suites']:
    rows.append({'阶段':'01首轮','批次':suite['name'],'场景':'各场景等权汇总','原记录口径':json.dumps(suite,ensure_ascii=False,separators=(',',':'))})
stage2=root/'开发记录/自瞄研究续作_20261202/候选逐场景对比表.csv'
with stage2.open(encoding='utf-8-sig',newline='') as stream:
    for row in csv.DictReader(stream):rows.append({'阶段':'02续作','批次':row.get('campaign',row.get('批次','见原记录')),'场景':row.get('scene',row.get('场景','见原记录')),'原记录口径':json.dumps(row,ensure_ascii=False,separators=(',',':'))})
with (latest/'全批次成对统计/comparison-table.csv').open(encoding='utf-8-sig',newline='') as stream:
    for row in csv.DictReader(stream):rows.append({'阶段':'03总评','批次':row['campaign'],'场景':row['scene'],'原记录口径':json.dumps(row,ensure_ascii=False,separators=(',',':'))})
with (out/'方案与实验总表.csv').open('w',encoding='utf-8-sig',newline='') as stream:
    headers=['阶段','批次','场景','基线','候选','原命中','新命中','每版发数','变化百分点','区间下限百分点','区间上限百分点','原记录口径']
    writer=csv.DictWriter(stream,fieldnames=headers);writer.writeheader()
    for row in rows:
        source=json.loads(row['原记录口径'])
        if 'beforeHits' in source:
            row.update({'基线':source.get('baseline',''),'候选':source.get('candidate',''),
                '原命中':source['beforeHits'],'新命中':source['afterHits'],'每版发数':source.get('shotsPerVariant',''),
                '变化百分点':source.get('differencePP',float(source.get('difference',0))*100),
                '区间下限百分点':source.get('intervalLowerPP',float(source.get('unadjusted95Lower') or 0)*100),
                '区间上限百分点':source.get('intervalUpperPP',float(source.get('unadjusted95Upper') or 0)*100)})
        writer.writerow(row)
print(json.dumps({'sections':len(combined),'tableRows':len(rows),'newProjectileEmissions':0},ensure_ascii=False))
