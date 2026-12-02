#pragma once
#include <cmath>
namespace whuga::research {
struct MeasurementConfig {
  bool scaled = false;
  double positionSigmaMetres = .05;
  double yawSigmaDegrees = 5.;
};
inline thread_local MeasurementConfig measurement_config;
inline double measurement_position_sigma() {
  return measurement_config.scaled ? measurement_config.positionSigmaMetres : .005;
}
inline double measurement_yaw_sigma() {
  return (measurement_config.scaled ? measurement_config.yawSigmaDegrees : 1.) *
    3.14159265358979323846 / 180.;
}
inline bool valid_measurement_config() {
  const auto & c = measurement_config;
  return std::isfinite(c.positionSigmaMetres) && c.positionSigmaMetres >= .00001 && c.positionSigmaMetres <= 1. &&
    std::isfinite(c.yawSigmaDegrees) && c.yawSigmaDegrees >= .01 && c.yawSigmaDegrees <= 45.;
}
}
