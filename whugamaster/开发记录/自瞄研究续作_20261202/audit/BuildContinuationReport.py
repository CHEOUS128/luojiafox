"""Continuation report builder. Do not finalize before campaign data is ready."""
from __future__ import annotations

import argparse
import csv
import gzip
from datetime import datetime, timedelta, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import statistics

HERE = Path(__file__).resolve().parent
STAGE = HERE.parent
GAME = HERE.parents[2]
PDF = runpy.run_path(str(GAME / "tests/BuildAimResearchReport.py"), run_name="shared_pdf_helpers")
read = PDF["read_json"]
write = PDF["dump_json"]
sha = PDF["sha_file"]
fmt = PDF["fmt"]


def collect(directory):
    reports = []
    campaigns = []
    paths = []
    for current, folders, files in os.walk(directory):
        folders[:] = [d for d in folders if d not in {"candidate", "fixture", "pdf-preview", "final-build-source", "frozen-source", "files", "sources"} and not d.startswith("frozen")]
        paths.extend(Path(current) / name for name in files if name.endswith(".json"))
    for p in sorted(paths):
        if p.name.startswith(("续作报告生成", "续作PDF", "续作数据文件", "35项当前")):
            continue
        try:
            j = read(p)
        except (ValueError, OSError):
            continue
        if not isinstance(j, dict):
            continue
        if isinstance(j.get("checks"), int) or j.get("moduleChecksPassed") is not None:
            if any("invalid" in k for k in p.relative_to(directory).parts):
                j = dict(j, evidenceValidity="development-invalid")
            reports.append((p, j))
        if j.get("schema") == "whuga-campaign-comparison-v2":
            protocol = read(p.parent / "protocol.json")
            expected = protocol["runs"] * len(protocol["variants"]) * len(protocol["scenes"])
            runs = read(p.parent / "runs.json")
            if len(runs) != expected or j["validatedRuns"] != expected:
                raise ValueError("Incomplete comparison cannot be reported as accepted: " + str(p))
            if sum(r["shots"] for r in runs) != j["totalEmissions"]:
                raise ValueError("Campaign emissions mismatch: " + str(p))
            campaigns.append({"name": p.parent.name, "path": p, "protocol": protocol, "runs": runs, "comparison": j})
    return reports, campaigns


def current_maturity(reports, campaigns):
    original = read(HERE / "35项成熟度核对.json")
    by_id = {r["id"]: dict(r, currentStatus=r["maturity"], newEvidence=[]) for r in original["items"]}
    def update(key, status, evidence):
        by_id[key]["currentStatus"] = status
        by_id[key]["newEvidence"].append(evidence)
    for p, j in reports:
        source = p.relative_to(STAGE).as_posix()
        if j.get("evidenceValidity") == "development-invalid":
            continue
        if p.name in {"queue-checks.json", "queue-final-checks.json"} and j.get("passed"):
            update("A2", "新增乱序/过载队列合同通过；生产链仍待验", source)
            update("A3", "已有迟到旧帧防覆盖；尚未实现历史回滚/OOSM", source)
        if p.name == "sensor-checks.json" and j.get("passed"):
            update("A4", "新增几何/标定扰动的传感合同通过；非真实RGB标定验收", source)
            update("B3", "已有相关噪声/离群观测压力；模型质量映射不等于已校准", source)
        if j.get("schema") == "whuga-four-corner-uv-check-v1" and j.get("passed"):
            update("C5", "四角UV候选已实现并完成同输入检查；准入看独立闭环/保护数据", source)
        if j.get("schema") == "whuga-uv-joint-replay-v1" and j.get("passed"):
            update("D3", "同帧多板一对一分配与一次堆叠更新已实现；排序/重复负对照通过，闭环准入另列", source)
            update("C6", "单板局部弱观测Schmidt保护候选已实现并可独立开关；不填真几何，闭环旋转保护待判", source)
        if j.get("schema") == "whuga-pnp-hypothesis-research-v1" and j.get("moduleChecksPassed"):
            update("C1", "实际IPPE多解筛选及合法历史候选已实现；闭环准入和原入口验收另列", source)
        if j.get("schema") in {"whuga-UV-vs-UV-IMM-check-v1", "whuga-uv-plate-v2-imm-v3-corrections-check"} and j.get("passed"):
            update("D4", "双过程噪声CV-IMM已实现；v3修正与闭环另列，CA/Singer尚未实施", source)
        if j.get("schema") in {"whuga-UV-three-plate-policy-check-v1", "whuga-uv-plate-v2-imm-v3-corrections-check"} and j.get("passed"):
            update("E2", "估计选板策略已实现；v2同刻quality已修正，不能把旧错板质量字段用于实际瞄点诊断", source)
        if j.get("schema") == "whuga-observation-research-v1" and j.get("moduleChecksPassed"):
            variants = j.get("variants", {})
            if any("yaw-search" in str(v) for v in variants.values()):
                update("C3", "有界yaw候选及同输入/搜索成本诊断已实现；闭环结果另列", source)
            if any("measurement=pixel" in str(v) for v in variants.values()):
                update("C4", "像素扰动传播候选已有模块验证；区别上一轮固定R参数组", source)
            if any("association" in str(v) for v in variants.values()):
                update("D1", "关联候选已有模块检查；不能仅凭NIS或通过数称提高命中", source)
            if any("robust" in str(v) for v in variants.values()):
                update("D2", "鲁棒观测候选已有模块检查；坏点和急转分别验收", source)
    for campaign in campaigns:
        for comp in campaign["comparison"]["comparisons"]:
            if comp["candidate"] in {"uv", "pixel-uv"}:
                by_id["C5"]["newEvidence"].append(campaign["name"] + "/comparison.json")
    boundaries = read(HERE / "路线实施边界.json")
    assert len(boundaries["items"]) == len(by_id) == 35
    for route in boundaries["items"]:
        item = by_id[route["id"]]
        item["moduleStatus"] = item["currentStatus"]
        item["currentStatus"] = route["summary"]
        item["disposition"] = route["disposition"]
        item["remainingReason"] = route["reason"]
        item["remainingWork"] = route["remaining"]
        item["newEvidence"] = list(dict.fromkeys(item["newEvidence"]))
    final_file = STAGE / "最终准入与总计.json"
    if final_file.exists():
        for decision in read(final_file)["decisions"]:
            item = by_id[decision["id"]]
            item["admissionDecision"] = decision["decision"]
            item["admissionReason"] = decision["reason"]
            item["newEvidence"] += decision["evidence"]
    return {"schema": "whuga-continuation-current-maturity-v1", "count": len(by_id),
        "items": list(by_id.values()), "routeBoundarySource": "audit/路线实施边界.json",
        "meaning": "Initial maturity remains verbatim. Partial implementation, original later phases and unfinished second-batch work stay distinct; module checks do not establish promotion."}


