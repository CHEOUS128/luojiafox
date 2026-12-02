"""Generate a stamped-detection candidate without editing original sources."""
from pathlib import Path
import difflib
import hashlib
import json

HERE = Path(__file__).resolve().parent
GAME = HERE.parents[2]
REPO = GAME.parent
SOURCE = REPO / "autoaim/my_lf_INF_20261025"
DEST = HERE / "candidate/autoaim/my_lf_INF_20261025"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError("Owning source changed; expected exactly one: " + old[:120])
    return text.replace(old, new, 1)


names = ["src/standard_mpc.cpp", "tasks/auto_aim/yolo.hpp", "tasks/auto_aim/yolo.cpp",
         "tasks/auto_aim/yolos/yolov5.hpp", "tasks/auto_aim/yolos/yolov5.cu"]
original = {name: (SOURCE / name).read_bytes() for name in names}
changed = {name: data.decode("utf-8-sig").replace("\r\n", "\n") for name, data in original.items()}

changed["tools/detection_slot_metadata.hpp"] = '''#pragma once
#include <array>
#include <optional>
#include <cstddef>
#include <utility>

namespace tools {
// Metadata must be submitted only after the matching inference/event submit
// succeeds. A rejected input does not consume a slot or invent a timestamp.
template<class Stamp>
class DetectionSlotMetadata {
 public:
  void submit(std::size_t slot, std::optional<Stamp> stamp) {
    stamps_.at(slot) = std::move(stamp);
  }
  std::optional<Stamp> take(std::size_t slot) {
    auto stamp = std::move(stamps_.at(slot));
    stamps_.at(slot).reset();
    return stamp;
  }
  void reset() { for (auto& stamp : stamps_) stamp.reset(); }
 private:
  std::array<std::optional<Stamp>, 2> stamps_{};
};
}  // namespace tools
'''
changed["tasks/auto_aim/detection_frame.hpp"] = '''#pragma once
#include <chrono>
#include <cstdint>
#include <list>
#include <Eigen/Geometry>
#include "tasks/auto_aim/armor.hpp"

namespace auto_aim {
// Existing capture time and existing orientation only. No observer translation,
// odometry, target identity, target state or future input is introduced.
struct FrameStamp {
  std::uint64_t frame_id;
  std::chrono::steady_clock::time_point capture_time;
  Eigen::Quaterniond pose_at_capture;
};
struct StampedArmors {
  FrameStamp stamp;
  std::list<Armor> armors;  // empty is still a completed observed frame
};
}  // namespace auto_aim
'''

p = "tasks/auto_aim/yolos/yolov5.hpp"
changed[p] = replace_once(changed[p], '#include "tasks/auto_aim/armor.hpp"', '#include "tasks/auto_aim/armor.hpp"\n#include "tasks/auto_aim/detection_frame.hpp"\n#include "tools/detection_slot_metadata.hpp"')
changed[p] = replace_once(changed[p], '  std::list<Armor> detect(const cv::Mat & raw_img, int frame_count);', '''  std::list<Armor> detect(const cv::Mat & raw_img, int frame_count);
  std::optional<StampedArmors> detect_stamped(const cv::Mat& raw_img, const FrameStamp& stamp);''')
changed[p] = replace_once(changed[p], 'private:\n  std::list<Armor> buildArmorsFromDecoded(', '''private:
  struct DetectionRun {
    std::list<Armor> armors;
    std::optional<FrameStamp> stamp;
    bool completed = false;
  };
  DetectionRun detect_impl(const cv::Mat& raw_img, int frame_count,
                           const std::optional<FrameStamp>& stamp);
  tools::DetectionSlotMetadata<FrameStamp> slot_metadata_;
  int mFrameCountBuf_[2] = {-1, -1};
  std::list<Armor> buildArmorsFromDecoded(''')

p = "tasks/auto_aim/yolos/yolov5.cu"
start = changed[p].index('std::list<Armor> YOLOV5::detect(')
end = changed[p].index('float YOLOV5::iouRect', start)
body = changed[p][start:end]
body = replace_once(body, 'std::list<Armor> YOLOV5::detect(const cv::Mat & raw_img, int frame_count)', '''std::list<Armor> YOLOV5::detect(const cv::Mat& raw_img, int frame_count)
{
  return detect_impl(raw_img, frame_count, std::nullopt).armors;
}

std::optional<StampedArmors> YOLOV5::detect_stamped(const cv::Mat& raw_img, const FrameStamp& stamp)
{
  // Debug frame label is bounded independently of the monotonic 64-bit frame ID.
  const int label = stamp.frame_id <= 2147483647ULL ? static_cast<int>(stamp.frame_id) : -1;
  auto result = detect_impl(raw_img, label, stamp);
  if (!result.completed || !result.stamp) return std::nullopt;
  return StampedArmors{*result.stamp, std::move(result.armors)};
}

YOLOV5::DetectionRun YOLOV5::detect_impl(
  const cv::Mat& raw_img, int frame_count, const std::optional<FrameStamp>& stamp)''')
