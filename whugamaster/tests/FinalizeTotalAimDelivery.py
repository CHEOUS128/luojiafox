"""Seal already-reviewed reports; this script performs no experiment or source edit."""
from pathlib import Path
from datetime import datetime, timezone, timedelta
import hashlib
import json

root = Path(__file__).resolve().parents[1]
out = root / '开发记录/自瞄总评_20261202'
read = lambda p: json.loads(p.read_text(encoding='utf-8-sig'))
sha = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
evidence = read(out / 'evidence-index/evidence-summary.json')
protected = read(out / 'evidence-index/protected-source-verification.json')
statistics = read(out / '全批次成对统计/summary.json')
assert evidence['archiveTotalShots'] == 65739 and evidence['allRequiredRecordsVerified']
assert protected['overallPassed'] and protected['unchanged'] == 579
assert statistics['uniqueReusedRunRecords'] == 1468 and statistics['uniqueReusedShotRecords'] == 65720
history = root / '开发记录/自瞄开发历史.txt'
assert history.read_bytes().startswith((out / 'baseline/history-before.txt').read_bytes())
assert history.read_text(encoding='utf-8-sig').count('记录 34') == 1
assembly = read(out / 'sections-final-assembly.json')
assert assembly['protectedVerification']['overallPassed']
now = datetime.now(timezone(timedelta(hours=8))).isoformat()
documents = []
for stem, count, details in [
    (out / '自瞄方案总评与验收报告_20261203', 35, [8,25]),
    (root / '开发记录/自瞄开发历史', 21, [21]),
]:
    file = stem.with_suffix('.manifest.json')
    manifest = read(file)
    assert manifest['rendering']['pages'] == count
    assert manifest['rendering']['allPagesRendered'] and not manifest['rendering']['violations']
    manifest['rendering']['manualVisualReview'] = 'passed'
    manifest['rendering']['manualReviewDetail'] = {
        'reviewedAt':now, 'allPagesCheckedViaContactSheets':True,
        'fullSizeDetailPages':details,
        'findings':'Chinese glyphs, tables, headers, page order and boundaries reviewed; no clipping or overlap observed.',
    }
    file.write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    documents.append({'pdf':str(stem.with_suffix('.pdf')),'pages':count,
        'sha256':sha(stem.with_suffix('.pdf')),'visualReview':'passed','manifest':str(file)})
result = {
    'schema':'whuga-total-aim-final-delivery-v1','completedAt':now,
    'recommendation':'Keep normal baseline; no research candidate passed all admission conditions.',
    'researchCandidatesEnabled':False,'finalConfirmationShots':0,
    'primaryCampaigns':23,'primaryRounds':1468,'primaryShots':65720,
    'smokeRounds':11,'smokeShots':19,'actualNewShots':65739,
    'offlineReplayAddsShots':False,'originalInputHiddenTruthAudit':'passed for recorded campaign packets',
    'protectedFilesUnchanged':579,'historicalBytesPreserved':67475,
    'historyRecordAppended':34,'documents':documents,
    'limits':['Single-target scripted fixture, not normal-browser or live-team acceptance.',
              'Known class/corner substitute; no RGB detector training or official full entry verification.',
              'Some seeds repeat motion templates; intervals are conditional on tested template/phase/order variations.',
              'Full ShanghaiTech Feishu documentation unavailable through the retrieval tool.'],
    'sourceGitCommitAtStart':assembly.get('commit','8bee9d6cecad11c4201bb2bdbbd76f52f729fdc9'),
    'publishedToGitHubThisRound':False,
    'evidenceIndex':str(out/'evidence-index/evidence-summary.json'),
    'pairedStatistics':str(out/'全批次成对统计/summary.json'),
}
(out/'最终交付核验.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
text = '''whugamaster 自瞄研究：最终交付与复核入口
报告日期：2026-12-03；研究开始于2026-12-02夜。

结论：正常游戏继续使用当前自瞄基线。研究代码已经实现并实测，但没有候选通过全部准入，本轮没有替换正常EXE/worker，没有更改镜头控制、物理或原参赛源码。

先读：自瞄方案总评与验收报告_20261203.pdf（35页；同名TXT可复制）
第1—3节：结论、当前链路、输入与测试边界。
第8—18节：半径方案的独立筛选、正常几何/类别/压力及速度连续追查。
第20—37节：各候选的来源、原理、参数、适用场景、效果与回退。
后续章节：耗时、36路线覆盖、31组来源、未完成事项、逐发复核入口。

关键数据：五弱项每版3000发，818→1112（+9.8个百分点）；自身斜移每版600发，423→387（−6个百分点），违反保护要求。保持板位置和速度的新候选仍387/600。不能把平均提升当成全面升级。
总账：23批1468轮65720发，加11轮smoke19发，共65739发。探索/筛选/时钟检查分开；最终确认组0发。回放、重复索引和副本不另算发数。

对比表：全批次成对统计/comparison-table.csv
路线与状态：motion/本轮方案覆盖总表.csv（快照状态；最终结论以主报告为准）
逐轮：evidence-index/rounds.csv
逐发定位：evidence-index/shot-record-index.csv
原文件SHA与条数：evidence-index/shot-files-index.csv
完整证据说明：evidence-index/证据索引说明.txt
候选重放准备：motion/封存实验重放准备工具说明.txt
边界与问题：主报告第45节、audit/六种子实际变化范围.txt、audit/closed-loop-diagnosis/闭环诊断说明.txt

历史已追加 ../自瞄开发历史.txt 的记录34，并同步21页PDF。旧67475字节完全保留。579项保护文件均未变；35页主报告和21页历史PDF已逐页渲染检查。
各候选源码、EXE、DLL/配置、每次实际输入和评分记录均留在本目录与对应研究源中。未上传GitHub；本轮没有自动启用研究候选或完成官方环境验收。
最终机器可读核验：最终交付核验.json。
'''
(out/'最终交付与复核入口.txt').write_text(text,encoding='utf-8')
print(json.dumps({'actualNewShots':65739,'protectedFilesUnchanged':579,'reviewedPages':56,'historyRecord':34,'candidateEnabled':False}))