def cost_sections(campaigns):
    sections = []
    for campaign in campaigns:
        if campaign["name"] not in {"uv-measured-screen", "observation-measured-screen"}:
            continue
        if campaign["protocol"].get("common", {}).get("clock") != "measured":
            continue
        rows = [["候选", "各轮worker P95中位数(ms)", "各轮输出年龄P95中位数(ms)"]]
        for variant in campaign["protocol"]["variants"]:
            runs = [r for r in campaign["runs"] if r["variant"] == variant["name"]]
            worker = [r["workerP95"] for r in runs if isinstance(r.get("workerP95"), (int, float))]
            ages = [r["ageP95"] for r in runs if isinstance(r.get("ageP95"), (int, float))]
            rows.append([variant["name"], fmt(statistics.median(worker) if worker else None, 4), fmt(statistics.median(ages) if ages else None, 3)])
        sections.append(("耗时口径示例：" + campaign["name"], [
            "表中是每轮P95再取中位数，并非把所有帧混合后的全局P95。仅对应本套noise=0.5有噪角点/原yaw全搜条件，不能泛化理想角点、所有姿态或所有机器。",
            "UV保留PnP初始化，后续直接把角点送入11维状态的像素更新；这同时绕开常规后续PnP/yaw观测解算，不是把PnP求解器同义替换成一个更快函数。",
            "研究执行以60Hz向上取整：worker毫秒数大幅下降也可能两者输出年龄P95都约50ms。worker计时、RPC服务成本、有效输出年龄和实际命中分别报告，不称RGB完整链加速。",
            "clean-fixed保护组墙钟曾有并行编译干扰，固定组仅用来隔离结果可用成本后的命中变化，不引用其墙钟作速度证据。",
        ], rows))
    return sections


def accounting(directory, campaigns):
    final = read(directory / "最终准入与总计.json")
    rows = []
    for campaign in campaigns:
        summary = read(campaign["path"].parent / "summary.json")
        from_totals = sum(v["shots"] for row in summary["totals"] for v in row["variants"].values())
        from_runs = sum(row["shots"] for row in campaign["runs"])
        assert from_totals == from_runs == summary["totalEmissions"] == campaign["comparison"]["totalEmissions"], campaign["name"]
        rows.append({"name": campaign["name"], "emissions": from_totals,
            "split": campaign["comparison"]["split"], "summarySha256": sha(campaign["path"].parent / "summary.json")})
    failed = sum(row["shots"] for row in read(directory / "realtime-v2/runs.json"))
    assert read(directory / "realtime-v2/timing-validation-failure.json")["passed"] is False
    smoke = read(directory / "smoke-variable-spin/report.json")["actualEmitted"]
    accepted = sum(row["emissions"] for row in rows)
    assert len(rows) == final["campaignCount"]
    assert accepted == final["completedComparisonEmissions"]
    assert failed == final["failedTimingDevelopmentEmissions"] and smoke == final["separateSmokeEmissions"]
    assert accepted + failed + smoke == final["totalActualEmissions"]
    return {"schema": "whuga-continuation-emissions-recount-v1", "campaigns": rows,
        "completedComparisonEmissions": accepted, "failedTimingDevelopmentEmissions": failed,
        "separateSmokeEmissions": smoke, "totalActualEmissions": accepted + failed + smoke,
        "source": "Each summary variant total equals runs and comparison, then compared with final decisions.",
        "nonAdditive": "Old audited8400, replay curves and pressure negative240 are not added again."}


