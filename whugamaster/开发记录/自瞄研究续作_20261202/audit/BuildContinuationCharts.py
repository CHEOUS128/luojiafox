"""Render saved comparisons and an optional saved UV trace; never run a worker."""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
from pathlib import Path

HERE = Path(__file__).resolve().parent
STAGE = HERE.parent
SCENES = {
    "target-reversal-5m": "5米目标往返", "target-reversal-8m": "8米目标往返",
    "self-lateral-5m": "5米自身横移", "self-fore-aft-5m": "5米自身前后",
    "static-3m": "3米静止", "static-5m": "5米静止", "static-8m": "8米静止",
    "spin-5m": "5米匀速旋转", "variable-spin-5m": "5米变速旋转",
    "self-diagonal-5m": "5米自身斜移", "both-moving-5m": "5米双方移动",
    "random-reversal-5m": "5米随机折返",
}


def read(file):
    return json.loads(file.read_text(encoding="utf-8-sig"))


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def plotting():
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.font_manager import FontProperties
    font = Path("C:/Windows/Fonts/simsun.ttc")
    plt.rcParams.update({"font.family": FontProperties(fname=str(font)).get_name(),
        "axes.unicode_minus": False, "font.size": 9, "axes.titlesize": 11,
        "figure.facecolor": "white", "axes.spines.top": False, "axes.spines.right": False})
    return plt


def comparisons(directory, plt, excluded=()):
    from matplotlib.backends.backend_pdf import PdfPages
    output = directory / "figures"
    output.mkdir(exist_ok=True)
    entries = []
    combined = output / "各候选逐场景命中与配对区间.pdf"
    with PdfPages(combined) as pdf:
        for file in sorted(directory.glob("*/comparison.json")):
            if file.parent.name in excluded:
                continue
            data = read(file)
            if data.get("schema") != "whuga-campaign-comparison-v2":
                continue
            protocol = read(file.parent / "protocol.json")
            expected = protocol["runs"] * len(protocol["variants"]) * len(protocol["scenes"])
            if data["validatedRuns"] != expected:
                raise ValueError("Do not graph an incomplete registered campaign: " + str(file))
            rows = [(c, r) for c in data["comparisons"] for r in c["totals"]]
            for page, start in enumerate(range(0, len(rows), 14), 1):
                chosen = rows[start:start + 14]
                fig, (left, right) = plt.subplots(1, 2, figsize=(11.69, 8.27), sharey=True,
                    gridspec_kw={"width_ratios": [1, 1.15]})
                labels, errors = [], []
                for y, (candidate, row) in enumerate(chosen):
                    before, after = row["beforeRate"] * 100, row["afterRate"] * 100
                    difference = row["difference"] * 100
                    interval = row.get("interval", [None, None])
                    has_interval = len(interval) == 2 and all(v is not None for v in interval)
                    lo, hi = [v * 100 for v in interval] if has_interval else (difference, difference)
                    labels.append(SCENES.get(row["scene"], row["scene"]) + " | " + candidate["candidate"])
                    left.plot([before, after], [y, y], color="#b5bcc4", linewidth=1.2)
                    left.scatter([before], [y], color="#536b88", s=27, label="本批基线" if y == 0 else None, zorder=3)
                    left.scatter([after], [y], color="#e38535", s=27, label="候选" if y == 0 else None, zorder=4)
                    color = "#187f68" if difference >= 0 else "#c15f35"
                    if has_interval:
                        right.errorbar(difference, y, xerr=[[max(0., difference - lo)], [max(0., hi - difference)]],
                            fmt="o", color=color, capsize=3, markersize=4)
                    else:
                        right.scatter([difference], [y], color=color, s=20)
                    errors += [lo, hi]
                    interval_text = f"[{lo:+.2f}, {hi:+.2f}]" if has_interval else "区间未估（不足2轮）"
                    right.annotate(f"{difference:+.2f} " + interval_text, (1.02, y),
                        xycoords=("axes fraction", "data"), va="center", fontsize=8)
                left.set_yticks(range(len(chosen)), labels=labels)
                left.set_ylim(len(chosen) - .5, -.5)
                left.set_xlim(-2, 102)
                left.set_xlabel("实际命中率（%）；每个场景按本批发弹合计")
                left.set_title("命中率")
                handles, legend_labels = left.get_legend_handles_labels()
                fig.legend(handles, legend_labels, loc="upper center", bbox_to_anchor=(.5, .95), ncol=2, frameon=False, fontsize=9)
                right.axvline(0, color="#75808c", linewidth=.8, linestyle="--")
                margin = max(2., (max(errors) - min(errors)) * .12)
                right.set_xlim(min(errors) - margin, max(errors) + margin)
                right.set_xlabel("候选减基线（百分点）")
                right.set_title("整轮配对区间；单轮只列点估计")
                for ax in (left, right):
                    ax.grid(axis="x", alpha=.2)
                confidence = data.get("confidence", .95) * 100
                fig.suptitle(f"{file.parent.name} | {data.get('split')} | 本批{data['totalEmissions']}发 | 区间{confidence:.3g}%", fontsize=12, y=.97)
                fig.text(.03, .03, "主筛/保护/参数探索/时钟检查分别解释；多候选按本批校正。单轮不估区间，2轮压力只作探索。", fontsize=8)
                fig.subplots_adjust(left=.27, right=.83, top=.89, bottom=.12, wspace=.32)
                target = output / f"{file.parent.name}-{page:02d}.png"
                fig.savefig(target, dpi=165)
                pdf.savefig(fig)
                plt.close(fig)
                entries.append({"kind": "paired-comparison", "file": str(target.relative_to(directory)),
                    "source": str(file.relative_to(directory)), "sourceSha256": sha(file), "page": page,
                    "confidence": data.get("confidence"), "sha256": sha(target)})
    return combined, entries


