#pragma once
// Opt-in geometry experiment diagnostics. No new sensor inputs or truth.
#include <chrono>
#include <array>
#include <vector>
#include <opencv2/calib3d.hpp>
#include "tasks/auto_aim/armor.hpp"

namespace whuga::research {
inline bool use_sqpnp = false;
struct SolverFrameStats {
  int pnpCalls=0, fallbackCalls=0, yawCalls=0, solverCalls=0;
  double pnpMs=0, yawMs=0, solverMs=0;
  std::vector<std::array<double,4>> pnpPoses;
};
inline thread_local SolverFrameStats solver_frame_stats;
inline void begin_solver_frame() {solver_frame_stats={};}
inline int pnp_method() {return use_sqpnp ? cv::SOLVEPNP_SQPNP : cv::SOLVEPNP_IPPE;}
inline void record_pnp_pose(const auto_aim::Armor & armor) {
  solver_frame_stats.pnpPoses.push_back({armor.xyz_in_world.x(),armor.xyz_in_world.y(),
    armor.xyz_in_world.z(),armor.ypr_in_world[0]});
}
struct SolverStageTimer {
  double & sum;
  std::chrono::steady_clock::time_point start=std::chrono::steady_clock::now();
  SolverStageTimer(double & value,int & count):sum(value) {++count;}
  ~SolverStageTimer() {
    sum+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
  }
};
}
