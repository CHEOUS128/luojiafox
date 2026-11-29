"""Standalone figures from frozen existing-shot replay; no new experiments."""
import gzip
import hashlib
import json
from pathlib import Path
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib import font_manager

sys.stdout.reconfigure(encoding="utf-8")
root = Path(__file__).resolve().parents[1] / "开发记录" / "命中参考_20261129" / "offline-reference"
out = root / "figures"
out.mkdir(exist_ok=True)
font = Path("C:/Windows/Fonts/msyh.ttc")
if font.exists():
    font_manager.fontManager.addfont(str(font))
    plt.rcParams["font.family"] = font_manager.FontProperties(fname=font).get_name()
plt.rcParams.update({"axes.unicode_minus": False, "font.size": 10, "axes.spines.top": False, "axes.spines.right": False})
with gzip.open(root / "reference-shots.jsonl.gz", "rt", encoding="utf-8-sig") as f:
    rows = [json.loads(line) for line in f]
groups = json.loads((root / "condition-summary.json").read_text(encoding="utf-8-sig"))
groups = [g for g in groups if g["dataset"] == "main-10000"]
scene = {"stationary": "目标静止", "fullspeed-reversal": "目标往返", "spin": "目标旋转"}
own = {"stationary": "自己静止", "lateral": "自己横移", "fore-aft": "自己前后", "diagonal": "自己斜向"}
label = lambda r: scene.get(r["scene"], r["scene"]) + " / " + own.get(r["shooterMotion"], r["shooterMotion"]) + " / " + str(r["distance"]) + "m"
key = lambda r: (r["scene"], r["shooterMotion"], r["distance"], r["targetRole"])
selections = []
fig, axes = plt.subplots(5, 2, figsize=(17, 16), sharey=True, constrained_layout=False)
for ax, group in zip(axes.flat, groups):
    candidates = [r for r in rows if r["dataset"] == "main-10000" and key(r) == key(group)]
    first = sorted({(r["seed"], r["runId"]) for r in candidates})[0]
    run = sorted([r for r in candidates if (r["seed"], r["runId"]) == first], key=lambda r: r["shotTime"])
    selections.append({"condition": label(group), "seed": first[0], "runId": first[1], "shots": len(run), "selection": "first sorted seed/run; not selected by score or hits"})
    times = [r["shotTime"] for r in run]
    reference = [float("nan") if r["referencePercent"] is None else r["referencePercent"] for r in run]
    actual_rolling = [100 * sum(r["hit"] for r in run[max(0, i-9):i+1]) / len(run[max(0, i-9):i+1]) for i in range(len(run))]
    ax.plot(times, reference, color="#087fb5", lw=1.6, label="逐发时刻离线 raw reference")
    ax.plot(times, actual_rolling, color="#647885", lw=1.1, ls="--", label="最近10发实际率（描述性）")
    ax.scatter([r["shotTime"] for r in run if r["hit"]], [100] * sum(r["hit"] for r in run), color="#198967", s=8, alpha=.55, label="实际命中")
    ax.scatter([r["shotTime"] for r in run if not r["hit"]], [0] * sum(not r["hit"] for r in run), color="#bd4c60", s=8, alpha=.55, label="实际未命中")
    missing = [r["shotTime"] for r in run if r["rawReferenceScore"] is None]
    ax.scatter(missing, [50] * len(missing), marker="D", color="#8861a6", s=15, label="参考未知")
    ax.set_title(label(group) + " · 种子 " + str(first[0]), loc="left", fontsize=11)
    ax.set_ylim(-5, 105)
    ax.set_yticks([0, 25, 50, 75, 100])
    ax.set_xlim(min(times), max(times))
    ax.grid(alpha=.17)
    ax.set_xlabel("实际发弹时刻 / s")
    ax.set_ylabel("%")
fig.suptitle("每工况首个种子的逐发曲线：复用原有记录，不是本轮新命中收益", fontsize=18, y=.995)
handles, legends = axes.flat[0].get_legend_handles_labels()
fig.legend(handles, legends, loc="upper center", bbox_to_anchor=(.5, .972), ncol=5, frameon=False, fontsize=10)
fig.text(.5, .012, "曲线只连接每秒2发的已有采样点；不补帧，不复原线上平滑。全部种子和未知行仍可在逐发HTML、CSV中查看。", ha="center", fontsize=10)
fig.subplots_adjust(left=.06, right=.985, top=.94, bottom=.05, hspace=.52, wspace=.18)
curve_file = out / "逐发曲线_每工况首个种子.png"
fig.savefig(curve_file, dpi=160, facecolor="white")
plt.close(fig)

fig, ax = plt.subplots(figsize=(17, 8.7))
xs = list(range(len(groups)))
bar_width = .25
ax.bar([x-bar_width for x in xs], [100*g["meanReference"] for g in groups], width=bar_width, color="#087fb5", label="离线参考均值（有效行）")
ax.bar(xs, [100*g["medianReference"] for g in groups], width=bar_width, color="#7bc2d5", label="离线参考中位数（有效行）")
ax.bar([x+bar_width for x in xs], [100*g["actualHitRate"] for g in groups], width=bar_width, color="#e29b59", label="原实际命中率（全部1000发）")
for x, group in zip(xs, groups):
    ax.text(x, max(100*group["meanReference"], 100*group["medianReference"], 100*group["actualHitRate"])+2.5,
            "有效 " + str(group["validReferenceRows"]) + "\n未知 " + str(group["unknownReferenceRows"]), ha="center", fontsize=9)
ax.set_xticks(xs, [label(g).replace(" / ", "\n") for g in groups])
ax.set_ylim(0, 118)
ax.set_yticks([0, 20, 40, 60, 80, 100])
ax.set_ylabel("%")
ax.grid(axis="y", alpha=.18)
ax.set_axisbelow(True)
ax.legend(loc="upper center", bbox_to_anchor=(.5, 1.12), ncol=3, frameon=False)
fig.suptitle("参考显示与原实际命中结果：完整保留分母和未知行", fontsize=18, y=.98)
fig.text(.5, .015, "主数据复用10,000发，实命中6,819发。参考不是校准概率；均值与实际率不要求相等，更不能当作新算法命中收益。", ha="center", fontsize=10)
fig.subplots_adjust(left=.055, right=.99, top=.84, bottom=.19)
comparison_file = out / "参考与实际_全工况分母.png"
fig.savefig(comparison_file, dpi=160, facecolor="white")
plt.close(fig)
selection_file = out / "figure-selection.json"
selection_file.write_text(json.dumps({"selectionRule": "first sorted seed/run in every one of the ten main conditions; no cherry-picking", "runs": selections, "newProjectilesEmitted": 0}, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
hashof = lambda b: hashlib.sha256(b).hexdigest()
manifest = {"schema": "whuga-offline-reference-figures-v1", "kind": "offline derived; no new shots", "sourceRecords": {"file": "../reference-shots.jsonl.gz", "sha256": hashof((root/"reference-shots.jsonl.gz").read_bytes())}, "generator": {"file": "../../../../tests/PlotReferenceEvidence.py", "sha256": hashof(Path(__file__).read_bytes())}, "files": [{"file": p.name, "bytes": p.stat().st_size, "sha256": hashof(p.read_bytes())} for p in [curve_file, comparison_file, selection_file]]}
(out/"manifest.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
print(json.dumps(manifest, ensure_ascii=False, indent=2))
