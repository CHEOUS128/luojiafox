# Game-only Tracker/Target adaptation. Include after guarded_replace is defined.
# Keep the original autoaim tree read-only; fail loudly if the source contract drifts.
file(READ "${AUTOAIM_ROOT}/tasks/auto_aim/target.cpp" GAME_TARGET)
file(READ "${AUTOAIM_ROOT}/tasks/auto_aim/target.hpp" GAME_TARGET_HEADER)
file(READ "${AUTOAIM_ROOT}/tasks/auto_aim/tracker.cpp" GAME_TRACKER)
file(READ "${AUTOAIM_ROOT}/tasks/auto_aim/tracker.hpp" GAME_TRACKER_HEADER)
foreach(SOURCE GAME_TARGET GAME_TARGET_HEADER GAME_TRACKER GAME_TRACKER_HEADER)
  string(REPLACE "\r\n" "\n" ${SOURCE} "${${SOURCE}}")
endforeach()

guarded_replace(GAME_TARGET "#include \"target.hpp\"" "#include \"tasks/auto_aim/target.hpp\"" 1)
guarded_replace(GAME_TRACKER "#include \"tracker.hpp\"" "#include \"tasks/auto_aim/tracker.hpp\"\n#include <cmath>\n#include <stdexcept>" 1)
foreach(HEADER GAME_TARGET_HEADER GAME_TRACKER_HEADER)
  guarded_replace(${HEADER} "#include \"armor.hpp\"" "#include \"tasks/auto_aim/armor.hpp\"" 1)
endforeach()
guarded_replace(GAME_TRACKER_HEADER "#include \"solver.hpp\"" "#include \"tasks/auto_aim/solver.hpp\"" 1)
guarded_replace(GAME_TRACKER_HEADER "#include \"target.hpp\"" "#include \"tasks/auto_aim/target.hpp\"" 1)

# Real observation timing and same-plate continuity are now fixed in the
# original Target. Only the game's lower sampling cadence differs.
guarded_replace(GAME_TARGET "constexpr double ARMOR_KF_MAX_OBSERVATION_GAP = 0.1;"
  "constexpr double ARMOR_KF_MAX_OBSERVATION_GAP = 0.35;" 1)
guarded_replace(GAME_TARGET_HEADER "  int armor_num_ = 4;"
  "  int armor_num_ = 4;\n  double game_observation_dt_ = 0;" 1)
guarded_replace(GAME_TARGET "  auto dt = tools::delta_time(t, t_);"
  "  auto dt = tools::delta_time(t, t_);\n  game_observation_dt_ = dt;" 1)

# PnP supplies an orientation-stabilized relative position, with the same
# camera-origin convention as the original Solver (no map translation).
# Keep the existing explicit game observation adapter: Cartesian plate position
# and normal yaw. The original 11-D vehicle state/dynamics remain; its velocity
# here is apparent relative motion, never an independently known world velocity.
# The ideal corner adapter keeps continuous points: allow 5 mm position error
# and one degree of normal-yaw error, instead of camera-era angular/range noise.
guarded_replace(GAME_TARGET [=[  auto center_yaw = std::atan2(armor.xyz_in_world[1], armor.xyz_in_world[0]);
  auto delta_angle = tools::limit_rad(armor.ypr_in_world[0] - center_yaw);

  Eigen::VectorXd R_dig{
    {ekf_r_pos, ekf_r_pos, log(std::abs(delta_angle) + 1) + 1,
     log(std::abs(armor.ypd_in_world[2]) + 1) / 200 + 9e-2}};]=] [=[  constexpr double game_position_variance = 0.005 * 0.005;
  constexpr double game_normal_sigma = CV_PI / 180.0;
  Eigen::VectorXd R_dig{{game_position_variance, game_position_variance,
                         game_position_variance, game_normal_sigma * game_normal_sigma}};]=] 1)
guarded_replace(GAME_TARGET [=[    Eigen::VectorXd ypd = tools::xyz2ypd(xyz);
    auto angle = tools::limit_rad(x[6] + id * 2 * CV_PI / armor_num_);
    return {ypd[0], ypd[1], ypd[2], angle};]=] [=[    auto angle = tools::limit_rad(x[6] + id * 2 * CV_PI / armor_num_);
    return {xyz[0], xyz[1], xyz[2], angle};]=] 1)