def teacher_brief(directory, totals):
    text = "\n".join([
        "自瞄研究本轮简报", "2026年12月2日", "",
        f"本轮完成本机自瞄候选对照与问题复核，实际发弹{totals['totalActualEmissions']:,}发：14组有效对照{totals['completedComparisonEmissions']:,}发，另有40发时序失败开发记录与10发试跑。旧8400发只复核，未重复计数。算法仍只收画面四角、采集时刻、原有朝向及公开参数，真位置、速度和未来状态只在独立传感/评分端使用。", "",
        "实现并比较了PnP多解、有界角度精修、观测误差近似、关联/鲁棒更新、UV像素更新、双匀速模型、预测选板、多板联合及弱观测几何保护。UV保留PnP初始化，后续直接利用角点残差更新状态；有噪条件下部分命中和计算耗时改善，但没有据此直接发布。", "",
        "关键收获是保护场景揭示了不稳定性：IMM在公开尺寸有噪五类弱项提高约9.73个百分点，追加独立干净保护后，自身前后移动却从113/150降至56/150。结合各候选自身的对照和保护结果，本轮候选均保留研究，不进入每版24000发最终确认，正常游戏未替换。报告同时保留各候选的零收益与回退。", "",
        "修正并留档了研究版质量选板不一致、IMM无效分支/假想轨迹遍历、realtime耗时遗漏和保护脚本自身错误。原入口同槽补丁通过本机合同检查，但Ubuntu暂时不能连接，完整CUDA/Linux入口未验。35条路线逐项区分已做、部分完成、条件项和待继续；详细数据、图表、逐发索引及问题复核交接随报告归档，里程碑仍暂缓收口。", ""
    ])
    (directory / "给老师的简短汇报.txt").write_text(text, encoding="utf-8")


def append_figures(report_pdf, directory):
    import fitz
    index = read(directory / "图表索引.json")
    files = [directory / index["comparisonPdf"]]
    files += [directory / f["pdf"] for f in index["figures"] if f.get("pdf")]
    added = 0
    temporary = report_pdf.with_name(report_pdf.stem + ".with-figures.tmp.pdf")
    with fitz.open(report_pdf) as document:
        for file in files:
            with fitz.open(file) as figure:
                document.insert_pdf(figure)
                added += len(figure)
        document.save(temporary, garbage=4, deflate=True)
    temporary.replace(report_pdf)
    return added


def issue_sections():
    review = read(HERE / "问题交接草案.json")
    rows = [["编号/问题", "已做与复核", "仍需注意"]]
    for issue in review["issues"]:
        rows.append([issue["id"] + " " + issue["title"], issue["fix"] + " " + issue["retest"], issue["uncertainty"]])
    return [("中间问题、修正和未消除风险", [
        "本表只摘要。问题与复核交接.txt逐条保留事实、日志、修正、复测和不确定性；失败目录和旧候选不删除，也不把后改的源/界面回填成旧版本。",
        "旧阶段和本阶段早期说明按当时事实保留。例如几何早期TXT称C1未实现；后续已实现的C1应看新报告，不能据新成果改写旧时间线。",
    ], rows), ("阴性对照与公开尺寸敏感度", [
        "控制关闭时，静止目标也可60/60命中，自身前后例为37/60；这说明初始光轴/路线本身可能形成命中，静止满分不能单独证明控制有效。对应记录必须作为诊断单列，不加到主筛选均值。",
        "新增public-geometry-v2协议以public-front统一公开尺寸、初始yaw=0.15/pitch=0.03，强制先捕获再比较original/UV/IMM。它是protected-sensitivity，不是最终确认；旧未跑协议保留，不把计划规模写成已完成。",
        "真实realtime短服务时间曾被旧V2可用时刻逻辑抹掉，第一次40发明确隔离为开发失败；修正组另存，不能与第一组混称80发通过。measured/fixed与realtime分支的影响分别说明。",
    ], None)]


def handoff_text(campaigns, maturity):
    review = read(HERE / "问题交接草案.json")
    lines = ["自瞄研究续作：问题与独立复核交接", "日期：2026年12月2日", "",
        "状态：本文件由最终已保存报告与问题草案汇总。候选不自动发布；不是35项全部完成证明。",
        "完整对照已记录发数：" + str(sum(c["comparison"]["totalEmissions"] for c in campaigns)) + "。各批分别解释，包含参数探索和保护批时不得称全部为最终确认。",
        "Ubuntu暂时不能连接是用户确认范围；本轮只完成本机与候选补丁对应等级，原CUDA/Linux入口未验。", ""]
    for issue in review["issues"]:
        lines += [issue["id"] + " " + issue["title"], "事实：" + issue["fact"], "证据：" + "；".join(issue["evidence"]),
            "修正：" + issue["fix"], "复测：" + issue["retest"], "不确定性：" + issue["uncertainty"], ""]
    lines += ["阴性对照", ""]
    for note in review.get("negativeControlNotes", []):
        lines += [note["name"] + "：" + str(note["reportedHits"]) + "/" + str(note["reportedShots"]), note["meaning"], note["evidence"], ""]
    lines += ["给下一模型的五项复核", ""] + [str(i + 1) + ". " + s for i, s in enumerate(review["independentReviewChecklist"])]
    lines += ["", "35项剩余工作（不是全部由Ubuntu/RGB受阻）", ""]
    for item in maturity["items"]:
        lines += [item["id"] + "：" + item["currentStatus"], "仍缺：" + item["remainingWork"], "理由：" + item["remainingReason"], ""]
    lines += ["本轮已保存对照", ""]
    for c in campaigns:
        lines.append(c["name"] + "：" + str(c["comparison"]["totalEmissions"]) + "发，split=" + str(c["comparison"].get("split")) + "；" + c["name"] + "/protocol.json、comparison.json、runs.json与逐run原始日志。")
    return "\n".join(lines).rstrip() + "\n"


