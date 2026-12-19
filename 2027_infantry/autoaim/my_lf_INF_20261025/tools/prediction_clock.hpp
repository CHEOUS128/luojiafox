#pragma once
#include <chrono>
#include <cmath>
#include <optional>
namespace tools {
// A1 capture -> explicit decision time -> configured actuator delay, exactly once.
inline std::optional<std::chrono::steady_clock::time_point> prediction_time(
    std::chrono::steady_clock::time_point capture,
    std::chrono::steady_clock::time_point decision,double delay_seconds) {
  const double age=std::chrono::duration<double>(decision-capture).count();
  if(!std::isfinite(delay_seconds)||delay_seconds<0||delay_seconds>1||age<0||age>.2)return {};
  return decision+std::chrono::duration_cast<std::chrono::steady_clock::duration>(
    std::chrono::duration<double>(delay_seconds));
}
}