guarded_replace(GAME_TARGET [=[    c[0] = tools::limit_rad(c[0]);
    c[1] = tools::limit_rad(c[1]);
    c[3] = tools::limit_rad(c[3]);]=] [=[    c[3] = tools::limit_rad(c[3]);]=] 1)
guarded_replace(GAME_TARGET [=[  const Eigen::VectorXd & ypd = armor.ypd_in_world;
  const Eigen::VectorXd & ypr = armor.ypr_in_world;
  Eigen::VectorXd z{{ypd[0], ypd[1], ypd[2], ypr[0]}};]=] [=[  const auto & xyz = armor.xyz_in_world;
  const auto & ypr = armor.ypr_in_world;
  Eigen::VectorXd z{{xyz[0], xyz[1], xyz[2], ypr[0]}};]=] 1)
guarded_replace(GAME_TARGET [=[  Eigen::VectorXd armor_xyz = h_armor_xyz(x, id);
  Eigen::MatrixXd H_armor_ypd = tools::xyz2ypd_jacobian(armor_xyz);
  Eigen::MatrixXd H_armor_ypda{
    {H_armor_ypd(0, 0), H_armor_ypd(0, 1), H_armor_ypd(0, 2), 0},
    {H_armor_ypd(1, 0), H_armor_ypd(1, 1), H_armor_ypd(1, 2), 0},
    {H_armor_ypd(2, 0), H_armor_ypd(2, 1), H_armor_ypd(2, 2), 0},
    {0, 0, 0, 1}};

  return H_armor_ypda * H_armor_xyza;]=] [=[  return H_armor_xyza;]=] 1)
guarded_replace(GAME_TARGET [=[    Eigen::Vector3d ypd = tools::xyz2ypd(xyza.head(3));

    double armor_yaw_err = std::abs(tools::limit_rad(armor.ypr_in_world[0] - xyza[3]));
    double aim_yaw_err = std::abs(tools::limit_rad(armor.ypd_in_world[0] - ypd[0]));
    double pitch_err = std::abs(tools::limit_rad(armor.ypd_in_world[1] - ypd[1]));
    double dist_err = std::abs(armor.ypd_in_world[2] - ypd[2]);

    double score = armor_yaw_err + aim_yaw_err + 0.35 * pitch_err + 0.10 * dist_err;]=] [=[    const double armor_yaw_err = std::abs(tools::limit_rad(armor.ypr_in_world[0] - xyza[3]));
    const double position_error_metres = (armor.xyz_in_world - xyza.head<3>()).norm();
    // The game permits 3-second spins and pi-rad/s realignment. At low update
    // rates a startup phase change can exceed the old fixed 0.30 rad gate.
    // Keep separate hard position/angle bounds; the angle stays below pi/4,
    // so a four-board neighbour cannot silently become the same plate.
    const double dt = std::clamp(game_observation_dt_, 0.0, 0.35);
    const double yaw_gate = std::clamp(0.10 + CV_PI * dt, 0.30, 0.75);
    const double position_gate = std::clamp(0.12 + R_MAX * CV_PI * dt, 0.30, 0.60);
    if (armor_yaw_err > yaw_gate || position_error_metres > position_gate) continue;
    const double score = 0.30 * std::max(armor_yaw_err / yaw_gate, position_error_metres / position_gate);]=] 1)

# Confirmation and loss use simulated seconds, with at least three consistent
# observations before a target is confirmed. The frame-count fields remain for
# compatibility with the original class, but do not control game persistence.
guarded_replace(GAME_TRACKER_HEADER "  std::string state() const;" [=[  std::string state() const;
  bool matched_this_frame() const { return game_matched_this_frame_; }
  double last_match_age() const;]=] 1)
guarded_replace(GAME_TRACKER_HEADER "  ArmorPriority omni_target_priority_;" [=[  ArmorPriority omni_target_priority_;
  bool game_matched_this_frame_ = false;
  bool game_has_match_ = false;
  cv::Point2f game_image_center_{};
  double game_confirm_seconds_ = 0.12;
  double game_loss_grace_seconds_ = 0.18;
  double game_reset_gap_seconds_ = 0.35;
  std::chrono::steady_clock::time_point game_first_detection_{};
  std::chrono::steady_clock::time_point game_last_seen_{};]=] 1)