def write_comparison_indices(directory, campaigns):
    with (directory / "候选逐场景对比表.csv").open("w", encoding="utf-8-sig", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["campaign", "split", "baseline", "candidate", "scene", "beforeHits", "afterHits", "shotsPerVariant", "differencePP", "intervalLowerPP", "intervalUpperPP", "intervalConfidence"])
        for c in campaigns:
            for comp in c["comparison"]["comparisons"]:
                for row in comp["totals"]:
                    interval = row.get("interval", [None, None])
                    writer.writerow([c["name"], c["comparison"].get("split"), comp["baseline"], comp["candidate"], row["scene"], row["beforeHits"], row["afterHits"], row["shotsPerVariant"],
                        row["difference"] * 100, None if interval[0] is None else interval[0] * 100, None if interval[1] is None else interval[1] * 100, c["comparison"].get("confidence")])
    with (directory / "逐发数据索引.csv").open("w", encoding="utf-8-sig", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["campaign", "split", "scene", "seed", "variant", "shots", "hits", "workerSha256", "report", "shotsJsonl", "framesJsonl", "scorerTruthJsonl"])
        for c in campaigns:
            manifest = read(c["path"].parent / "manifest.json")
            for row in c["runs"]:
                report = Path(c["name"]) / row["report"]
                folder = report.parent
                writer.writerow([c["name"], c["comparison"].get("split"), row["scene"], row["seed"], row["variant"], row["shots"], row["hits"], manifest["workerSha256"], report.as_posix(),
                    (folder / "shots.jsonl").as_posix(), (folder / "frames.jsonl").as_posix(), (folder / "scorer-truth.jsonl").as_posix()])


def inventory(directory):
    # These files are written after inventory. Including an older copy would
    # create a stale/self-referential hash immediately after regeneration.
    excluded = {"数据文件索引.json", "报告生成清单.json", "PDF版面校验.json",
        "续作数据文件索引.json", "续作报告生成清单.json", "续作PDF版面校验.json"}
    records = []
    archived = {}
    archive_file = directory / "compressed-data-index.json"
    if archive_file.exists():
        for item in read(archive_file)["files"]:
            archived[item["file"].replace("\\", "/")] = {"bytes": item["bytes"], "sha256": item["sha256"], "rows": item["lines"]}
            archived[item["archive"].replace("\\", "/")] = {"bytes": item["archiveBytes"], "sha256": item["archiveSha256"], "rows": item["lines"]}
    for path in sorted(directory.rglob("*")):
        if not path.is_file() or any(p in {"pdf-preview", "fixture"} for p in path.parts):
            continue
        if path.name in excluded or path.suffix not in {".json", ".jsonl", ".csv", ".gz", ".txt", ".pdf", ".log", ".png"}:
            continue
        name, size = path.relative_to(directory).as_posix(), path.stat().st_size
        packed = archived.get(name)
        if packed:
            assert size == packed["bytes"], "Archived evidence size changed after restore: " + name
        row = {"file": name, "bytes": size, "sha256": packed["sha256"] if packed else sha(path)}
        if path.suffix == ".jsonl" or path.name.endswith(".jsonl.gz"):
            if packed:
                row["rows"] = packed["rows"]
                row["hashSource"] = "stable compressed-data-index.json; full SHA restored/verified by archive owner; size rechecked here"
            else:
                opener = gzip.open if path.name.endswith(".gz") else open
                with opener(path, "rb") as stream:
                    row["rows"] = sum(bool(line.strip()) for line in stream)
            row["kind"] = "scoring-truth" if "truth" in path.name else "actual-shot-records" if path.name in {"shots.jsonl", "shots.jsonl.gz"} else "frames-or-replay"
            row["compressedCopy"] = path.name.endswith(".gz")
        else:
            row["kind"] = "report-or-manifest"
        records.append(row)
    return records


