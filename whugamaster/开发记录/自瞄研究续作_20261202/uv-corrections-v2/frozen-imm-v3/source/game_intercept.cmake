# Optional research build only. Vendor and normal build remain untouched.
guarded_replace(GAME_PLANNER "#include \"game_geometry.hpp\""
  "#include \"game_geometry.hpp\"\n#include \"game_intercept.hpp\"" 1)
guarded_replace(GAME_PLANNER [=[  whuga::record_flight_time(bullet_traj.fly_time);
  target.predict(bullet_traj.fly_time);]=] [=[  auto & diagnostic = whuga::research::planner_diagnostics;
  diagnostic.initialFlightSeconds = bullet_traj.fly_time;
  double flight_seconds = bullet_traj.fly_time;
  if (whuga::research::iterative_intercept) {
    // Choose as the baseline would at its first predicted impact, then freeze
    // that estimated board only within the fixed-point solve. Downstream aim()
    // retains the baseline per-sample nearest-board choice (separate E2 study).
    const Target base = target;
    auto first_prediction = base;
    first_prediction.predict(flight_seconds);
    diagnostic.interceptBoard = whuga::research::nearest_estimated_board(first_prediction);
    if (diagnostic.interceptBoard < 0) return {false};
    diagnostic.intercept = whuga::research::solve_intercept(flight_seconds, bullet_speed,
      [&](double seconds) -> Eigen::Vector3d {
        auto predicted = base;
        predicted.predict(seconds);
        return predicted.armor_xyza_list().at(diagnostic.interceptBoard).head<3>();
      });
    if (!diagnostic.intercept.converged) return {false};
    flight_seconds = diagnostic.intercept.seconds;
  } else {
    diagnostic.intercept.reason = "baseline_single_pass";
    diagnostic.intercept.seconds = flight_seconds;
  }
  whuga::record_flight_time(flight_seconds);
  target.predict(flight_seconds);]=] 1)
# Instrument the actual aim() selection, not Tracker::last_id.
guarded_replace(GAME_PLANNER [=[  double yaw = 0;
  auto min_dist = 1e10;]=] [=[  double yaw = 0;
  int board_index = 0;
  int selected_board = -1;
  auto min_dist = 1e10;]=] 1)
guarded_replace(GAME_PLANNER [=[      yaw = xyza[3];
    }
  }

  debug_xyza]=] [=[      yaw = xyza[3];
      selected_board = board_index;
    }
    ++board_index;
  }
  whuga::research::planner_diagnostics.lastAimBoard = selected_board;

  debug_xyza]=] 1)
guarded_replace(GAME_PLANNER [=[  auto yaw_pitch = aim(target, bullet_speed);

  for (int i = 0; i < HORIZON; i++) {]=] [=[  auto yaw_pitch = aim(target, bullet_speed);
  int current_board = whuga::research::planner_diagnostics.lastAimBoard;

  for (int i = 0; i < HORIZON; i++) {]=] 1)
guarded_replace(GAME_PLANNER [=[    auto yaw_pitch_next = aim(target, bullet_speed);

    auto yaw_vel]=] [=[    auto yaw_pitch_next = aim(target, bullet_speed);
    auto & diagnostic = whuga::research::planner_diagnostics;
    diagnostic.referenceBoards.at(i) = current_board;
    diagnostic.sampleCount = i + 1;
    if (i == HALF_HORIZON) diagnostic.referenceBoard = current_board;
    current_board = diagnostic.lastAimBoard;

    auto yaw_vel]=] 1)
# Record the impact-time residual for the actual centre reference board too;
# a board change after the fixed-point solve is visible rather than hidden.
guarded_replace(GAME_PLANNER [=[  Target fire_gate_target = target;]=] [=[  Target fire_gate_target = target;
  const int impact_board = whuga::research::nearest_estimated_board(target);
  if (impact_board >= 0) {
    const Eigen::Vector3d impact_xyz = target.armor_xyza_list().at(impact_board).head<3>();
    const tools::Trajectory impact_arc(bullet_speed, impact_xyz.head<2>().norm(), impact_xyz.z());
    if (!impact_arc.unsolvable && std::isfinite(impact_arc.fly_time))
      diagnostic.referenceFlightResidualSeconds = std::abs(impact_arc.fly_time - flight_seconds);
  }]=] 1)