def uv_trace(directory, file, plt):
    """CSV contract: run,time,estimatedTurnRateRadS,radius1M,radius2M,referenceErrorRad."""
    with file.open(encoding="utf-8-sig", newline="") as f:
        rows = list(csv.DictReader(f))
    required = {"run", "time", "estimatedTurnRateRadS", "radius1M", "radius2M", "referenceErrorRad"}
    if not rows or not required.issubset(rows[0]):
        raise ValueError("Missing UV trace columns: " + str(required))
    runs = list(dict.fromkeys(row["run"] for row in rows))
    fig, axes = plt.subplots(3, 1, figsize=(11.69, 8.27), sharex=True)
    colors = ["#536b88", "#e38535"]
    number = lambda row, field: float(row[field]) if row[field] else math.nan
    for i, run in enumerate(runs):
        selected = [r for r in rows if r["run"] == run]
        color = colors[i % len(colors)]
        label = "旧位姿域" if run.endswith("-baseline") else "UV像素域" if run.endswith("-uv") else run
        def series(field, scale=1.):
            times, values, previous = [], [], None
            for row in selected:
                time = number(row, "time")
                # Archived fixed stream captures every 4/60s. Missing planning
                # outputs are absent rows: break rather than draw across them.
                if previous is not None and time - previous > .1000001:
                    times.append(math.nan)
                    values.append(math.nan)
                times.append(time)
                values.append(number(row, field) * scale)
                previous = time
            return times, values
        axes[0].plot(*series("estimatedTurnRateRadS"), color=color, label=label, linewidth=1)
        axes[1].plot(*series("radius1M"), color=color, linewidth=1, label=label + " 半径1")
        axes[1].plot(*series("radius2M"), color=color, linewidth=1, linestyle="--", label=label + " 半径2")
        axes[2].plot(*series("referenceErrorRad", 180 / math.pi), color=color, linewidth=1, label=label)
    axes[0].set_ylabel("估计转速绝对值（rad/s）")
    axes[1].set_ylabel("估计半径（米）")
    axes[2].set_ylabel("参考角误差（度）")
    axes[2].set_xlabel("已记录的预测参考时刻（秒，planningTime）")
    axes[0].legend(fontsize=8)
    axes[1].legend(fontsize=8, ncol=4, loc="upper center", bbox_to_anchor=(.5, 1.08), framealpha=.9)
    for ax in axes:
        ax.grid(alpha=.2)
    axes[1].axhline(.12, color="#a1a8b0", linestyle=":", linewidth=.8)
    axes[1].axhline(.40, color="#a1a8b0", linestyle=":", linewidth=.8)
    fig.suptitle("UV自身前后移动回退例：复用uv-fixed seed403003，新增发弹0", fontsize=13, y=.97)
    fig.text(.035, .03, "旧版转速原值仅43帧、UV778帧，空缺未补；参考误差由独立评分端同刻计算，不返回算法。此例不代表整批平均，新增发弹0。", fontsize=8)
    fig.tight_layout(rect=(.02, .05, .98, .94))
    output = directory / "figures"
    target = output / "UV前后移动回退时间曲线.png"
    pdf = output / "UV前后移动回退时间曲线.pdf"
    fig.savefig(target, dpi=165)
    fig.savefig(pdf)
    plt.close(fig)
    return {"kind": "saved-UV-regression-trace", "file": str(target.relative_to(directory)),
        "pdf": str(pdf.relative_to(directory)), "source": str(file.relative_to(directory)), "sourceSha256": sha(file),
        "rows": len(rows), "newProjectiles": 0, "sha256": sha(target)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--directory", type=Path, default=STAGE)
    parser.add_argument("--curve-data", type=Path)
    parser.add_argument("--exclude", default="", help="Comma-separated campaign directory names; final figures should omit this option.")
    args = parser.parse_args()
    directory = args.directory.resolve()
    plt = plotting()
    pdf, figures = comparisons(directory, plt, set(filter(None, args.exclude.split(","))))
    if args.curve_data:
        figures.append(uv_trace(directory, args.curve_data.resolve(), plt))
    manifest = {"schema": "whuga-continuation-figures-v1", "comparisonPdf": str(pdf.relative_to(directory)),
        "figures": figures, "generatorSha256": sha(Path(__file__)),
        "meaning": "All graphics reuse saved comparisons/trace. No worker, simulator, projectile or benchmark execution."}
    (directory / "图表索引.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"comparisonPages": sum(e["kind"] == "paired-comparison" for e in figures), "graphics": len(figures), "newProjectiles": 0}))


if __name__ == "__main__":
    main()
