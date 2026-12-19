"""Independent, standard-library audit of existing-shot derived evidence only."""
import csv
import gzip
import hashlib
import json
import math
from pathlib import Path
import sys
import zipfile

sys.stdout.reconfigure(encoding="utf-8")
root = Path(__file__).resolve().parents[1] / "开发记录" / "命中参考_20261129"
out = root / "offline-reference"
read_json = lambda p: json.loads(p.read_text(encoding="utf-8-sig"))
hashof = lambda b: hashlib.sha256(b).hexdigest()
manifest = read_json(out / "manifest.json")
file_checks = 0
for entry in manifest["files"]:
    assert hashof((out / entry["file"]).read_bytes()) == entry["sha256"]
    file_checks += 1
with gzip.open(out / "reference-shots.jsonl.gz", "rt", encoding="utf-8-sig") as f:
    derived = [json.loads(line) for line in f]
with (out / "reference-shots.csv").open(encoding="utf-8-sig", newline="") as f:
    csv_rows = list(csv.DictReader(f))
assert len(derived) == len(csv_rows) == 24700
original = {}
for source in manifest["sources"]:
    data = (out / source["source"]).resolve().read_bytes()
    assert hashof(data) == source["compressedSha256"]
    uncompressed = gzip.decompress(data)
    assert hashof(uncompressed) == source["uncompressedSha256"]
    original[source["id"]] = uncompressed.decode("utf-8-sig").splitlines()
probability_checked = finite_rows = unknown = 0
original_nonnull = derived_nonnull = 0
max_error = 0.0
for row, csv_row in zip(derived, csv_rows):
    line = original[row["dataset"]][row["sourceRow"] - 1]
    old = json.loads(line)
    quality = old.get("quality") or {}
    assert hashof(line.encode()) == row["sourceRowSha256"]
    assert old["hit"] == row["hit"]
    assert old["shotTime"] == row["shotTime"]
    assert row["recordedProbabilityPresent"] == ("probability" in quality)
    assert row["recordedProbability"] == quality.get("probability")
    expected_probability = "" if quality.get("probability") is None else str(quality["probability"])
    assert csv_row["recordedProbability"] == expected_probability
    probability_checked += 1
    original_nonnull += quality.get("probability") is not None
    derived_nonnull += row["recordedProbability"] is not None
    if row["rawReferenceScore"] is None:
        unknown += 1
        assert csv_row["rawReferenceScore"] == ""
        continue
    f = quality["features"]
    e = max(0.0, math.hypot(f[1], f[2]) - 0.05) / 0.95
    m = f[6]
    phi = abs(f[7]) * (old["output"]["flightTime"] + f[3])
    expected = 1 / (1 + 0.5 * e * e + 0.02 * m * m + 0.4 * phi * phi)
    error = abs(expected - row["rawReferenceScore"])
    assert error < 1e-12
    max_error = max(max_error, error)
    finite_rows += 1
    assert abs(float(csv_row["rawReferenceScore"]) - expected) < 1e-12
assert finite_rows == 22793 and unknown == 1907
archive = root / "historical-ablation-1200"
archive_manifest = read_json(archive / "manifest.json")
for entry in archive_manifest["files"]:
    assert hashof((archive / entry["file"]).read_bytes()) == entry["sha256"]
    file_checks += 1
figure_manifest_path = out / "figures" / "manifest.json"
figure_checks = 0
if figure_manifest_path.exists():
    for entry in read_json(figure_manifest_path)["files"]:
        assert hashof((figure_manifest_path.parent / entry["file"]).read_bytes()) == entry["sha256"]
        file_checks += 1
        figure_checks += 1
zip_path = root / "historical-ablation-originals.zip"
with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for p in sorted(archive.rglob("*")):
        if p.is_file():
            z.write(p, p.relative_to(root).as_posix())
with zipfile.ZipFile(zip_path) as z:
    assert z.testzip() is None
ablation = read_json(archive / "summary.json")
audit = {
    "schema": "whuga-reference-independent-audit-v1",
    "allRows": len(derived),
    "finiteReferenceRows": finite_rows,
    "unknownRows": unknown,
    "independentPythonFormulaMaxDifference": max_error,
    "originalProbabilityRowsChecked": probability_checked,
    "originalNonNullProbabilityRows": original_nonnull,
    "derivedRecordedNonNullProbabilityRows": derived_nonnull,
    "probabilityFieldsChanged": 0,
    "sourceCompressedAndUncompressedHashesChecked": len(manifest["sources"]),
    "generatedAndArchivedFilesHashChecked": file_checks,
    "figureFilesHashChecked": figure_checks,
    "historicalAblationRows": 1200,
    "historicalAblationPriorRecordComparison": ablation["accounting"],
    "historicalZip": {
        "file": zip_path.name,
        "bytes": zip_path.stat().st_size,
        "sha256": hashof(zip_path.read_bytes()),
        "crcPassed": True,
    },
    "verifier": {
        "file": "../../tests/VerifyReferenceEvidence.py",
        "sha256": hashof(Path(__file__).read_bytes()),
    },
    "newProjectilesEmitted": 0,
    "trainingRuns": 0,
}
(root / "独立复算核验.json").write_text(
    json.dumps(audit, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
)
print(json.dumps(audit, ensure_ascii=False, indent=2))
print("MAIN_CONDITIONS")
for group in read_json(out / "condition-summary.json"):
    if group["dataset"] == "main-10000":
        keys = ["scene", "shooterMotion", "distance", "targetRole", "shots", "hits",
                "actualHitRate", "validReferenceRows", "validReferenceHits",
                "actualHitRateAmongValid", "unknownReferenceRows",
                "meanReference", "medianReference", "middleFiveToNinetyFiveFraction"]
        print(json.dumps({key: group[key] for key in keys}, ensure_ascii=False))
