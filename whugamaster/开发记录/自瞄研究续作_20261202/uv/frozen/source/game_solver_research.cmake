# Preserve all geometry and yaw-refinement behavior; only primary PnP changes.
# Generated source only: the vendor snapshot is never edited.
guarded_replace(GAME_SOLVER "#include \"game_geometry.hpp\""
  "#include \"game_geometry.hpp\"\n#include \"game_solver_research.hpp\"" 1)
guarded_replace(GAME_SOLVER "${GAME_PNP_BODY}"
  "  {\n    whuga::research::SolverStageTimer pnp_timer(whuga::research::solver_frame_stats.pnpMs, whuga::research::solver_frame_stats.pnpCalls);\n${GAME_PNP_BODY}\n  }" 2)
guarded_replace(GAME_SOLVER "cv::SOLVEPNP_IPPE);" "whuga::research::pnp_method());" 2)
guarded_replace(GAME_SOLVER "    rvec = cv::Vec3d(0, 0, 0); tvec = cv::Vec3d(0, 0, 0);"
  "    ++whuga::research::solver_frame_stats.fallbackCalls;\n    rvec = cv::Vec3d(0, 0, 0); tvec = cv::Vec3d(0, 0, 0);" 2)
guarded_replace(GAME_SOLVER "  armor.ypd_in_world = tools::xyz2ypd(armor.xyz_in_world);"
  "  armor.ypd_in_world = tools::xyz2ypd(armor.xyz_in_world);\n  whuga::research::record_pnp_pose(armor);" 2)
guarded_replace(GAME_SOLVER "void Solver::solve(Armor & armor) const\n{"
  "void Solver::solve(Armor & armor) const\n{\n  whuga::research::SolverStageTimer solver_timer(whuga::research::solver_frame_stats.solverMs, whuga::research::solver_frame_stats.solverCalls);" 1)
guarded_replace(GAME_SOLVER "void Solver::optimize_yaw(Armor & armor) const\n{"
  "void Solver::optimize_yaw(Armor & armor) const\n{\n  whuga::research::SolverStageTimer yaw_timer(whuga::research::solver_frame_stats.yawMs, whuga::research::solver_frame_stats.yawCalls);" 1)