def sections_for(reports, campaigns, maturity, directory):
    previous = read(HERE / "previous-stage-audit.json")
    a1 = read(directory / "migration/candidate-verification.json")
    final = read(directory / "最终准入与总计.json")
    count = accounting(directory, campaigns)
    sections = [
        ("本轮实施范围与当前结论", [
            f"本轮实际发弹{count['totalActualEmissions']}：14组完整有效对照{count['completedComparisonEmissions']}，时序失败开发40，独立smoke10。阴性240已含压力组，旧8400只复核，不再增加。各组是不同协议，不算一个综合命中率。",
            "最终准入：所有候选不发布，未运行每版24000次最终确认，正式EXE与worker保持原样。下面逐候选解释停止原因，不能把所有方案都用同一个失败结论代替。",
            "本轮在上一轮基础上继续实施可本机验证的核心候选、压力场景和准入判断。35条研究路线的完成度分别列示；没有用几个候选代替整个方案完成，也没有为未通过筛选的方案硬跑大规模最终确认。",
            "所有命中数字来自实际游戏弹丸。图像端仍采用明确声明的解析角点与公开几何假设档；真实RGB检测、原生F11、Linux完整入口等未完成内容保留。正式游戏是否变更以最终交付状态和保护哈希为准，不由本报告生成器自动发布。",
            "各campaign按自己的时序、候选、种子和压力条件独立报告，不把上一轮8400发或不同批次平均拼成连续算法提升。",
            "本轮不是35项全部完成。原第二批中未实施的旋转IMM、五次过渡、完整时标序列，以及双CV之外的CA/Singer明确列为剩余工作；原协议的探索/后置和RGB条件项另列，不能混称全部延后或全部遗漏。",
        ], [["候选", "本轮决定", "依据"]] + [[d["id"] + " " + d["candidate"], d["decision"], d["reason"]] for d in final["decisions"]]),
        ("上一轮独立复核", [
            f"只读复核上一轮{previous['totalShots']}发、{len(previous['suites'])}套主筛选、{previous['totalRequests']}次请求和{previous['totalResults']}次结果。{previous['checks']}条是内部检查数，没有新增发弹。",
            f"按冻结runtime重新投影的最大差为{previous['maxProjectionErrorPixels']}像素；结果可用时刻、补偿时间、均匀发弹与整轮bootstrap原值吻合。",
            "发现追溯覆盖缺口：已记录哈希都匹配，不代表每个早期run都记录了全部传递依赖。新宿主在开跑前保存实际字节，增加几何导出、配置和DLL等依赖。详细缺项在audit/previous-stage-audit.json，不回改旧报告。",
            "measured只计实际worker RPC服务成本的事件时间；渲染、日志、Game RPC和检测全链成本需另验。旧独立view与Game snapshot光轴不同，但同一capture角点与packet姿态一致；不能据snapshot落后一控制步误判图像/姿态错帧。",
        ], [["旧批次", "发数", "等权变化(pp)", "探索95%区间(pp)"]] + [[s["name"], str(s["shots"]), fmt(s["meanDifference"] * 100, 3), f"[{fmt(s['bootstrap95'][0] * 100, 3)}, {fmt(s['bootstrap95'][1] * 100, 3)}]"] for s in previous["suites"]]),
        ("原入口A1候选：完成槽绑定", [
            "已核对原standard_mpc与V5实际双缓冲。V5返回prev_idx图像结果，原入口却配当前时间和当前姿态；不能以减1/FPS或frame_count-1代替真实来源槽。",
            "候选新接口detect_stamped贯穿完整调用路径，将原有frameId/capture_time/pose_at_capture随接受的图像/CUDA槽保存，在完成时取同槽元数据。标准入口用该结果姿态设置Solver、用该时刻更新Tracker；完成空观测与预热/未完成分开。",
            f"原目录未改；候选patch的git apply --check通过。源码联接{a1['checks']}项及CPU元数据合同{a1['cpuContract']['checks']}项通过。这些不是发弹或实际CUDA推理样本。",
            "本机缺可用CUDA/TensorRT完整工具链，且用户确认Ubuntu目前不能连接、先完成本机验证。本轮没有编译运行完整yolov5.cu/standard_mpc；原接口、实际异步event、图像—姿态回放和官方UA入口仍未验。补丁可应用不能写成完整入口修复通过。",
        ], None),
    ]
    checks = [["证据", "检查数/状态", "范围"]]
    for p, j in reports:
        status = "开发期无效记录" if j.get("evidenceValidity") == "development-invalid" else "通过" if j.get("passed") is True or j.get("moduleChecksPassed") is True else "未通过/未声明"
        checks.append([p.relative_to(directory).as_posix(), str(j.get("checks", "模块")) + "/" + status,
            str(j.get("scope", j.get("limitations", "见原始报告")))[:140]])
    sections.append(("模块与输入合同证据", [
        "数字来自各自保存报告。数组、帧、数值雅可比、源码静态检查与独立闭环是不同证据；不把它们相加成独立样本。失败和模块局限以原报告为准。",
        "上一轮V1的clock/causal合同保留为原证据，不混称本轮V2新增验收；新的V2审计、realtime修正组和队列模型分别按源文件与版本说明。",
    ], checks))
    sections.extend([
        ("这些候选实际改了哪一段", [
            "C1保留IPPE多解，再用正深度、重投影和过去观测排序；C3只改变yaw精修搜索路径并保留回退；C4用四角局部投影雅可比近似位姿R。三者不等于一个新检测器。",
            "UV保留PnP初始化，在之后的帧直接用预测角点与实际角点的残差更新原11维状态。它还改变了后续失效/NIS处理，因此观察到的联合变化不能全拆给投影数学。",
            "D1用创新协方差归一化关联；D2按白化位姿创新膨胀R，带信息下限；它们均不是从图像中重新识别目标。旧门反事实计数与实际拒绝必须区分。",
            "D3把同帧自行关联的多个估计板残差堆成一次更新；C6只在单板局部弱观测时保留几何均值与不确定性。四臂单独消融，不用合包收益替代归因。",
            "D4是两种CV噪声的IMM，不是CA/Singer，也不是旋转IMM。E2改变估计板选择，v2另外修正quality与实际策略同刻一致；诊断正确性修复不能先写成新增命中。",
        ], None),
        ("识别输入与公开几何分层", [
            "本轮下游研究没有训练或运行新的RGB识别器。解析角点层明确假定正确类别，并声明名义几何；这只能比较声明条件下的解算/估计/规划，不能替代真实检测与新板数据。",
            "public-front敏感度组统一使用公开参考尺寸，并设置初始偏角、先经过捕获。它用来检查对理想正确几何先验的依赖，不把引擎每块实际板的正确尺寸当作迁回证据；具体条件以独立协议为准。",
            "关闭控制仍可命中的阴性240发已包含在压力组2520内，不在总数上再加一次。它们不参与证明自瞄开启收益；静止满分要结合偏角捕获、失锁、运动与控制关闭对照解释。",
        ], None),
        ("筛选门与停止晋级的理由", [
            "沿用预登记门：五类弱项等权至少+5个百分点且校正区间支持正收益；干净静止至少99.5%；小陀螺、自身前后等保护无超过2个百分点的明确回退。速度候选还须模块P95至少减20%、输出年龄P95至少减10%、命中非劣。",
            "有噪角点的主筛胜出不是全面准入。UV已有noise=0.5筛选提升，但clean-fixed保护存在严重回退；sigma四值探索没有全面赢家。它们保留为失败/探索证据，不能据此晋级每版24000次最终确认。",
            "UV的旧保护失败不能直接否定另一候选。IMM-v3须按其公开尺寸敏感度、独立初始偏角与独立干净保护结果判断；是否进入下一阶段以最终准入记录为准，不能按算法名称或共用UV底座自动通过/否决。",
            "保护组是保护组，参数探索是探索，均不是独立保留集。更换参数或修复后另建冻结版本和协议；不在旧确认组上反复选择赢家，也不为凑发数强跑未过门候选。",
            "下面各批表给实际逐场景结果；最终准入若另有机器记录则单独引用。本报告不会因comparison的promotion字段默认false就声称数学失败，也不会因区间为正自动宣布发布。",
        ], None),
        ("旧E2质量字段与真实命中的区别", [
            "旧E2 v1的face-on/observed-visible研究臂在实际选板不同于nearest的帧，板相关quality仍按nearest计算；这些帧的预测命中点、distance、该板协方差及归一化瞄准误差不能解释为实际所瞄板，派生参考分数也可能受影响。",
            "真实弹丸命中、实际Planner/镜头控制、plateChoiceDiagnostics和live跟踪数据仍有效；nearest与正常版不受这个错板问题影响。观测年龄、转速、创新和同刻原reference并不一概作废。",
            "E2-v2改为在quality自己的age+flight时刻执行同一策略，控制旧/新逐字段复算及预测点重建角度已另存验证；新界面/质量修正不回填成旧实验当时的显示值。",
        ], None),
    ])
    sections.extend(cost_sections(campaigns))
    independent = read(directory / "audit/v2-final-acceptance-summary.json")
    sections.append(("V2独立离线验收的实际覆盖", [
        f"独立复核{independent['existingRunsReviewed']}个既有run、{independent['existingEmissionsReviewed']}发和{independent['existingDeliveredResultsReviewed']}个已交付结果，新增发弹/worker/编译均为0。范围是压力、修正realtime和公开几何组，不能称重跑了全部14组。",
        "早期压力日志没有绝对RPC墙钟起止字段，缺项明确保留；仅修正realtime结果进行了墙钟原点到逻辑tick的对齐检查。measured的服务成本计账与完整RGB链真实性仍分开。",
        "最终保护核对正式程序、声明的缺失文件、32个原核心文件及允许改动的共享研究源；两次检查脚本错误已另存，不以放松期望SHA获得通过。",
    ], [["分组", "既有run", "既有发弹", "结果数"]] + [[g['name'], str(g['runs']), str(g['existingEmissions']), str(g['deliveredResults'])] for g in independent['groups']]))
    sections.append(("发数与证据核算", [
        "逐一从各summary的场景/变体shots合计，与runs和comparison三方相等，再与最终准入与总计.json核对。失败与开发另计；只读审计、时序曲线、回放、压缩恢复和CPU合同都没有新增弹丸。",
        "普通整轮区间只按本批候选数校正，不覆盖跨全部研究路线、后验参数探索与选择产生的偏差。没有独立最终保留集时，不把探索正收益当作最终结论。",
    ], [["批次", "split", "实际发数"]] + [[r["name"], r["split"], str(r["emissions"])] for r in count["campaigns"]] + [["首次realtime失败", "开发失败", str(count["failedTimingDevelopmentEmissions"])], ["变量旋转smoke", "开发试跑", str(count["separateSmokeEmissions"])]]))
    for campaign in campaigns:
        protocol, comparison = campaign["protocol"], campaign["comparison"]
        common = protocol.get("common", {})
        paragraphs = [
            f"split={protocol['split']}，完整{comparison['validatedRuns']}轮，实际发弹{comparison['totalEmissions']}，时序合同检查{comparison.get('timingChecks', '--')}。单组执行、外部脚本/种子配对；结果只适用于这套协议。",
            "共同条件：" + json.dumps(common, ensure_ascii=False),
            "候选选项：" + "；".join(v["name"] + "=" + " ".join(v.get("options", [])) for v in protocol["variants"]),
            f"比较置信度={comparison.get('confidence')}；方法={comparison.get('intervalMethod')}。promotion={comparison.get('promotion')}，不能把screen探索变成独立保留集确认。",
            "轮数边界：单轮时区间应为null，只能检查时钟/功能，不宣称统计胜负；2轮压力也仅作探索描述，不能充当稳定的最终确认。",
        ]
        sections.append(("独立闭环批次：" + campaign["name"], paragraphs, None))
        for comp in comparison["comparisons"]:
            rows = [["场景", "基线/发弹", "候选/发弹", "变化(pp)", "区间(pp)"]]
            for r in comp["totals"]:
                interval = r.get("interval", [None, None])
                rows.append([r["scene"], f"{r['beforeHits']}/{r['shotsPerVariant']}", f"{r['afterHits']}/{r['shotsPerVariant']}", fmt(r["difference"] * 100, 3), f"[{fmt(None if interval[0] is None else interval[0] * 100, 3)}, {fmt(None if interval[1] is None else interval[1] * 100, 3)}]"])
            interval = comp.get("interval", [None, None])
            sections.append((comp["baseline"] + " → " + comp["candidate"], [
                f"该批等权变化{fmt(comp['meanDifference'] * 100, 3)}个百分点，区间[{fmt(None if interval[0] is None else interval[0] * 100, 3)}, {fmt(None if interval[1] is None else interval[1] * 100, 3)}]个百分点。保护、压力和弱项汇总以同一批协议分别解释；均值不能遮住某个场景回退。",
                "各轮、锁定可用比例、错误帧、worker/RPC耗时与结果年龄保存在runs和comparison.runDiagnostics。有效观测更多不自动等于命中更多；少发弹或筛掉失锁样本不能抬高主成绩。",
            ], rows))
    sections.append(("35条路线当前成熟度与进入条件", [
        "以下将已有能力、实际尝试、模块验证、闭环证据、条件依赖及明确延后区分。未实现的可本机研究项仍列下一步，不包装成已经完成；RGB依赖是数据入口条件，不等于需要实体车辆。",
    ], [["编号", "当前实施边界", "仍缺与理由"]] + [[r["id"], r["currentStatus"], r["remainingReason"] + "；" + r["remainingWork"]] for r in maturity["items"]]))
    sections.extend(issue_sections())
    sections.append(("图表、逐发数据和重算入口", [
        "本PDF末尾附各候选逐场景命中率/配对区间，以及UV自身前后回退时间曲线；相同图的PNG/PDF与源SHA见图表索引.json。单轮只列点估计；零宽区间可能来自少数轮恰同差值，不等于没有不确定性。",
        "UV曲线复用uv-fixed seed403003两轮，不运行控制器、不发新弹。转速只有绝对值，旧版保存43帧、UV778帧；缺失不插值。参考误差按同planningTime独立评分，不返回算法。",
        "候选逐场景对比表.csv汇总每批实际数和校正区间；逐发数据索引.csv定位每run的report、shots、frames与独立truth。两阶段恢复命令见上传GitHub指令.txt；压缩副本不增加实验数。",
        "便携冻结、当前源码与完整编译时来源闭包是不同等级；OBS/C1事后归档缺口见R23，不能用事后文件补写成事前完整冻结。",
    ], None))
    sections.append(("迁回、局限与后续复核", [
        "迁回使用独立副本：先核对A1候选原始SHA和补丁，再编译完整原入口与候选；回放帧号、采集时刻、已有姿态及真实检测结果，记录source slot和结果对应关系。游戏笛卡尔观测适配与原观测方程分开验收。",
        "新的核心候选必须保持原输入边界，不导入自身真实平移、敌方真值、未来遮挡或场景标签。引擎几何用于生成传感与离线评分，不直接帮助在线选模型、选板或发弹。",
        "本轮若筛选已明确回退，应保留数据与原因而停止晋级，不为凑齐最终发数反复调参。通过筛选的候选仍需独立保护集、压力条件与保留路线；未完成入口不声明通过。",
        "尚未验收的真实RGB、完整新板检测、原生F11/C、多人长时间体验、Linux完整入口及官方接口明确留档。所有岗位继续由玩家决定发弹，当前命中参考仍不是校准概率。",
    ], None))
    return sections


