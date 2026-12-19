#pragma once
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
