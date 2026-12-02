# Include with one of GAME_OBSERVATION_STAGE=tracker|target|solver, before that
# generated source is written. No vendor files or production behavior changes.
if(GAME_OBSERVATION_STAGE STREQUAL "tracker")
  guarded_replace(GAME_TRACKER "#include \"tasks/auto_aim/tracker.hpp\""
    "#include \"tasks/auto_aim/tracker.hpp\"\n#include \"game_observation_research.hpp\"" 1)
  guarded_replace(GAME_TRACKER "    if (!match_result.valid) continue;"
    "    if (!match_result.valid) { ++whuga::research::observation_stats.noMatch; continue; }" 1)
  guarded_replace(GAME_TRACKER "  target_.update(*best_armor, best_match);"
    "  target_.update(*best_armor, best_match);\n  ++whuga::research::observation_stats.accepted;" 1)
elseif(GAME_OBSERVATION_STAGE STREQUAL "target")
  guarded_replace(GAME_TARGET "#include \"tasks/auto_aim/target.hpp\""
    "#include \"tasks/auto_aim/target.hpp\"\n#include \"game_observation_research.hpp\"" 1)
  guarded_replace(GAME_TARGET "  Eigen::MatrixXd R = R_dig.asDiagonal();"
    "  Eigen::MatrixXd R = R_dig.asDiagonal();\n  R = whuga::research::observation_covariance(armor,R,phase_jump,phase_jump_dist_R_scale_,phase_jump_angle_R_scale_);" 1)
  guarded_replace(GAME_TARGET [=[    if (armor_yaw_err > yaw_gate || position_error_metres > position_gate) continue;
    const double score = 0.30 * std::max(armor_yaw_err / yaw_gate, position_error_metres / position_gate);]=] [=[    whuga::research::record_association_gate(armor_yaw_err,position_error_metres,yaw_gate,position_gate);
    double score;
    if (whuga::research::observation_config.mahalanobis) {
      // An adjacent four-board phase must not become the same identity merely
      // because the uncertainty is large. Position is primarily NIS-gated.
      const double phase_limit=CV_PI/std::max(2,armor_num_);
      if (armor_yaw_err >= phase_limit || position_error_metres > 2.0) {
        ++whuga::research::observation_stats.mahalanobisRejected;continue;
      }
      Eigen::Vector4d residual;
      residual.head<3>()=armor.xyz_in_world-xyza.head<3>();
      residual[3]=tools::limit_rad(armor.ypr_in_world[0]-xyza[3]);
      Eigen::Matrix4d gateR=Eigen::Vector4d(.000025,.000025,.000025,.00030461741978670857).asDiagonal();
      gateR=whuga::research::observation_covariance(armor,gateR,false,1,1,false);
      const Eigen::MatrixXd gateH=h_jacobian(ekf_.x,id);
      const Eigen::Matrix4d innovationCovariance=gateH*ekf_.P*gateH.transpose()+gateR;
      const double nis=whuga::research::association_nis(residual,innovationCovariance);
      constexpr double gateNis=18.46682695290317; // chi-square 4 dimensions, 99.9%.
      if(nis>gateNis){++whuga::research::observation_stats.mahalanobisRejected;continue;}
      score=.30*nis/gateNis;
    } else {
      if (armor_yaw_err > yaw_gate || position_error_metres > position_gate) continue;
      score = 0.30 * std::max(armor_yaw_err / yaw_gate, position_error_metres / position_gate);
    }]=] 1)
  guarded_replace(GAME_TARGET "  ekf_.update(z, H, R, h, z_subtract);" [=[  if (whuga::research::observation_config.huber)
    R=whuga::research::huber_innovation_covariance(R,H*ekf_.P*H.transpose()+R,z_subtract(z,h(ekf_.x)));
  whuga::research::record_final_covariance(R);
  ekf_.update(z, H, R, h, z_subtract);]=] 1)
elseif(GAME_OBSERVATION_STAGE STREQUAL "solver")
  guarded_replace(GAME_SOLVER "#include \"game_geometry.hpp\""
    "#include \"game_geometry.hpp\"\n#include \"game_observation_research.hpp\"" 1)
  file(READ "${CMAKE_CURRENT_LIST_DIR}/game_observation_yaw.inc" OBSERVATION_YAW_BODY)
  guarded_replace(GAME_SOLVER "void Solver::optimize_yaw(Armor & armor) const\n{"
    "void Solver::optimize_yaw(Armor & armor) const\n{\n${OBSERVATION_YAW_BODY}" 1)
  guarded_replace(GAME_SOLVER "    const double error = armor_reprojection_error(armor, yaw, yaw - ray);"
    "    ++whuga::research::observation_stats.yawEvaluations;\n    const double error = armor_reprojection_error(armor, yaw, yaw - ray);" 1)
  guarded_replace(GAME_SOLVER "  if (min_error < .01) {"
    "  if (min_error < .01) {\n    ++whuga::research::observation_stats.rawFastReturns;" 1)
  guarded_replace(GAME_SOLVER "  optimize_yaw(armor);" [=[  optimize_yaw(armor);
  whuga::research::record_observation_pose(armor);
  whuga::research::compute_pixel_covariance(armor,[&](const Eigen::Vector3d & xyz,double yaw) {
    return reproject_armor(xyz,yaw,armor.type,armor.name);
  });]=] 1)
else()
  message(FATAL_ERROR "Unknown game observation research generation stage")
endif()