def append_history(directory, reports, campaigns):
    path = GAME / "开发记录/自瞄开发历史.txt"
    before = path.read_bytes()
    totals = accounting(directory, campaigns)
    entry = "\r\n".join([
        "记录 33 续作独立审计、原入口槽位候选与扩展核心对照", "日期：2026年12月2日。",
        "触发：用户要求按完整规划继续，并保留中途问题供另一模型独立复核。35条的准入条件逐项列示，不把首批候选当作整体完成。",
        "旧批复核：原8400发只读复算，不重复记新发弹；已记录SHA匹配仍成立，但早期缺少部分传递依赖哈希，不能宣称来源闭包全部冻结。",
        "原入口A1：新增同槽FrameStamp候选接口和7文件补丁，保留旧detect；完成prev槽图像、时间和姿态共同返回，标准入口用其姿态与时刻更新。原目录未改，补丁可应用、CPU8809及源码26检查通过；完整CUDA与Linux入口未编译验收。",
        "新增候选：PnP多解、有界yaw、近似R、马氏关联、白化鲁棒更新、UV、双CV噪声IMM、估计选板、同帧多板和单板Schmidt保护；子项与整条路线的完成度分别留档。",
        f"实际发弹{totals['totalActualEmissions']}：14组有效对照{totals['completedComparisonEmissions']}，另40发realtime时序失败开发记录、10发smoke。阴性240已含压力组，不额外增加；回放曲线和复核不算新发弹。",
        "准入：所有候选不发布，未进入每版24000最终确认。IMM在公开尺寸有噪五弱项+9.733pp后，自己的独立干净保护自身前后113→56/150，明确回退；C4总体+5.125pp不能代替三个已测弱项约+0.167pp。其他零收益和回退见逐场景表。",
        "问题修正：E2-v2同刻质量选板、IMM-v3无效支/公开转速约束/forecast-only、V2 realtime短服务入账与九类构建保护。首次时序失败、保护脚本两次错误及OBS/C1事后来源闭包限制均保留。",
        "证据边界：真实RGB、原生F11、本次正常游戏体验、Linux/CUDA完整入口未验；Ubuntu暂不可连。D5/E3/E4等第二批仍未实施，探索/后置项另列，35条不宣称全完成。",
        "过程与后续：详见续作实施与验收报告、问题与复核交接、35项当前状态、最终准入与总计和逐发数据索引。正常EXE/worker及物理保持既有版本，命中参考和玩家发弹规则不变；里程碑02仍暂缓收口。",
        "索引：开发记录/自瞄研究续作_20261202；研究标记research-continuation-20261202-v1。"
    ]) + "\r\n"
    old_text = before.decode("utf-8-sig")
    if re.search(r"记录\s*33\b", old_text):
        if entry.replace("\r\n", "\n").strip() not in old_text.replace("\r\n", "\n"):
            raise ValueError("Existing record33 differs; append a correction instead of rewriting history")
        return "already-identical"
    backup = directory / "history-before-record33.txt"
    if backup.exists() and backup.read_bytes() != before:
        raise ValueError("Original history changed concurrently")
    if not backup.exists():
        backup.write_bytes(before)
    path.write_bytes(before + b"\r\n" + entry.encode("utf-8"))
    assert path.read_bytes().startswith(before)
    return "appended-original-prefix-preserved"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--directory", type=Path, default=STAGE)
    parser.add_argument("--inspect", action="store_true", help="Read current evidence only; write no report/history")
    parser.add_argument("--finalize-history", action="store_true")
    parser.add_argument("--skip-data-index", action="store_true", help="Generate reports while a separate archival owner finishes packaging.")
    parser.add_argument("--refresh-index", action="store_true", help="Only refresh the final stable file inventory; do not touch history/PDF.")
    args = parser.parse_args()
    directory = args.directory.resolve()
    if args.refresh_index:
        records = inventory(directory)
        write(directory / "续作数据文件索引.json", {"schema": "whuga-continuation-file-index-v1", "files": records,
            "meaning": "Copies/replays/checks are not new projectile emissions. Index/build/layout files excluded to avoid self/stale hashes."})
        print(json.dumps({"inventoryFiles": len(records), "historyChanged": False}))
        return
    reports, campaigns = collect(directory)
    maturity = current_maturity(reports, campaigns)
    if args.inspect:
        print(json.dumps({"reports": len(reports), "campaigns": [(c["name"], c["comparison"]["totalEmissions"]) for c in campaigns], "maturity": maturity["count"], "historyChanged": False}))
        return
    sections = sections_for(reports, campaigns, maturity, directory)
    totals = accounting(directory, campaigns)
    write(directory / "批次发数核算.json", totals)
    teacher_brief(directory, totals)
    text = PDF["plain_report"](sections).replace("whugamaster 自瞄研究实施与验收报告", "whugamaster 自瞄研究续作实施与验收报告", 1)
    report_txt = directory / "续作实施与验收报告.txt"
    report_pdf = directory / "续作实施与验收报告.pdf"
    report_txt.write_text(text, encoding="utf-8")
    (directory / "问题与复核交接.txt").write_text(handoff_text(campaigns, maturity), encoding="utf-8")
    write_comparison_indices(directory, campaigns)
    PDF["build_pdf"](report_pdf, "whugamaster 自瞄研究续作实施与验收报告", sections=sections)
    added_figure_pages = append_figures(report_pdf, directory)
    write(directory / "35项当前状态.json", maturity)
    rendered = [PDF["render_pdf"](report_pdf, directory / "pdf-preview/report")]
    history = "unchanged"
    if args.finalize_history:
        history = append_history(directory, reports, campaigns)
        history_path = GAME / "开发记录/自瞄开发历史.txt"
        PDF["build_pdf"](history_path.with_suffix(".pdf"), "珞珈狐自瞄开发历史", text=history_path.read_text(encoding="utf-8-sig"))
        rendered.append(PDF["render_pdf"](history_path.with_suffix(".pdf"), directory / "pdf-preview/history"))
    if not args.skip_data_index:
        write(directory / "续作数据文件索引.json", {"schema": "whuga-continuation-file-index-v1", "files": inventory(directory), "meaning": "Copies/replays/checks are not new projectile emissions. Index/build/layout files excluded to avoid self/stale hashes."})
    write(directory / "续作PDF版面校验.json", {"schema": "whuga-continuation-pdf-v1", "documents": rendered})
    write(directory / "续作报告生成清单.json", {"schema": "whuga-continuation-report-build-v1", "createdAt": datetime.now(timezone(timedelta(hours=8))).isoformat(),
        "reportTextSha256": sha(report_txt), "reportPdfSha256": sha(report_pdf), "generatorSha256": sha(Path(__file__)), "historyAction": history,
        "addedFigurePages": added_figure_pages, "emissions": totals, "dataIndexDeferred": args.skip_data_index,
        "campaigns": [{"name": c["name"], "shots": c["comparison"]["totalEmissions"], "split": c["comparison"]["split"], "promotion": c["comparison"].get("promotion")} for c in campaigns], "rendered": rendered})
    print(json.dumps({"reportPages": rendered[0]["pages"], "history": history, "campaigns": len(campaigns)}))


if __name__ == "__main__":
    main()
