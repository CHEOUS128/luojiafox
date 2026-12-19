#pragma once
#include <algorithm>
#include <cmath>

namespace whuga {
// Bounded CV-process adaptation; no world truth, scenario phase or period input.
struct AdaptiveConfig {
  bool enabled = false;
  bool motion_gate = false;
  double maximum = 16, gain = 2, attack = .025, recovery = .2;
};
inline AdaptiveConfig adaptive_config;
inline double motion_position_gate(double existing, double speed, double angular_speed, double dt) {
  if (!adaptive_config.motion_gate) return existing;
  if (!std::isfinite(speed) || speed < 0 || !std::isfinite(angular_speed) || !std::isfinite(dt) || dt <= 0) return existing;
  return std::max(existing,std::min(.6,.12+(2*speed+.4*std::abs(angular_speed))*std::min(dt,.35)));
}
inline double adapt_process_scale(double current, double nis, int dimensions, double dt) {
  if (!adaptive_config.enabled) return 1;
  if (!std::isfinite(dt) || dt <= 0 || dt > .35) return 1;
  if (!std::isfinite(nis) || dimensions <= 0) return current;
  const double wanted = std::clamp(1 + adaptive_config.gain * std::max(0., nis / dimensions - 1.),
                                 1., adaptive_config.maximum);
  const double tau = wanted > current ? adaptive_config.attack : adaptive_config.recovery;
  return std::clamp(current + (wanted - current) * -std::expm1(-dt / tau), 1., adaptive_config.maximum);
}
}
