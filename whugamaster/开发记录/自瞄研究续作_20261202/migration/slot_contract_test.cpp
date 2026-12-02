#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <tuple>
#include "tools/detection_slot_metadata.hpp"
#include "tasks/auto_aim/detection_frame.hpp"

namespace {
int checks = 0;
void check(bool passed) {
  ++checks;
  if (!passed) throw std::runtime_error("slot contract check " + std::to_string(checks));
}
using Stamp = auto_aim::FrameStamp;
Stamp make_stamp(std::uint64_t id, long long nanos) {
  return {id, std::chrono::steady_clock::time_point(std::chrono::nanoseconds(nanos)),
          Eigen::Quaterniond(Eigen::AngleAxisd(.003 * id, Eigen::Vector3d::UnitZ()))};
}
bool same(const Stamp& a, const Stamp& b) {
  return a.frame_id == b.frame_id && a.capture_time == b.capture_time &&
    (a.pose_at_capture.coeffs() - b.pose_at_capture.coeffs()).norm() == 0;
}
}

int main() {
  try {
    tools::DetectionSlotMetadata<Stamp> slots;
    check(!slots.take(0)); check(!slots.take(1));
    auto value = make_stamp(1, 17000000);
    slots.submit(0, value);
    value.frame_id = 999;
    auto copy = slots.take(0);
    check(copy && copy->frame_id == 1);  // value copied, not a pointer to current input
    check(!slots.take(0));
    int current = 0, accepted = 0, rejected = 0, observed_empty = 0, wrong_current_pose_cases = 0;
    std::optional<Stamp> preceding;
    long long nanos = 0;
    for (std::uint64_t id = 1; id <= 2000; ++id) {
      nanos += 3000000 + static_cast<long long>((id * 17) % 43000000);
      const auto stamp = make_stamp(id, nanos);
      // Empty input, rejected submit or enqueue failure must not shift slots.
      // The CUDA owning function calls submit only after successful event record.
      if (id % 11 == 0 || id % 17 == 0) { ++rejected; continue; }
      slots.submit(current, stamp);
      const auto completed = slots.take(1 - current);
      if (preceding) {
        check(completed.has_value()); check(same(*completed, *preceding));
        check(completed->capture_time < stamp.capture_time);
        check(completed->frame_id < stamp.frame_id);
        check(!same(*completed, stamp)); ++wrong_current_pose_cases;
        // A valid completed result with zero armors still owns the old stamp.
        if (id % 7 == 0) { check(completed->frame_id == preceding->frame_id); ++observed_empty; }
      } else check(!completed);
      preceding = stamp; current = 1 - current; ++accepted;
    }
    // Mixing a legacy un-stamped caller must erase old metadata, not relabel it.
    slots.submit(0, make_stamp(7777, nanos + 1));
    slots.submit(0, std::nullopt); check(!slots.take(0));
    slots.submit(0, make_stamp(8888, nanos + 2));
    slots.submit(1, make_stamp(9999, nanos + 3));
    slots.reset(); check(!slots.take(0)); check(!slots.take(1));
    bool bounds_rejected = false;
    try { slots.submit(2, std::nullopt); } catch (const std::out_of_range&) { bounds_rejected = true; }
    check(bounds_rejected);
    std::cout << "{\"schema\":\"whuga-a1-slot-cpu-contract-v1\",\"passed\":true,\"checks\":" << checks
      << ",\"attempts\":2000,\"accepted\":" << accepted << ",\"rejectedBeforeSubmit\":" << rejected
      << ",\"completedEmptyObservations\":" << observed_empty << ",\"wrongCurrentStampNegativeCases\":" << wrong_current_pose_cases
      << ",\"fullCudaEntryCompiled\":false,\"scope\":\"Actual candidate metadata header with original FrameStamp type; simulated slot completions only, no CUDA inference, images or projectile emissions.\"}\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
  }
}
