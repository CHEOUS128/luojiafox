#pragma once
// Research-only timing experiment. The evaluator is an estimated fixed board
// propagated by Target, never an engine position or a future observation.
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include "tools/trajectory.hpp"

namespace whuga::research {
inline constexpr int kMaxInterceptIterations = 5;
inline constexpr double kInterceptToleranceSeconds = 1e-4;
struct InterceptResult {
  bool converged = false;
  int iterations = 0;
  double seconds = -1;
  double residualSeconds = -1;
  const char* reason = "not_run";
};
// Re-evaluate the same estimated board from the same base state each time.
// Never accumulate predict(t) on an already advanced state.
template<class Evaluate>
InterceptResult solve_intercept(double initial_seconds, double speed, Evaluate evaluate) {
  InterceptResult result;
  if (!std::isfinite(initial_seconds) || initial_seconds <= 0 ||
      !std::isfinite(speed) || speed <= 0) {
    result.reason = "invalid_initial_time";
    return result;
  }
  double seconds = initial_seconds;
  for (int i = 1; i <= kMaxInterceptIterations; ++i) {
    result.iterations = i;
    result.seconds = seconds;
    const auto xyz = evaluate(seconds);
    const double distance = std::hypot(xyz[0], xyz[1]);
    if (!xyz.allFinite() || distance < 1e-6) {
      result.reason = "invalid_estimated_board";
      return result;
    }
    const tools::Trajectory trajectory(speed, distance, xyz[2]);
    if (trajectory.unsolvable || !std::isfinite(trajectory.fly_time) ||
        trajectory.fly_time <= 0) {
      result.reason = "ballistic_unsolvable";
      return result;
    }
    result.residualSeconds = std::abs(trajectory.fly_time - seconds);
    if (result.residualSeconds <= kInterceptToleranceSeconds) {
      result.converged = true;
      result.reason = "converged";
      return result;
    }
    seconds = trajectory.fly_time;
  }
  result.reason = "iteration_limit";
  return result;
}
struct PlannerDiagnostics {
  InterceptResult intercept;
  int interceptBoard = -1;
  int lastAimBoard = -1;
  int referenceBoard = -1;
  double initialFlightSeconds = -1;
  double referenceFlightResidualSeconds = -1;
  std::array<int, 100> referenceBoards{};
  int sampleCount = 0;
};
inline thread_local bool iterative_intercept = false;
inline thread_local PlannerDiagnostics planner_diagnostics;
inline void reset_planner_diagnostics() { planner_diagnostics = {}; }
template<class Target>
int nearest_estimated_board(const Target& target) {
  const auto boards = target.armor_xyza_list();
  double best = std::numeric_limits<double>::infinity();
  int selected = -1;
  for (int i = 0; i < static_cast<int>(boards.size()); ++i) {
    const double distance = boards[i].template head<2>().norm();
    if (distance < best) { best = distance; selected = i; }
  }
  return selected;
}
}
