"""Build a source-backed Chinese research report; history append is explicit.

Run with the bundled Python. PyMuPDF may be installed outside the repository at
LOCALAPPDATA/luojiafox/whugamaster/report-deps. No experiment is executed here.
"""
from __future__ import annotations

import argparse
from collections import defaultdict
from datetime import datetime, timezone, timedelta
import hashlib
import html
import gzip
import json
import os
from pathlib import Path
import random
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
LOCAL_DEPS = Path(os.environ.get("LOCALAPPDATA", "")) / "luojiafox/whugamaster/report-deps"
if LOCAL_DEPS.is_dir():
    sys.path.insert(0, str(LOCAL_DEPS))


def sha_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def read_json(path: Path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def dump_json(path: Path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def rel(path: Path, directory: Path) -> str:
    try:
        return path.resolve().relative_to(directory.resolve()).as_posix()
    except ValueError:
        return str(path)


def fmt(value, digits=2):
    return "--" if value is None else f"{value:.{digits}f}"


def paired_interval(values, repetitions=20000):
    if not values:
        return None
    rng = random.Random(20261202)
    n = len(values)
    samples = sorted(sum(values[rng.randrange(n)] for _ in range(n)) / n for _ in range(repetitions))
    return [samples[int(.025 * (repetitions - 1))], samples[int(.975 * (repetitions - 1))]]


def inventory(directory: Path):
    records = []
    excluded = {"数据文件索引.json", "报告生成清单.json", "PDF版面校验.json"}
    for path in sorted(directory.rglob("*")):
        if not path.is_file() or "pdf-preview" in path.parts or "fixture" in path.parts:
            continue
        if path.name in excluded or path.suffix not in {".json", ".jsonl", ".csv", ".gz", ".txt", ".pdf", ".log"}:
            continue
        row = {"file": rel(path, directory), "bytes": path.stat().st_size, "sha256": sha_file(path)}
        if path.suffix == ".jsonl" or path.name.endswith(".jsonl.gz"):
            opener = gzip.open if path.name.endswith(".gz") else open
            with opener(path, "rb") as stream:
                row["rows"] = sum(bool(line.strip()) for line in stream)
            row["kind"] = "scoring-truth" if "truth" in path.name else "actual-shot-records" if path.name in {"shots.jsonl", "shots.jsonl.gz"} else "frames-or-replay"
            row["compressedCopy"] = path.name.endswith(".gz")
        else:
            row["kind"] = "report-or-manifest"
        records.append(row)
    return records


def collect_reports(directory: Path):
    reports = []
    for path in sorted(directory.rglob("*.json")):
        if "fixture" in path.parts or "pdf-preview" in path.parts:
            continue
        try:
            value = read_json(path)
        except (OSError, ValueError):
            continue
        if isinstance(value, dict) and (value.get("schema") or isinstance(value.get("checks"), int)) and path.name not in {
            "报告生成清单.json", "PDF版面校验.json", "数据文件索引.json"
        }:
            reports.append((path, value))
    return reports


def collect_suites(directory: Path):
    suites = []
    for protocol_file in sorted(directory.glob("screen*/protocol.json")):
        base = protocol_file.parent
        protocol = read_json(protocol_file)
        runs_file = base / "runs.json"
        runs = read_json(runs_file) if runs_file.exists() else []
        expected = len(protocol.get("scenes", [])) * len(protocol.get("variants", [])) * protocol.get("runs", 0)
        grouped = defaultdict(lambda: defaultdict(list))
        issues = []
        reports = []
        for row in runs:
            p = base / row["report"]
            if not p.exists():
                issues.append("missing report: " + rel(p, directory))
                continue
            data = read_json(p)
            if data.get("hits") != row["hits"] or data.get("actualEmitted") != row["shots"]:
                issues.append("summary/report disagreement: " + rel(p, directory))
            if data.get("workerSha256") != protocol.get("workerHash"):
                issues.append("worker hash disagreement: " + rel(p, directory))
            grouped[row["scene"]][row["variant"]].append(row)
            reports.append(data)
        complete = len(runs) == expected and expected > 0 and not issues
        conditions = []
        for scene, variants in grouped.items():
            stats = {}
            for variant, rows in variants.items():
                count = sum(r["shots"] for r in rows)
                stats[variant] = {"hits": sum(r["hits"] for r in rows), "shots": count,
                    "runs": len(rows), "seedList": sorted(r["seed"] for r in rows)}
                stats[variant]["rate"] = stats[variant]["hits"] / count if count else None
            diffs = []
            for variant in variants:
                if variant == "baseline" or "baseline" not in variants:
                    continue
                before = {r["seed"]: r for r in variants["baseline"]}
                for r in variants[variant]:
                    if r["seed"] in before:
                        diffs.append(r["hits"] / r["shots"] - before[r["seed"]]["hits"] / before[r["seed"]]["shots"])
            conditions.append({"scene": scene, "variants": stats, "pairedRuns": len(diffs),
                "difference": sum(diffs) / len(diffs) if diffs else None,
                "exploratory95": paired_interval(diffs)})
        suites.append({"name": base.name, "protocol": protocol, "complete": complete,
            "expectedRuns": expected, "savedRuns": len(runs), "issues": issues,
            "conditions": conditions, "reports": reports,
            "comparison": read_json(base / "comparison.json") if (base / "comparison.json").exists() else None,
            "additionalActualEmissions": sum(r["shots"] for r in runs)})
    return suites


def summarize(directory: Path, selected_suites):
    manifest = read_json(directory / "baseline-manifest.json")
    sources = read_json(directory / "来源索引.json")
    reports = collect_reports(directory)
    suites = collect_suites(directory)
    if selected_suites:
        missing = set(selected_suites) - {s["name"] for s in suites}
        if missing:
            raise ValueError("Unknown selected suite: " + ", ".join(sorted(missing)))
    chosen = [s for s in suites if s["name"] in selected_suites] if selected_suites else [s for s in suites if s["complete"]]
    if not selected_suites and chosen:
        # Default is the newest complete suite for each candidate/clock protocol,
        # rather than silently merging interrupted and revised versions.
        latest = {}
        for s in chosen:
            p = s["protocol"]
            key = (tuple(p.get("variants", [])), p.get("clock"), tuple(str(x) for x in p.get("scenes", [])))
            latest[key] = s
        chosen = list(latest.values())
    protected_names = {"whugamaster.exe", "autoaim_bridge/bin/whuga-autoaim-game.exe", "web/aim-control.js", "src/Game.cs", "src/GameSimulation.cs", "src/GameShotTelemetry.cs", "simulation-profile.json"}
    protected = []
    for artifact in manifest["artifacts"]:
        if artifact["path"] not in protected_names:
            continue
        p = ROOT / artifact["path"]
        current = sha_file(p) if p.exists() else None
        protected.append({"file": artifact["path"], "baselineSha256": artifact["current"]["sha256"],
            "currentSha256": current, "unchanged": current == artifact["current"]["sha256"]})
    benchmark_reports = [(p, r) for p, r in reports if r.get("schema") == "whuga-causal-benchmark-v1"]
    check_reports = [(p, r) for p, r in reports if isinstance(r.get("checks"), int)]
    return {"manifest": manifest, "sources": sources, "reports": reports, "suites": suites,
        "chosen": chosen, "protected": protected, "benchmarkReports": benchmark_reports,
        "checkReports": check_reports}


SCENE_NAMES = {
    "target-reversal-5m": "5米目标全速往返", "target-reversal-8m": "8米目标全速往返",
    "self-lateral-5m": "自身横移、静止目标", "self-fore-aft-5m": "自身前后、静止目标",
}


def make_sections(data, directory: Path):
    sections = []
    manifest = data["manifest"]
    sources = data["sources"]
    protected_ok = all(r["unchanged"] for r in data["protected"])
    sections.append(("本轮结论", [
        "本轮已开始实施研究方案：先补可观测信息边界和真实时间成本，再评首批候选。测试通过数、逐发结果均从本目录已有报告读取；没有用开源作者成绩代替本机实验。",
        "当前正常EXE、正式worker、镜头控制及物理保护文件核对：" + ("全部保持基线字节一致。" if protected_ok else "存在差异，逐项见基线核对表；不得宣称全部保持原样。"),
        "本轮完成第一阶段底座和首批三类候选研究：E1飞行时间迭代、C2/SQPnP、固定观测噪声权重对照。尚未完成35项路线全部验证。筛选数据不作为候选晋级或正式发布依据；里程碑02继续暂缓收口。",
    ], None))
    sections.append(("基线冻结与研究范围", [
        f"基线提交：{manifest['baselineCommit']}。来源索引登记{sources['sourceCount']}组资料；研究协议登记35项候选。正常程序与worker的字节备份在baseline-runtime，配置、依赖和源码哈希见baseline-manifest.json。",
        f"上游快照{manifest['vendor']['sourceCommit']}，共{manifest['vendor']['declaredFileCount']}份；冻结时副本匹配来源清单：{manifest['vendor']['allVendorFilesMatchManifest']}；冻结时原目录匹配副本：{manifest['vendor']['allOriginalCurrentFilesMatchVendor']}。这是冻结时核对，不等同原完整入口同构。",
        "本轮仅允许装甲图像/四角、采图时刻、已有姿态、公开配置及可推导量。自己或敌方真实位置、真实平移速度、未来脚本、真实面ID、评分结果不得进入算法。游戏几何和真实状态只能用于传感生成及独立评分。",
    ], [["保护对象", "当前与基线"]] + [[r["file"], "一致" if r["unchanged"] else "有差异"] for r in data["protected"]]))

    check_rows = [["报告", "检查数", "状态"]]
    for path, report in data["checkReports"]:
        check_rows.append([rel(path, directory), str(report["checks"]), "通过" if report.get("passed") is True else "未通过/未声明"])
    sections.append(("输入合同与计算验证", [
        "下表数字是接口或数学断言数，不是独立对局，也不是新增发弹。报告不存在时不补写通过数。",
        "合同包括隐藏字段拒绝、评分真值投毒、不可区分相对运动、帧号与时间、会话重置、匿名板序等。通过仅覆盖保存夹具，不能证明操作系统级隔离或所有场景绝无泄露。",
        "研究输入仍是理想可见角点，并假设正确类别和已知几何。真实RGB、实际检测置信度与公开几何假设选择仍需后续验收。",
    ], check_rows))

    causal_reports = [(p, r) for p, r in data["reports"] if r.get("schema") == "whuga-causal-contract-v1"]
    causal = causal_reports[-1] if causal_reports else None
    causal_rows = [["条件", "命中/发弹", "年龄P95(ms)", "覆盖待处理帧", "墙钟/逻辑(s)"]]
    if causal:
        for case in causal[1].get("cases", []):
            causal_rows.append([case["name"], f"{case['hits']}/{case['shots']}", fmt(case.get("timing", {}).get("captureToApplyMs", {}).get("p95")), str(case.get("clock", {}).get("replaced", "--")), f"{fmt(case.get('wallElapsedSeconds'))}/{fmt(case.get('simulatedSeconds'))}"])
    sections.append(("计算耗时现在会影响结果可用时刻", [
        "旧基准等待worker算完再推进Game，因此实际服务耗时没有完整形成运动损失。新增事件时间模式把结果安排在处理及传输完成之后；真实墙钟模式让Game继续运行。计算期间使用已有指令，待处理队列有界，旧待处理帧可被最新帧覆盖。",
        "下面是已保存的延迟负对照，不是算法收益实验。额外延迟应提高年龄或减少有效更新，不能由暂停目标抵消。物理60Hz使时间量化到约16.67毫秒；小于一个tick的差异不能宣称已被该闭环分辨。",
        "fixed-zero属于统一成本数学对照，不代表零耗时部署；measured记录实际RPC服务时间。墙钟压力样本若出现宿主调度落后，原值保留，不能写成完美60Hz实时性。",
        "表格采用最近一份已保存合同：" + (rel(causal[0], directory) if causal else "尚无") + "。此前合同重复验证单独保留，不拼接为候选收益。",
    ], causal_rows if causal else None))

    e1 = next(((p, r) for p, r in data["reports"] if r.get("schema") == "whuga-intercept-research-check-v1"), None)
    e1_rows = [["径向/横向输入", "帧数", "收敛帧", "旧末帧残差(ms)", "迭代末帧残差(ms)"]]
    if e1:
        for case in e1[1].get("cases", []):
            e1_rows.append([f"{case['radial']}/{case['lateral']}", str(case["frames"]), str(case["converged"]), fmt(case.get("finalBaselineResidualSeconds", 0) * 1000, 4), fmt(case.get("finalCandidateResidualSeconds", 0) * 1000, 4)])
    sections.append(("首批候选与证明范围", [
        "E1飞行时间迭代：在估计状态上固定候选板，更新预测位置与弹道飞行时间，最多5次，时间变化小于0.1毫秒停止。没有使用目标未来真实位置。按采样点选板的原逻辑仍保留，固定板仅限一次拦截求解内部。",
        "研究worker默认模式与正式基线做同输入比较，迭代通过显式选项启用。下表仅证明已保存的合成观测序列中时间自洽改善；自洽不是命中率，不能据此发布。",
        "C2/SQPnP及其他候选只有在本目录存在对应验证报告时才列入检查表；没有报告的候选保持待验证。UV、多模型、多板和连续轨迹仍按研究协议逐项进入，不混入E1归因。",
    ], e1_rows if e1 else None))

    geometry_reports = [(p, r) for p, r in data["reports"] if r.get("schema") == "whuga-geometry-research-v1"]
    geometry = next(((p, r) for p, r in geometry_reports if "exclusive" in p.parent.name), geometry_reports[-1] if geometry_reports else None)
    if geometry:
        geometry_rows = [["工况/像素噪声", "解算", "原始板心RMS(mm)", "PnP P95(ms)", "yaw P95(ms)"]]
        for case in geometry[1].get("cases", []):
            for key, label in [("baseline", "IPPE"), ("candidate", "SQPnP")]:
                stat = case[key]
                rms = stat.get("rawPanelErrorMetres", {}).get("rms")
                geometry_rows.append([f"{case['scene']}/{case['noisePixels']}", label,
                    fmt(None if rms is None else rms * 1000, 3),
                    fmt(stat.get("costsMs", {}).get("pnp", {}).get("p95"), 4),
                    fmt(stat.get("costsMs", {}).get("yaw", {}).get("p95"), 4)])
        sections.append(("C2几何同输入筛选", [
            f"基线默认一致性覆盖{geometry[1].get('baselineParityFrames', '--')}帧；下表来自{len(geometry[1].get('cases', []))}个已保存工况。只有同一组有噪角点回放，没有发弹，不能算命中实验。",
            "原始板心误差来自新增记录的Solver PnP输出，位于yaw精修之前；跟踪后的板误差另存原报告，可能包含关联影响。所有误差只供离线评分，不反馈算法。",
            "表格来源：" + rel(geometry[0], directory) + "。耗时按该报告所保存的资源条件解释，不能拿其他批次或不同资源条件混算。现有yaw精修在理想角点可能快速返回，在有噪角点会触发搜索，因此分别看PnP与yaw成本。",
            "该批计时说明：" + str(geometry[1].get("timingEvidence", "未声明，不能据此宣布速度优势。")),
        ], geometry_rows))

    measurement = next(((p, r) for p, r in data["reports"] if r.get("schema") == "whuga-fixed-measurement-research-check-v1"), None)
    if measurement:
        report = measurement[1]
        rows = [["配置", "位置标准差(m)", "朝向标准差(度)"]]
        for mode in ["baseline", "candidate"]:
            stat = report.get(mode, {})
            rows.append([mode, str(stat.get("positionSigmaMetres", "--")), str(stat.get("yawSigmaDegrees", "--"))])
        sections.append(("固定观测噪声权重对照", [
            "这项实验只改变测量噪声参数：在0.5像素噪声的理想角点压力条件下，比较原有固定噪声与较保守的固定噪声。它没有估计每个角点的协方差，也不是UV滤波。",
            f"同输入报告保存{report.get('checks', '--')}项检查、{len(report.get('cases', []))}组序列；模块检查只证明开关及状态计算发生了相应变化，不证明命中收益。",
            "闭环对照另见screen-measurement-measured独立表。即使该小样本探索区间为正，也需要达到预登记幅度、保护场景与独立保留集后才能晋级；当前没有完成这些要求。",
        ], rows))

    for suite in data["chosen"]:
        p = suite["protocol"]
        rows = [["场景", "配置", "轮数", "命中/发弹", "命中率"]]
        for condition in suite["conditions"]:
            for variant, stat in condition["variants"].items():
                rows.append([SCENE_NAMES.get(condition["scene"], condition["scene"]), variant, str(stat["runs"]), f"{stat['hits']}/{stat['shots']}", fmt(stat["rate"] * 100) + "%"])
        comparison = suite.get("comparison")
        comparison_text = "尚无独立comparison.json，不提前补写综合提升区间。"
        if comparison and comparison.get("meanDifference") is not None:
            interval = comparison.get("bootstrap95", [None, None])
            comparison_text = (f"等权场景平均差{fmt(comparison['meanDifference'] * 100, 3)}个百分点，"
                f"探索性95%区间[{fmt(None if interval[0] is None else interval[0] * 100, 3)}, "
                f"{fmt(None if interval[1] is None else interval[1] * 100, 3)}]个百分点；"
                f"promotion={comparison.get('promotion')}。这不是最终保留测试结论。")
        sections.append(("候选闭环筛选：" + suite["name"], [
            f"保存{suite['savedRuns']}/{suite['expectedRuns']}轮，协议完整性：{'完整' if suite['complete'] else '尚未完整/有问题'}；各轮实际发弹合计{suite['additionalActualEmissions']}。这些是本批新运行，不与旧89740条归档合并。",
            f"条件：clock={p.get('clock')}，角点噪声={p.get('noise')}像素，额外传输={p.get('transport')}毫秒，每轮{p.get('shots')}次机会，基准2发/秒，单组运行、交错配置顺序。噪声和延迟是压力设定，不是正式接口的实测分布。",
            "本批使用理想角点及已知几何/类别，未运行RGB检测。闭环镜头变化会改变观测，因此配对的是外部路线、种子和噪声规则。最终晋级需独立保留测试与真实耗时、完整入口验证。",
            comparison_text,
            "按整轮计算的探索区间、种子、worker哈希与每轮数据见报告生成清单和原runs.json。中断批、修订前批另行保留，不与本表拼接成一次提升。",
        ], rows))

    suite_rows = [["批次", "保存/预期轮", "已存发弹", "状态"]] + [[s["name"], f"{s['savedRuns']}/{s['expectedRuns']}", str(s["additionalActualEmissions"]), "完整筛选" if s["complete"] else "中断/未完整"] for s in data["suites"]]
    sections.append(("原始记录、版本和未完成批次", [
        "每个闭环run保留report.json、frames.jsonl、shots.jsonl、scorer-truth.jsonl；帧文件包含实际合法输入、输出及时间事件，评分真值放单独文件。报告保留sourceHashes、workerSha256、workerArgs、输入哈希和夹具哈希。",
        "数据文件索引.json逐文件记录字节数、SHA256和JSONL非空行数。行数仅为文件记录数，不把副本、参考复算、截图或模块断言计成新发弹。中断/修订前运行的数据也保留，不作为最终对照拼接。",
        "索引是日志分离证据，不是操作系统安全隔离证明。后续完整RGB入口仍需剥离真实类别、尺寸与隐藏板序。",
        "表中的发弹数仅来自各批runs.json已保存的完整轮。中止轮的残留记录另见逐文件索引，不补进主对照，也不能因为没有完整report就当作从未运行。",
        "如果已生成compressed-data-index.json，gzip是原JSONL的归档副本，不增加样本。原文件本机保留；恢复入口为node tests/RestoreAimResearchData.cjs，压缩与解压哈希仍按索引核对。",
    ], suite_rows))
    sections.append(("旧结果口径继续保留", [
        "下午5米往返每版1000发，309到408、增加9.9个百分点，属于机动关联门与镜头子步时刻修正的联合收益；当时输入与物理条件保留。独立各400发的142到169到205提供方向证据，不能分摊上述99发增量。",
        "后续同算法、只换弹丸规则，每规则10000发的5592到6819、增加12.27个百分点，属于物理规则收益。前后移动970到800的回退与未改善工况保留。",
        "旧88540条加去重补档1200条为89740条已有归档；24700条参考百分率复算没有新增发弹。此次新时序和新噪声的基线不能与旧数字拼成连续算法提升。",
    ], None))
    sections.append(("下一步与验收边界", [
        "优先完成当前候选的独立确认，再按同一观测与时间合同比较解算、观测权重、关联和运动模型。模型更复杂并非通过理由；保留零收益、回退、超时和失败记录。",
        "UV、SQPnP、鲁棒更新、CV/CA/Singer/IMM、多板、选板和轨迹各自消融；只有单项有证据后才组合。最终仍使用预登记门槛和未参与调参的整轮路线。",
        "尚未验收：实际RGB识别、正常EXE原生F11和真实C键、跨电脑对局、长时间体验、Ubuntu原入口完整回放及官方UA接口。原参赛目录保持原样，迁回以候选补丁与独立记录交付。",
        "所有岗位继续玩家发弹；命中参考显示不参与本轮发弹和转头，不把它当校准概率或候选成绩。当前里程碑02暂缓收口，候选不自动替换正常游戏。",
    ], None))
    return sections


def plain_report(sections):
    lines = ["whugamaster 自瞄研究实施与验收报告", "日期：2026年12月2日（Asia/Shanghai）", "状态：研究实施与筛选；未宣布正式候选晋级。", ""]
    for number, (title, paragraphs, table) in enumerate(sections, 1):
        lines += [f"{number}. {title}", ""]
        for paragraph in paragraphs:
            lines += [paragraph, ""]
        if table:
            lines += [" | ".join(row) for row in table] + [""]
    return "\n".join(lines) + "\n"


def fonts():
    from reportlab.pdfbase import pdfmetrics
    from reportlab.pdfbase.ttfonts import TTFont
    candidates = [Path("C:/Windows/Fonts/simsun.ttc"), Path("C:/Windows/Fonts/msyh.ttc")]
    regular = next((p for p in candidates if p.exists()), None)
    if regular is None:
        raise RuntimeError("No configured Chinese TrueType font available")
    pdfmetrics.registerFont(TTFont("AimCJK", str(regular), subfontIndex=0))
    bold = Path("C:/Windows/Fonts/simhei.ttf")
    pdfmetrics.registerFont(TTFont("AimCJKHead", str(bold if bold.exists() else regular), subfontIndex=0))


def build_pdf(path: Path, title: str, sections=None, text=None):
    from reportlab.lib import colors
    from reportlab.lib.enums import TA_LEFT
    from reportlab.lib.pagesizes import A4
    from reportlab.lib.styles import ParagraphStyle
    from reportlab.platypus import SimpleDocTemplate, Paragraph, Spacer, Table, TableStyle
    fonts()
    body = ParagraphStyle("Body", fontName="AimCJK", fontSize=9.5, leading=15, wordWrap="CJK", spaceAfter=7, alignment=TA_LEFT, splitLongWords=True)
    small = ParagraphStyle("Small", parent=body, fontSize=8.1, leading=12)
    heading = ParagraphStyle("Heading", parent=body, fontName="AimCJKHead", fontSize=12, leading=18, spaceBefore=12, spaceAfter=7, keepWithNext=True)
    title_style = ParagraphStyle("Title", parent=heading, fontSize=18, leading=27, spaceAfter=14)
    doc = SimpleDocTemplate(str(path), pagesize=A4, leftMargin=43, rightMargin=43, topMargin=42, bottomMargin=40, title=title, author="珞珈狐自瞄开发记录")
    story = [Paragraph(html.escape(title), title_style)]
    if sections:
        story += [Paragraph("2026年12月2日 | 本地研究实施与筛选记录", small), Spacer(1, 8)]
        for number, (section_title, paragraphs, table) in enumerate(sections, 1):
            story.append(Paragraph(html.escape(f"{number}. {section_title}"), heading))
            story.extend(Paragraph(html.escape(p), body) for p in paragraphs)
            if table and len(table) > 1:
                count = len(table[0])
                if count == 2:
                    widths = [doc.width * .68, doc.width * .32]
                else:
                    widths = [doc.width / count] * count
                    if count == 5:
                        widths = [doc.width * .27, doc.width * .17, doc.width * .14, doc.width * .21, doc.width * .21]
                cells = [[Paragraph(html.escape(str(cell)), small) for cell in row] for row in table]
                grid = Table(cells, colWidths=widths, repeatRows=1, hAlign="LEFT")
                grid.setStyle(TableStyle([("BACKGROUND", (0, 0), (-1, 0), colors.HexColor("#e7edf4")), ("VALIGN", (0, 0), (-1, -1), "TOP"), ("GRID", (0, 0), (-1, -1), .3, colors.HexColor("#bdc9d6")), ("LEFTPADDING", (0, 0), (-1, -1), 5), ("RIGHTPADDING", (0, 0), (-1, -1), 5), ("TOPPADDING", (0, 0), (-1, -1), 5), ("BOTTOMPADDING", (0, 0), (-1, -1), 5)]))
                story.extend([grid, Spacer(1, 7)])
    elif text:
        for line in text.splitlines():
            if not line.strip():
                story.append(Spacer(1, 5))
            else:
                style = heading if re.match(r"^(记录\s*\d+|复查材料|自瞄开发历史)", line) else body
                story.append(Paragraph(html.escape(line), style))
    def footer(canvas, _):
        canvas.setFont("AimCJK", 8)
        canvas.setFillColor(colors.HexColor("#687785"))
        canvas.drawString(43, 23, "珞珈狐 | 保留原始数据与未完成事项")
        canvas.drawRightString(A4[0] - 43, 23, str(canvas.getPageNumber()))
    doc.build(story, onFirstPage=footer, onLaterPages=footer)


def render_pdf(path: Path, output: Path):
    import fitz
    from PIL import Image, ImageDraw
    output.mkdir(parents=True, exist_ok=True)
    document = fitz.open(path)
    pages = []
    text_chars = 0
    violations = []
    for i, page in enumerate(document):
        text_chars += len(page.get_text())
        for block in page.get_text("blocks"):
            if not str(block[4]).strip():
                continue
            if block[0] < 20 or block[1] < 15 or block[2] > page.rect.width - 20 or block[3] > page.rect.height - 12:
                violations.append({"page": i + 1, "box": list(block[:4])})
        target = output / f"page-{i + 1:03}.png"
        page.get_pixmap(matrix=fitz.Matrix(1.2, 1.2), alpha=False).save(target)
        pages.append(target)
    contacts = []
    for start in range(0, len(pages), 9):
        canvas = Image.new("RGB", (1080, 1590), "#c9ced3")
        draw = ImageDraw.Draw(canvas)
        for j, page_file in enumerate(pages[start:start + 9]):
            with Image.open(page_file) as im:
                im.thumbnail((348, 493))
                x, y = (j % 3) * 360 + 6, (j // 3) * 530 + 24
                canvas.paste(im, (x, y))
                draw.text((x, y - 19), f"Page {start + j + 1}", fill="black")
        target = output / f"contact-{start // 9 + 1:02}.png"
        canvas.save(target)
        contacts.append(str(target))
    document.close()
    if violations:
        raise RuntimeError("PDF text outside content bounds: " + str(violations[:5]))
    return {"pdf": str(path), "pages": len(pages), "extractedTextChars": text_chars,
        "allPagesRendered": True, "boundsChecked": True, "violations": violations,
        "contactSheets": contacts, "manualVisualReview": "pending"}


def history_entry(data):
    checks = "；".join(f"{p.name} {r['checks']}项{'通过' if r.get('passed') else '未通过'}" for p, r in data["checkReports"])
    suite_text = []
    for suite in data["chosen"]:
        details = []
        for condition in suite["conditions"]:
            counts = "、".join(f"{v} {s['hits']}/{s['shots']}" for v, s in condition["variants"].items())
            details.append(f"{SCENE_NAMES.get(condition['scene'], condition['scene'])}：{counts}")
        suite_text.append(f"{suite['name']}（保存{suite['savedRuns']}/{suite['expectedRuns']}轮）：" + "；".join(details))
    return "\r\n".join([
        "记录 32 开始全链路研究并建立真实时间成本对照", "日期：2026年12月2日。",
        "触发：用户批准实施全链路提升方案，要求所有收益可以回到原参赛输入边界，计算耗时必须真实影响结果；UV仅为候选之一。",
        "实际改动：冻结3cf9506正常版本；新增研究时间调度、合法输入合同与独立评分日志，保存35项研究路线和31组来源。首批为E1有界飞行时间迭代、C2/SQPnP、固定测量噪声参数对照，通过独立研究构建和选项启用；参数对照不冒称UV或像素协方差传播。正常EXE、正式worker与控制物理的逐项核对见基线清单，不凭文件名判断。",
        "检查结果：" + (checks or "没有找到带检查数的已保存报告，不能提前写通过。"),
        "筛选结果：" + ("；".join(suite_text) if suite_text else "尚无完整筛选批次。"),
        "条件与边界：固定延迟筛选采用理想可见四角、已知类别及几何；0.5像素噪声与20毫秒额外传输属于压力设定，不是正式接口实测分布。真实弹丸仍按22米/秒相对枪口及已批准继承规则统计；未根据命中参考筛弹。模块断言不是发数，旧批与修订前试验另列。",
        "经验：旧基准等算法完成才推进目标，不能据此证明更快算法的实时收益；新事件/墙钟时间层保留处理期间运动、队列替换和结果年龄。飞行时间自洽更好不必然提高闭环命中，候选必须同时检查回退。",
        "旧结论：309到408为旧条件下关联门与镜头时刻联合收益；142到169到205为独立400发组，不能拆分99发增量；5592到6819为物理规则收益。旧89740条与24700条参考复算口径保持。",
        "未完成：真实RGB、全部候选、原生F11/真实C键、跨电脑及长时体验、Ubuntu原入口完整回放和官方UA联调仍未验收。游戏专用适配不能冒充原算法收益；原参赛目录本轮不修改。里程碑02暂缓收口，候选不自动替换正常游戏。",
        "证据：开发记录/自瞄研究_20261202/实施与验收报告.txt及PDF、问题与复核交接.txt、数据文件索引.json、baseline-manifest.json、各批protocol/runs/report及逐帧逐发JSONL。中途堵塞、修复、重测与未决项详见交接，不省略失败经历。研究标记：research-stage-20261202-v1。", "", ""
    ]).rstrip("\r\n") + "\r\n"


def handoff_text(data, directory: Path):
    snapshot_file = directory / "harness-source-index.json"
    snapshots = read_json(snapshot_file) if snapshot_file.exists() else {}
    checks = snapshots.get("checks", [])
    matched = sum(c.get("matched") is True for c in checks)
    all_verified = bool(checks) and matched == len(checks)
    causal = [(p, r) for p, r in data["reports"] if r.get("schema") == "whuga-causal-contract-v1"]
    wall_samples = []
    for p, report in causal:
        for case in report.get("cases", []):
            if "wall" in case.get("name", ""):
                wall_samples.append(f"{rel(p, directory)} / {case['name']}：结果年龄P99={fmt(case.get('timing', {}).get('captureToApplyMs', {}).get('p99'))}ms，物理墙钟落后P99={fmt(case.get('timing', {}).get('physicsWallLagMs', {}).get('p99'))}ms")
    try:
        head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True, encoding="utf-8").strip()
        status = subprocess.check_output(["git", "status", "--short"], cwd=ROOT, text=True, encoding="utf-8").strip()
    except (OSError, subprocess.CalledProcessError):
        head, status = "未取得", "未取得"
    items = [
        ("初次smoke会话格式不合法", [
            "事实：初次时间基准smoke使用了不符合worker合同的会话字符串，worker拒绝；先修为runId的SHA256截取32个十六进制字符，最终新宿主又改为randomBytes(16)生成随机32hex，避免标识编码种子或场景。这是测试夹具修订，不记为算法失败或性能结论。旧批的哈希会话对应旧源码SHA快照，不能回改成最终随机会话。",
            "证据：tests/CausalHitBenchmark.cjs中的session构造；smoke-static/report.json及其frames.jsonl。最初控制台失败未另存为独立原始日志，此项经过来自当轮执行记录，不能伪造一份补写的原始日志。",
            "修复：测试宿主生成合法随机会话；不放宽正式worker会话白名单。旧数据保持原值并按来源快照追溯，不把新宿主追溯套到旧实验。",
            "复测：合法输入合同、smoke及后续完整筛选能继续运行，具体检查数见实施报告。",
            "未决：32hex用于标识与合同，不代表认证或安全隔离；其他会话生命周期仍需靠负对照覆盖。",
        ]),
        ("首批固定延迟试跑因畸形噪声角点中止", [
            "事实：独立加入0.5像素角点噪声后，个别四点会形成worker拒绝的几何；早期RPC把worker返回error抛成整个基准异常，screen-intercept-fixed在4个完整run后及一个中止run停止。",
            "证据：原screen-intercept-fixed目录及runs.json保留；未完整轮的已有帧记录单列，不补成完整100发。修订后主批为screen-intercept-fixed-v2。",
            "修复：tests/aim-research-runtime.cjs支持显式allowError，基准调用允许接收worker错误；错误写入frames/errors/workerErrors，清理后的跟踪行为继续执行，按固定计划发弹并保留失误。没有为测试去修算法，也没有删掉坏帧重新抽样。",
            "复测：v2完整性以protocol、runs、report及comparison核对。筛选主表只用完整修订批，中止开发试跑不拼入提升。",
            "未决：这只是保存失败并继续评分的能力，不证明噪声分布真实，也不证明检测器会输出同样的畸形角点。合同拒绝和可改善的检测鲁棒性应分开研究。",
        ]),
        ("历史运行源码的快照需要按哈希追溯", [
            f"事实：开发中时间基准、RPC处理和候选选项先后修订，旧报告不能贴上当前源码冒充原运行版本。harness-source-index当前登记{len(snapshots.get('snapshots', []))}份源码快照，对{len(checks)}份运行报告做来源匹配，其中{matched}份全部匹配；全覆盖状态={all_verified}。",
            "证据：harness-source-index.json、harness-source-revisions/<sha256>/、每个report.sourceHashes。",
            "处理：只把与原报告保存SHA256逐字匹配的文本作为该历史修订快照；重建文本未匹配时必须列missing，不得靠相似代码或日期猜测。复核时应重新计算快照字节SHA，而不是只相信索引字符串。",
            "复测：当前匹配结果由索引动态汇总；后续新增运行还需刷新该索引，旧109报告之类阶段数不硬写成永恒总数。",
            "未决：来源哈希匹配证明保存字节一致，不自动证明依赖库、操作系统调度、编译参数全部可重现。二进制、CLI和构建缓存仍需同时核对。",
        ]),
        ("研究候选标识曾沿用旧build文字", [
            "事实：早期独立研究worker曾保留v6 build文字，后续增加按研究选项区分的输出标识。--version仍可能显示通用kBuild，不能只凭这个字符串判断实际算法。",
            "证据：autoaim_bridge/worker.cpp的kBuild、按选项返回研究标识的函数、每个report.workerSha256/workerArgs、E1/C2同输入验证及候选构建记录。",
            "处理：用worker二进制SHA256、CLI选项、研究宏和来源快照共同确定版本；修订前后的字节各自追溯，不把同名EXE当作同版本。",
            "复测：默认/显式baseline与正式输出逐项比较；所有研究宏关闭的独立验证另存全部研究宏关闭验证.json。",
            "未决：build文字不是唯一身份。未来发布前还需让启动界面、二进制和配置清单一致。",
        ]),
        ("真实墙钟启动和宿主调度并不完美", [
            "事实：首次真实墙钟压力运行出现启动阶段约400毫秒量级落后，某些P99结果年龄超过400毫秒。真实数据保留，不能丢弃后声称完美实时。",
            "证据：" + ("；".join(wall_samples) if wall_samples else "没有找到墙钟合同样本，必须回到原始frames/report核对，不能补写数字。"),
            "处理：把首次设置、宿主调度落后、worker服务耗时和传输延迟分开记录；物理需要追上墙钟，结果不得追溯生效。启动开销是否预热需预先登记，不可看成绩后挑删。",
            "复测：causal-contract-v2重复延迟验证保留为新运行；与v1分列。墙钟和事件时间都需要检查实际可用时刻。",
            "未决：一轮十秒墙钟样本不能证明长期稳定；Windows调度、渲染负载和正式HTTP链仍可能改变年龄尾部。",
        ]),
        ("60Hz物理使时间量化为16.67毫秒", [
            "事实：新事件时间模式真实测服务时间，但结果应用仍落在60Hz物理tick上；亚tick算法差异可能落入同一应用tick。",
            "证据：aim-research-clock.cjs、clock-checks.json、report.publicSimulationProfile/timing。",
            "处理：同时报告模块耗时和闭环结果年龄，不把少0.2毫秒直接等价为提高命中；候选真实耗时要有自然后果，不能手工给快算法额外补偿。",
            "复测：额外100毫秒负对照必须推迟输出并造成队列/年龄变化。",
            "未决：正式仿真接口若有不同时间步或调用频率，必须重建该入口基线，当前tick结论不能照搬。",
        ]),
        ("理想类别和几何假设仍在", [
            "事实：当前后端研究不是RGB识别。传感生成器给出正确类别和实际面几何，这一假设在observationTier明确声明；真实位置/速度没有通过白名单传入，但这些理想条件也会让问题变容易。",
            "证据：tests/aim-research-runtime.cjs投影与生成函数、report.observationTier/limitations、contract/contract-report.json。",
            "处理：理想输入档只比较后端，板列表匿名化/随机排序；后续迁回要求档必须实际检测类别及几何假设，用公开名义尺寸，禁止引擎直接挑正确面宽。",
            "复测：评分真值投毒、隐藏字段拒绝和板序夹具通过的范围见合同；它们不证明所有潜在通道都已隔离。",
            "未决：没有RGB、GPU遮挡/模糊检测、真实误分类和检测耗时；不能把后端结果写成完整视觉链通过。",
        ]),
        ("游戏适配与原参赛完整入口仍有差别", [
            "事实：上游32份字节一致并不意味着编译出的数学模型完全一致；游戏构建会生成笛卡尔观测、几何、倾角和噪声适配，原入口还有YOLO双缓冲与帧姿态绑定问题。",
            "证据：autoaim_bridge/game_tracking.cmake、CMakeLists.txt、vendor/source-manifest.json、原standard_mpc.cpp与yolov5.cu。",
            "处理：候选保持原参赛输入边界；原目录暂不改，迁回用独立补丁，原观测模型与游戏适配分别建立基线。",
            "复测：当前只有游戏合同、同输入核心和候选闭环；未完成等级不勾通过。",
            "未决：Linux完整原入口、官方接口、同帧图像/姿态真实回放尚未验收，不能承诺迁回后必然保留同样幅度。",
        ]),
        ("候选复杂度和命中收益没有预先成立", [
            "事实：E1可改善飞行时间自洽；这与最终命中是不同指标。C2的部分几何误差或模块成本也不能代替闭环收益。固定R测量权重实验只是参数对照，不是完整像素协方差传播，更不是UV。",
            "证据：E1_intercept/同输入验证.json、geometry*/solver-report.json、各screen*/comparison.json及measurement目录。",
            "处理：每套实验独立表，不把不同噪声/时延/版本平均拼成进步；未证实和回退保留，不自动替换正常版。",
            "复测：以实施报告实际动态表、完整轮区间和promotion字段为准；只引用5米往返改善、忽略8米/自身移动回退属于不完整汇报。",
            "未决：尚未做最终独立保留集；UV、多板、IMM和轨迹重构等大部分路线未实现，不能写成方案整体完成。",
        ]),
        ("归档、源码状态与里程碑", [
            f"事实：报告生成时HEAD={head}。本生成器没有提交、推送或发布源码；本轮新增研究文件仍应按当前git status复查。",
            "证据：baseline-manifest.json、报告生成清单.json、compressed-data-index.json和下方状态快照。",
            "处理：原JSONL本机保留，gzip只是归档副本；恢复入口node tests/RestoreAimResearchData.cjs，解压前后哈希核对。原历史只追加记录32，不改写旧结论。",
            "复测：保护文件哈希、归档源哈希与完整发数由复核者重新检查。",
            "未决：当前里程碑02暂缓收口，未做RGB、原生F11/C、跨电脑/长时、Linux完整入口或UV；没有候选正式晋级。",
        ]),
        ("构建保护初跑遇到开发环境缺失", [
            "事实：首次从普通PowerShell运行构建保护检查时，没有Visual Studio开发环境，出现编译器环境缺失。缺编译器不是预期宏保护生效，不能算作保护测试通过。",
            "证据：build-guards/initial-environment-failure.txt保留第一次失败转录；build-guards/result.json记录修正环境后四种预期拒绝。",
            "处理：转入已配置Visual Studio工具链的环境，分别核对intercept-production、geometry-production、measurement-production和combined-experiments；需要错误来自预期保护，不能仅凭非零退出码。",
            "复测：结果表按实际checks=4与passed读取，不把初次环境错误混成第五个通过条件。",
            "未决：跨平台构建环境仍需独立准备；本机宏保护通过不等于Linux原入口编译通过。",
        ]),
    ]
    lines = ["问题与复核交接", "日期：2026年12月2日（Asia/Shanghai）", "目的：保留本轮堵塞、修订、复测和不确定性，供另一个模型或工程师独立复核。", ""]
    for i, (title, paragraphs) in enumerate(items, 1):
        lines += [f"{i}. {title}", ""]
        lines += [p + "\n" for p in paragraphs]
    lines += ["复核入口：按以下五个方面独立重算", "",
        "一、保护文件：重新计算正常EXE、正式worker、镜头控制、物理及配置SHA256，对照baseline-manifest；检查原目录及vendor，不能只看Git分支名。",
        "二、信息合同：查输入白名单、投毒夹具、当前实际角点包和评分日志，确认没有引擎自己/敌方状态；同时指出理想类别与几何假设尚未消除。",
        "三、时钟：逐帧检查capture/start/complete/apply；增加100毫秒必须延后；查active packet保存的实际delay，不能只看config。核对CPU/GPU完成时间和物理推进是否独立。",
        "四、统计：从shots重算每轮命中，核对runs/report/comparison与worker哈希；失败帧、未发弹、中止轮、重复验证分开；不把整轮相关样本当独立子弹，也不挑好场景。",
        "五、原入口：比较游戏生成适配与原观测方程、帧绑定、已有输入、执行接口和时间预算；找出当前证据能支持哪一级，不将Windows后端胜出等同Linux完整入口胜出。",
        "", "生成时git status --short快照（只是此时状态，不是提交记录）：", status, ""]
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--directory", type=Path, default=ROOT / "开发记录/自瞄研究_20261202")
    parser.add_argument("--screen-suite", action="append", default=[], help="Explicit main screening suite name; may repeat")
    parser.add_argument("--finalize-history", action="store_true", help="Append record32 only after final experiment data is ready")
    args = parser.parse_args()
    directory = args.directory.resolve()
    data = summarize(directory, args.screen_suite)
    if args.finalize_history and any(not s["complete"] for s in data["chosen"]):
        raise ValueError("Selected screening suite is incomplete; history was not changed")
    sections = make_sections(data, directory)
    report_txt = directory / "实施与验收报告.txt"
    report_pdf = directory / "实施与验收报告.pdf"
    report_txt.write_text(plain_report(sections), encoding="utf-8")
    (directory / "问题与复核交接.txt").write_text(handoff_text(data, directory), encoding="utf-8")
    build_pdf(report_pdf, "whugamaster 自瞄研究实施与验收报告", sections=sections)
    artifacts = inventory(directory)
    dump_json(directory / "数据文件索引.json", {"schema": "whuga-research-data-index-v1", "files": artifacts,
        "meaning": "File row counts are not independent experiment counts; revised/interrupted batches remain separate."})
    versions = [{"report": rel(p, directory), "runId": r.get("runId"), "workerSha256": r.get("workerSha256"),
        "workerArgs": r.get("workerArgs"), "inputSha256": r.get("inputSha256"), "fixtureSha256": r.get("fixtureSha256"),
        "sourceHashes": r.get("sourceHashes"), "config": r.get("config")} for p, r in data["benchmarkReports"]]
    dump_json(directory / "源码与运行版本索引.json", {"schema": "whuga-research-source-index-v1", "runs": versions,
        "meaning": "Per-run source hashes are recorded at execution time. Revised development runs are not retroactively labelled with current sources."})
    render_results = [render_pdf(report_pdf, directory / "pdf-preview/report")]
    history_path = ROOT / "开发记录/自瞄开发历史.txt"
    history_action = "unchanged"
    if args.finalize_history:
        before = history_path.read_bytes()
        before_text = before.decode("utf-8-sig")
        entry = history_entry(data)
        if re.search(r"记录\s*32\b", before_text):
            if "research-stage-20261202-v1" not in before_text:
                raise ValueError("Record32 already exists for another task; no history overwrite")
            old_entry = before_text[before_text.index("记录 32"):].replace("\r\n", "\n").strip()
            if old_entry != entry.replace("\r\n", "\n").strip():
                raise ValueError("Finalized record32 differs; append a later correction instead of rewriting history")
            history_action = "already-finalized-identical"
            normalized_tail = before.rstrip(b"\r\n") + b"\r\n"
            if normalized_tail != before:
                original_backup = directory / "history-before-record32.txt"
                if not original_backup.exists() or not normalized_tail.startswith(original_backup.read_bytes()):
                    raise ValueError("Cannot normalize new entry tail without preserving original history bytes")
                history_path.write_bytes(normalized_tail)
                history_action = "identical-record32-new-tail-normalized-original-prefix-preserved"
        else:
            backup = directory / "history-before-record32.txt"
            if backup.exists() and backup.read_bytes() != before:
                raise ValueError("History backup differs; inspect concurrent changes before appending")
            if not backup.exists():
                backup.write_bytes(before)
            history_path.write_bytes(before + b"\r\n" + entry.encode("utf-8"))
            if not history_path.read_bytes().startswith(before):
                raise AssertionError("History prefix preservation failed")
            history_action = "appended32-original-bytes-preserved"
        history_pdf = history_path.with_suffix(".pdf")
        build_pdf(history_pdf, "珞珈狐自瞄开发历史", text=history_path.read_text(encoding="utf-8-sig"))
        render_results.append(render_pdf(history_pdf, directory / "pdf-preview/history"))
    dump_json(directory / "PDF版面校验.json", {"schema": "whuga-research-pdf-check-v1", "documents": render_results,
        "meaning": "Every page rendered and text bounds checked; contact sheets require visual inspection before delivery."})
    summary = {"schema": "whuga-research-report-build-v1", "builtAt": datetime.now(timezone(timedelta(hours=8))).isoformat(),
        "reportTextSha256": sha_file(report_txt), "reportPdfSha256": sha_file(report_pdf),
        "historyAction": history_action, "protected": data["protected"],
        "screenSuites": [{k: v for k, v in s.items() if k != "reports"} for s in data["suites"]],
        "selectedMainSuites": [s["name"] for s in data["chosen"]],
        "checkReports": [{"file": rel(p, directory), "checks": r["checks"], "passed": r.get("passed")} for p, r in data["checkReports"]],
        "rendered": render_results, "generatorSha256": sha_file(Path(__file__))}
    dump_json(directory / "报告生成清单.json", summary)
    print(json.dumps({"reports": [str(report_txt), str(report_pdf)], "history": history_action,
        "mainSuites": summary["selectedMainSuites"], "pages": [r["pages"] for r in render_results]}, ensure_ascii=True))


if __name__ == "__main__":
    main()
