# Correct prior innovation diagnostics are separate from the preserved legacy
# posterior diagnostics. Baseline numerical state updates remain unchanged.
file(READ "${AUTOAIM_ROOT}/tools/extended_kalman_filter.hpp" GAME_EKF_HEADER)
file(READ "${AUTOAIM_ROOT}/tools/extended_kalman_filter.cpp" GAME_EKF)
string(REPLACE "\r\n" "\n" GAME_EKF_HEADER "${GAME_EKF_HEADER}")
string(REPLACE "\r\n" "\n" GAME_EKF "${GAME_EKF}")
guarded_replace(GAME_EKF "#include \"extended_kalman_filter.hpp\"" "#include \"tools/extended_kalman_filter.hpp\"" 1)
guarded_replace(GAME_EKF_HEADER "  double last_nis;" [=[  double last_nis;
  double prior_nis = 0;
  int prior_dimensions = 0;
  bool prior_valid = false;
  Eigen::VectorXd prior_innovation;
  Eigen::MatrixXd prior_innovation_covariance;]=] 1)
guarded_replace(GAME_EKF "  Eigen::VectorXd x_prior = x;" [=[  Eigen::VectorXd x_prior = x;
  prior_innovation = z_subtract(z, h(x));
  prior_innovation_covariance = H * P * H.transpose() + R;
  const auto prior_decomposition = prior_innovation_covariance.ldlt();
  prior_valid = prior_innovation.allFinite() && prior_innovation_covariance.allFinite() &&
    prior_decomposition.info() == Eigen::Success && prior_decomposition.isPositive();
  prior_dimensions = static_cast<int>(z.size());
  prior_nis = prior_valid ? prior_innovation.dot(prior_decomposition.solve(prior_innovation)) : 0;
  prior_valid = prior_valid && std::isfinite(prior_nis) && prior_nis >= 0;]=] 1)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated/tools")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/tools/extended_kalman_filter.hpp" CONTENT "${GAME_EKF_HEADER}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_extended_kalman_filter.cpp" CONTENT "${GAME_EKF}")

# Re-read the already game-adapted strings, adding only an opt-in Q multiplier.
guarded_replace(GAME_TARGET "#include \"tasks/auto_aim/target.hpp\"" "#include \"tasks/auto_aim/target.hpp\"\n#include \"game_adaptive.hpp\"" 1)
guarded_replace(GAME_TARGET_HEADER "  int armor_num_ = 4;" "  double adaptive_q_scale_ = 1;\n  int armor_num_ = 4;" 1)
guarded_replace(GAME_TARGET_HEADER "  const tools::ExtendedKalmanFilter & ekf() const;" "  const tools::ExtendedKalmanFilter & ekf() const;\n  double adaptive_q_scale() const { return adaptive_q_scale_; }" 1)
guarded_replace(GAME_TARGET "  auto a = dt * dt * dt * dt / 4;" [=[  if (name != ArmorName::outpost) v1 *= adaptive_q_scale_;
  auto a = dt * dt * dt * dt / 4;]=] 1)
guarded_replace(GAME_TARGET "  ekf_.update(z, H, R, h, z_subtract);" [=[  ekf_.update(z, H, R, h, z_subtract);
  // Adapt ONCE per matched observation, never while Planner/quality predicts
  // by-value copies into the future. A switch is a geometry event, not proof
  // of translational acceleration.
  adaptive_q_scale_ = (is_switch_ || phase_jump) ? 1 :
    whuga::adapt_process_scale(adaptive_q_scale_,ekf_.prior_valid ? ekf_.prior_nis : 0,
      ekf_.prior_dimensions,game_observation_dt_);]=] 1)
guarded_replace(GAME_TARGET "const double position_gate = std::clamp(0.12 + R_MAX * CV_PI * dt, 0.30, 0.60);"
  "const double position_gate = whuga::motion_position_gate(std::clamp(0.12 + R_MAX * CV_PI * dt, 0.30, 0.60),\n      std::hypot(ekf_.x[1],ekf_.x[3],ekf_.x[5]),ekf_.x[7],dt);" 1)
if(WHUGA_RESEARCH_MEASUREMENT)
  include("${CMAKE_CURRENT_LIST_DIR}/game_measurement_research.cmake")
endif()
if(WHUGA_RESEARCH_OBSERVATION OR WHUGA_RESEARCH_PNP_HYPOTHESIS)
  set(GAME_OBSERVATION_STAGE "target")
  include("${CMAKE_CURRENT_LIST_DIR}/game_observation_research.cmake")
endif()
if(WHUGA_RESEARCH_UV OR WHUGA_RESEARCH_UV_IMM OR WHUGA_RESEARCH_UV_PLATE OR WHUGA_RESEARCH_UV_JOINT)
  whuga_uv_target_adaptation()
endif()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_target.cpp" CONTENT "${GAME_TARGET}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/tasks/auto_aim/target.hpp" CONTENT "${GAME_TARGET_HEADER}")
