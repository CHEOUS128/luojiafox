#ifndef AUTO_AIM__TARGET_HPP
#define AUTO_AIM__TARGET_HPP

#include <Eigen/Dense>
#include "game_uv_imm.hpp"
#include <chrono>
#include <optional>
#include <queue>
#include <string>
#include <vector>

#include "tasks/auto_aim/armor.hpp"
#include "tools/extended_kalman_filter.hpp"

namespace auto_aim
{

// 离线仿真用: 覆盖 EKF 的 R/Q 噪声 (默认值 = 生产值, 不影响正常运行)
void set_ekf_tuning(double r_pos, double q_v1, double q_v2);

struct MatchResult
{
  bool valid = false;
  int id = -1;
  double score = 1e9;
  bool phase_jump = false;
};

class Target
{
public:
  ArmorName name;
  ArmorType armor_type;
  ArmorPriority priority;
  bool jumped;
  int last_id;  // debug only

  Target() = default;
  Target(
    const Armor & armor, std::chrono::steady_clock::time_point t, double radius, int armor_num,
    Eigen::VectorXd P0_dig);
  Target(double x, double vyaw, double radius, double h);

  void predict(std::chrono::steady_clock::time_point t);
  void predict(double dt);

  MatchResult match(const Armor & armor) const;
  void use_forecast_only() { uv_forecast_only_=true; }
  std::array<double,2> uv_imm_weights() const { return {{uv_imm_.weights[0],uv_imm_.weights[1]}}; }
  int uv_imm_geometry_resets() const { return uv_imm_.geometryResets; }
  int uv_imm_invalid_branches() const { return uv_imm_.invalidBranches; }
  int uv_imm_all_branches_invalid() const { return uv_imm_.allBranchesInvalid; }
  int uv_imm_turn_rate_constraints() const { return uv_imm_.turnRateConstraints; }
  std::array<bool,2> uv_imm_last_update_valid() const { return uv_imm_.lastUpdateValid; }
  MatchResult uv_match(const Armor & armor) const;
  bool uv_update(const Armor & armor, const MatchResult & match);
  void update(const Armor & armor);
  void update(const Armor & armor, const MatchResult & match);

  Eigen::VectorXd ekf_x() const;
  const tools::ExtendedKalmanFilter & ekf() const;
  double adaptive_q_scale() const { return adaptive_q_scale_; }
  std::vector<Eigen::Vector4d> armor_xyza_list() const;
  // 辅助诊断：线性KF跟踪同一块装甲板 [x,vx,y,vy,z,vz]，不覆盖整车速度。
  Eigen::Vector3d armor_kf_xyz() const;
  Eigen::Vector3d armor_kf_vel() const;

  bool diverged() const;
  bool convergened();

  bool checkinit();

  // 仿真用: 直接设置合成目标的中心位置(x,y)和速度(vx,vy)。
  // 仅用于离线的 planner 仿真台, 不参与真实视觉跟踪。
  void set_center(double x, double y, double vx, double vy);

  void configure_phase_jump_guard(
    bool enable, double score_thresh, double guard_time_s, double dist_R_scale,
    double angle_R_scale);

  bool recent_phase_jump() const;
  double time_since_last_switch() const;

  bool isinit = false;

private:
  double adaptive_q_scale_ = 1;
  whuga::imm::Bank uv_imm_;
  bool uv_forecast_only_ = false;
  int armor_num_ = 4;
  double game_observation_dt_ = 0;
  int switch_count_ = 0;
  int update_count_ = 0;

  bool is_switch_ = false;
  bool is_converged_ = false;

  bool enable_phase_jump_guard_ = false;
  double phase_jump_score_thresh_ = 0.55;
  double phase_jump_guard_time_ = 0.10;
  double phase_jump_dist_R_scale_ = 3.0;
  double phase_jump_angle_R_scale_ = 4.0;
  bool recent_phase_jump_flag_ = false;

  tools::ExtendedKalmanFilter ekf_;
  tools::ExtendedKalmanFilter armor_kf_;   // 同板连续观测的辅助诊断模型
  bool armor_kf_inited_ = false;
  int armor_kf_id_ = -1;
  std::chrono::steady_clock::time_point armor_kf_time_{};
  std::chrono::steady_clock::time_point t_{};
  std::chrono::steady_clock::time_point last_switch_time_{};

  void update_ypda(const Armor & armor, int id, bool phase_jump);  // yaw pitch distance angle

  Eigen::Vector3d h_armor_xyz(const Eigen::VectorXd & x, int id) const;
  Eigen::MatrixXd h_jacobian(const Eigen::VectorXd & x, int id) const;
};

}  // namespace auto_aim

#endif  // AUTO_AIM__TARGET_HPP