guarded_replace(GAME_TRACKER "  normal_temp_lost_count_ = max_temp_lost_count_;" [=[  normal_temp_lost_count_ = max_temp_lost_count_;
  // Worker already scales both pixels and intrinsics to the same coordinates.
  const auto intrinsics = yaml["camera_matrix"].as<std::vector<double>>();
  if (intrinsics.size() != 9) throw std::runtime_error("game camera_matrix must have nine values");
  game_image_center_ = cv::Point2f(static_cast<float>(intrinsics[2]), static_cast<float>(intrinsics[5]));
  if (yaml["game_confirm_seconds"]) game_confirm_seconds_ = yaml["game_confirm_seconds"].as<double>();
  if (yaml["game_loss_grace_seconds"]) game_loss_grace_seconds_ = yaml["game_loss_grace_seconds"].as<double>();
  if (yaml["game_reset_gap_seconds"]) game_reset_gap_seconds_ = yaml["game_reset_gap_seconds"].as<double>();
  if (!std::isfinite(game_confirm_seconds_) || game_confirm_seconds_ < 0 ||
      !std::isfinite(game_loss_grace_seconds_) || game_loss_grace_seconds_ <= 0 ||
      !std::isfinite(game_reset_gap_seconds_) || game_reset_gap_seconds_ <= game_loss_grace_seconds_)
    throw std::runtime_error("invalid game tracker time policy");]=] 1)
guarded_replace(GAME_TRACKER "dt > 0.1" "dt > game_reset_gap_seconds_" 2)
guarded_replace(GAME_TRACKER "  armors.sort([](const Armor & a, const Armor & b) {\n    cv::Point2f img_center" "  armors.sort([this](const Armor & a, const Armor & b) {\n    cv::Point2f img_center" 2)
guarded_replace(GAME_TRACKER "    cv::Point2f img_center(640, 512);  // 1280x1024 相机中心 (原1440x1080是错的, P3修复)" "    const cv::Point2f img_center = game_image_center_;" 2)

set(STATE_BEGIN "void Tracker::state_machine(bool found)\n{")
set(STATE_END "bool Tracker::set_target(")
string(FIND "${GAME_TRACKER}" "${STATE_BEGIN}" STATE_START)
string(FIND "${GAME_TRACKER}" "${STATE_END}" STATE_STOP)
if(STATE_START LESS 0 OR STATE_STOP LESS STATE_START)
  message(FATAL_ERROR "Original Tracker state_machine structure changed")
endif()
math(EXPR STATE_LENGTH "${STATE_STOP} - ${STATE_START}")
string(SUBSTRING "${GAME_TRACKER}" ${STATE_START} ${STATE_LENGTH} ORIGINAL_STATE_MACHINE)
file(READ "${CMAKE_CURRENT_LIST_DIR}/game_tracking_state.inc" GAME_STATE_MACHINE)
string(REPLACE "\r\n" "\n" GAME_STATE_MACHINE "${GAME_STATE_MACHINE}")
guarded_replace(GAME_TRACKER "${ORIGINAL_STATE_MACHINE}" "${GAME_STATE_MACHINE}\n\n" 1)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated/tasks/auto_aim")
if(WHUGA_RESEARCH_OBSERVATION OR WHUGA_RESEARCH_PNP_HYPOTHESIS)
  set(GAME_OBSERVATION_STAGE "tracker")
  include("${CMAKE_CURRENT_LIST_DIR}/game_observation_research.cmake")
endif()
if(WHUGA_RESEARCH_UV OR WHUGA_RESEARCH_UV_IMM OR WHUGA_RESEARCH_UV_PLATE OR WHUGA_RESEARCH_UV_JOINT)
  whuga_uv_tracker_adaptation()
endif()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_tracker.cpp" CONTENT "// Generated game confirmation, timeout and camera-center adaptation.\n${GAME_TRACKER}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/tasks/auto_aim/tracker.hpp" CONTENT "// Generated game Tracker header; original source is unchanged.\n${GAME_TRACKER_HEADER}")
