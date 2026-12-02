"""Check patch/source contracts and environment; never apply to original tree."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
GAME = HERE.parents[2]
REPO = GAME.parent
SOURCE = REPO / "autoaim/my_lf_INF_20261025"
CANDIDATE = HERE / "candidate/autoaim/my_lf_INF_20261025"
sha = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
manifest = json.loads((HERE / "candidate-manifest.json").read_text(encoding="utf-8"))
checks = []


def check(name, result):
    assert result, name
    checks.append({"name": name, "passed": True})


for row in manifest["files"]:
    check("candidate bytes: " + row["path"], sha(CANDIDATE / row["path"]) == row["candidateSha256"])
    if row["originalSha256"]:
        check("original untouched: " + row["path"], sha(SOURCE / row["path"]) == row["originalSha256"])
    else:
        check("new header not applied to original: " + row["path"], not (SOURCE / row["path"]).exists())
cu = (CANDIDATE / "tasks/auto_aim/yolos/yolov5.cu").read_text(encoding="utf-8")
main = (CANDIDATE / "src/standard_mpc.cpp").read_text(encoding="utf-8")
check("submit stamp only after successful event record", cu.index('cudaEventRecord(mEvents[current_idx]') < cu.index('slot_metadata_.submit(current_idx, stamp)'))
check("wait on exactly previous inference event", 'cudaEventSynchronize(mEvents[prev_idx])' in cu)
check("stamp from exactly previous completed slot", 'result.stamp = slot_metadata_.take(prev_idx);' in cu)
check("image and debug ID from same previous slot", 'decoded, mFrameBuf_[prev_idx], mFrameCountBuf_[prev_idx]' in cu)
check("completed empty observation distinguished from warmup", 'result.completed = true;' in cu and 'if (!result.completed || !result.stamp)' in cu)
check("current frame counter not inferred as previous source ID", 'frame_count - 1);' not in cu)
check("Solver receives capture pose", 'solver.set_R_gimbal2world(detection->stamp.pose_at_capture);' in main)
check("Tracker receives capture timestamp", 'tracker.track(detection->armors, detection->stamp.capture_time);' in main)
check("main no longer tracks new timestamp against old image", 'tracker.track(armors, frame_start)' not in main)
check("monotonic capture ID independent of FPS counter", 'std::uint64_t capture_frame_id = 0;' in main and '++capture_frame_id, frame_start, gimbal_q' in main)
patch = HERE / "A1-frame-slot-candidate.patch"
process = subprocess.run(["git", "apply", "--check", "--ignore-space-change", str(patch)], cwd=REPO,
    capture_output=True, text=True, encoding="utf-8", errors="replace")
check("git apply check without applying", process.returncode == 0)
cpu_file = HERE / "slot-contract-result.json"
cpu = json.loads(cpu_file.read_text(encoding="utf-8-sig")) if cpu_file.exists() else None
check("actual metadata header CPU test passed", cpu is not None and cpu.get("passed") is True)
nvcc = shutil.which("nvcc")
cuda_root = Path("C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA")
sdk_roots = [Path("C:/Program Files/NVIDIA GPU Computing Toolkit"), Path("C:/Users/CH/Downloads/TensorRT")]
trt_headers = [str(p) for root in sdk_roots if root.exists() for p in root.rglob("NvInfer.h")]
opencv = Path("C:/Users/CH/Downloads/opencv/build")
environment = {"platform": "Windows", "nvccOnPath": nvcc,
    "cudaToolkitRootExists": cuda_root.exists(), "tensorRtHeadersInCheckedSdkRoots": trt_headers,
    "checkedSdkRoots": [str(p) for p in sdk_roots], "opencvWindowsPackageExists": opencv.exists(),
    "originalCMakeRequires": ["CUDA", "TensorRT", "OpenCV CUDA components", "Linux IO/serial dependencies"],
    "fullEntryBuildAttempted": False,
    "reason": "The checked maintenance environment has no nvcc on PATH / usable CUDA+TensorRT toolchain. CPU header compilation is not the full yolov5.cu/standard_mpc build. No SDK installation or device operation performed."}
result = {"schema": "whuga-a1-candidate-verification-v1", "passed": True, "checks": len(checks),
    "results": checks, "patchSha256": sha(patch), "cpuContract": cpu, "environment": environment,
    "originalSourcesUnmodified": True, "fullCudaEntryCompiled": False, "fullEntryRuntimePassed": False,
    "limitations": ["Header/slot CPU contract and source integration checks only", "No actual CUDA result ordering/error behavior validation", "No image+pose original-entry replay", "No projectile emissions or hit-rate claim"]}
(HERE / "candidate-verification.json").write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
print(json.dumps({"passed": True, "sourceChecks": len(checks), "cpuChecks": cpu["checks"], "originalUntouched": True, "fullCudaEntryCompiled": False}))
