# Run inside whuga_uv_target_adaptation(), after appending the UV methods.
guarded_replace(GAME_TARGET_HEADER "#include <Eigen/Dense>"
  "#include <Eigen/Dense>\n#include \"game_uv_imm.hpp\"" 1)
guarded_replace(GAME_TARGET_HEADER "  int armor_num_ = 4;"
  "  whuga::imm::Bank uv_imm_;\n  int armor_num_ = 4;" 1)
guarded_replace(GAME_TARGET_HEADER "  MatchResult uv_match(const Armor & armor) const;"
  "  std::array<double,2> uv_imm_weights() const { return {{uv_imm_.weights[0],uv_imm_.weights[1]}}; }\n  int uv_imm_geometry_resets() const { return uv_imm_.geometryResets; }\n  MatchResult uv_match(const Armor & armor) const;" 1)
guarded_replace(GAME_TARGET "  ekf_.predict(F, Q, f);" [=[  if (whuga::imm::config.enabled && whuga::uv::config.enabled) {
    if (!uv_imm_.initialized) uv_imm_.initialize(ekf_.x,ekf_.P);
    const auto fused=uv_imm_.predict(F,Q,dt,armor_num_);
    ekf_.x=fused.x;ekf_.P=fused.P;
  } else ekf_.predict(F, Q, f);]=] 1)
guarded_replace(GAME_TARGET [=[  const auto updated=whuga::uv::correct(ekf_.x,ekf_.P,h,v,whuga::uv::config.sigmaPixels);]=] [=[  whuga::uv::Update updated;
  if (whuga::imm::config.enabled) {
    if (!uv_imm_.initialized) uv_imm_.initialize(ekf_.x,ekf_.P);
    updated=uv_imm_.observe(z,match.id,armor_num_,width,height,whuga::uv::context,
      whuga::uv::config.sigmaPixels,R_MIN,R_MAX);
  } else updated=whuga::uv::correct(ekf_.x,ekf_.P,h,v,whuga::uv::config.sigmaPixels);]=] 1)