body = replace_once(body, '  CHECK_CUDA(cudaEventRecord(mEvents[current_idx], current_stream));', '''  CHECK_CUDA(cudaEventRecord(mEvents[current_idx], current_stream));
  // Commit metadata to exactly the accepted image/inference slot, never by
  // frame_count-1. Failed or skipped submissions above do not advance a stamp.
  slot_metadata_.submit(current_idx, stamp);
  mFrameCountBuf_[current_idx] = frame_count;''')
body = replace_once(body, '  std::list<Armor> armors;', '  DetectionRun result;')
body = replace_once(body, '    armors = buildArmorsFromDecoded(decoded, mFrameBuf_[prev_idx], frame_count - 1);', '''    result.armors = buildArmorsFromDecoded(
      decoded, mFrameBuf_[prev_idx], mFrameCountBuf_[prev_idx]);
    result.stamp = slot_metadata_.take(prev_idx);
    result.completed = true;''')
body = replace_once(body, '      draw_detections(mFrameBuf_[prev_idx], armors, frame_count - 1);', '      draw_detections(mFrameBuf_[prev_idx], result.armors, mFrameCountBuf_[prev_idx]);')
body = replace_once(body, '  return armors;', '  return result;')
changed[p] = changed[p][:start] + body + changed[p][end:]

p = "tasks/auto_aim/yolo.hpp"
changed[p] = replace_once(changed[p], '#include "armor.hpp"', '#include "armor.hpp"\n#include "detection_frame.hpp"\n#include <optional>')
changed[p] = replace_once(changed[p], '  std::list<Armor> detect(const cv::Mat & raw_img, int frame_count);', '''  std::list<Armor> detect(const cv::Mat & raw_img, int frame_count);
  std::optional<StampedArmors> detect_stamped(const cv::Mat& raw_img, const FrameStamp& stamp);''')

p = "tasks/auto_aim/yolo.cpp"
changed[p] = replace_once(changed[p], '}  // namespace auto_aim', '''std::optional<StampedArmors> YOLO::detect_stamped(const cv::Mat& raw_img, const FrameStamp& stamp)
{
  if (yolo_type_ == "yolov5") return yolov5_->detect_stamped(raw_img, stamp);
  return std::nullopt;  // unsupported backend is not an observed empty frame
}
}  // namespace auto_aim''')

p = "src/standard_mpc.cpp"
changed[p] = replace_once(changed[p], '#include <chrono>', '#include <chrono>\n#include <cstdint>')
changed[p] = replace_once(changed[p], '    int frame_count = 0;', '    int frame_count = 0;\n    std::uint64_t capture_frame_id = 0;  // independent of the FPS counter')
changed[p] = replace_once(changed[p], '        solver.set_R_gimbal2world(gimbal_q);', '        // The Solver orientation is set from the completed detection slot below.')
changed[p] = replace_once(changed[p], '''        auto armors = yolo.detect(img, 0);
        auto targets = tracker.track(armors, frame_start);

        std::optional<auto_aim::Target> target = std::nullopt;
        if (!targets.empty()) {
            target = targets.front();
        }''', '''        const auto detection = yolo.detect_stamped(
            img, auto_aim::FrameStamp{++capture_frame_id, frame_start, gimbal_q});
        std::optional<auto_aim::Target> target = std::nullopt;
        if (detection) {
            // All three originate from the same completed GPU/image slot.
            // No current-frame pose or inferred frame_count-1 is substituted.
            solver.set_R_gimbal2world(detection->stamp.pose_at_capture);
            auto targets = tracker.track(detection->armors, detection->stamp.capture_time);
            if (!targets.empty()) target = targets.front();
        }
        // Warmup or failed submission has no completed observation. It is not
        // passed to Tracker as a fake empty frame at the current timestamp.''')

patch = []
manifest = {"schema": "whuga-a1-frame-slot-candidate-v1", "appliedToOriginal": False, "files": [],
    "scope": "Original UA observation frame binding only; no new sensor or state input.",
    "fullCudaEntryCompiled": False, "status": "candidate-not-runtime-accepted"}
for name, new in changed.items():
    before = original.get(name, b"")
    before_text = before.decode("utf-8-sig").replace("\r\n", "\n")
    target = DEST / name
    target.parent.mkdir(parents=True, exist_ok=True)
    after = new.encode("utf-8")
    target.write_bytes(after)
    prefix = "autoaim/my_lf_INF_20261025/" + name
    for line in difflib.unified_diff(before_text.splitlines(keepends=True), new.splitlines(keepends=True),
        fromfile="a/" + prefix if before else "/dev/null", tofile="b/" + prefix):
        patch.append(line if line.endswith("\n") else line + "\n\\ No newline at end of file\n")
    manifest["files"].append({"path": name, "originalSha256": sha(before) if before else None,
        "candidateSha256": sha(after), "new": not bool(before)})
HERE.mkdir(parents=True, exist_ok=True)
(HERE / "A1-frame-slot-candidate.patch").write_text("".join(patch), encoding="utf-8", newline="\n")
(HERE / "candidate-manifest.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
for name, before in original.items():
    assert (SOURCE / name).read_bytes() == before, "Original source was modified"
print(json.dumps({"candidateFiles": len(changed), "originalUntouched": True, "patch": str(HERE / "A1-frame-slot-candidate.patch")}, ensure_ascii=True))
