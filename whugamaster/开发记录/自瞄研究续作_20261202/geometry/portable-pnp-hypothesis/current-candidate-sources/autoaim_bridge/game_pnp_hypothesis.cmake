guarded_replace(GAME_SOLVER "#include \"game_geometry.hpp\""
  "#include \"game_geometry.hpp\"\n#include \"game_pnp_hypothesis.hpp\"" 1)
guarded_replace(GAME_SOLVER "${GAME_PNP_BODY}" [=[  if (whuga::research::use_pnp_hypotheses) {
    if(!whuga::research::choose_ippe_hypothesis(object_points,armor.points,camera_matrix_,distort_coeffs_,
      R_gimbal2world_*R_camera2gimbal_,R_gimbal2world_*t_camera2gimbal_,rvec,tvec))
      throw std::runtime_error("No finite positive-depth IPPE hypothesis");
  } else {
@BASELINE_PNP_BODY@
  }]=] 2)
guarded_replace(GAME_SOLVER "@BASELINE_PNP_BODY@" "${GAME_PNP_BODY}" 2)
guarded_replace(GAME_SOLVER "  armor.ypd_in_world = tools::xyz2ypd(armor.xyz_in_world);"
  "  armor.ypd_in_world = tools::xyz2ypd(armor.xyz_in_world);\n  whuga::research::record_baseline_pnp_pose(armor);" 2)
