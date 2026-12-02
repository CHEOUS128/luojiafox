// Generated game confirmation, timeout and camera-center adaptation.
#include "tasks/auto_aim/tracker.hpp"
#include "game_uv_research.hpp"
#include <cmath>
#include <stdexcept>

#include <yaml-cpp/yaml.h>

#include <limits>
#include <optional>
#include <tuple>

#include "tools/logger.hpp"
#include "tools/math_tools.hpp"

namespace auto_aim
{
namespace
{
ArmorPriority priority_of(ArmorName name)
{
  switch (name) {
    case ArmorName::three:
    case ArmorName::four:
    case ArmorName::five:
      return ArmorPriority::first;
    case ArmorName::one:
      return ArmorPriority::second;
    case ArmorName::two:
      return ArmorPriority::third;
    case ArmorName::sentry:
      return ArmorPriority::forth;
    default:
      return ArmorPriority::fifth;
  }
}

void assign_priority(std::list<Armor> & armors)
{
  for (auto & armor : armors) armor.priority = priority_of(armor.name);
}

// ★ 匹配分数门槛：正常观测 0.002~0.125，坏观测(位置跳20cm) 0.24~0.29
//   门槛设 0.15，正好分开两者
constexpr double MATCH_SCORE_LIMIT = 0.30;
}  // namespace

Tracker::Tracker(const std::string & config_path, Solver & solver)
: solver_{solver},
  detect_count_(0),
  temp_lost_count_(0),
  state_{"lost"},
  pre_state_{"lost"},
  last_timestamp_(std::chrono::steady_clock::now()),
  omni_target_priority_{ArmorPriority::fifth},
  use_phase_jump_guard_(false),
  phase_jump_score_thresh_(0.55),
  phase_jump_guard_time_(0.10),
  phase_jump_dist_R_scale_(3.0),
  phase_jump_angle_R_scale_(4.0)
{
  auto yaml = YAML::LoadFile(config_path);
  enemy_color_ = (yaml["enemy_color"].as<std::string>() == "red") ? Color::red : Color::blue;
  min_detect_count_ = yaml["min_detect_count"].as<int>();
  max_temp_lost_count_ = yaml["max_temp_lost_count"].as<int>();
  outpost_max_temp_lost_count_ = yaml["outpost_max_temp_lost_count"].as<int>();
  normal_temp_lost_count_ = max_temp_lost_count_;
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
    throw std::runtime_error("invalid game tracker time policy");

  if (yaml["use_phase_jump_guard"]) use_phase_jump_guard_ = yaml["use_phase_jump_guard"].as<bool>();
  if (yaml["phase_jump_score_thresh"]) phase_jump_score_thresh_ = yaml["phase_jump_score_thresh"].as<double>();
  if (yaml["phase_jump_guard_time"]) phase_jump_guard_time_ = yaml["phase_jump_guard_time"].as<double>();
  if (yaml["phase_jump_dist_R_scale"]) phase_jump_dist_R_scale_ = yaml["phase_jump_dist_R_scale"].as<double>();
  if (yaml["phase_jump_angle_R_scale"]) phase_jump_angle_R_scale_ = yaml["phase_jump_angle_R_scale"].as<double>();
}

std::string Tracker::state() const { return state_; }

std::list<Target> Tracker::track(
  std::list<Armor> & armors, std::chrono::steady_clock::time_point t, bool use_enemy_color)
{
  (void)use_enemy_color;

  auto dt = tools::delta_time(t, last_timestamp_);
  last_timestamp_ = t;

  if (state_ != "lost" && dt > game_reset_gap_seconds_) {
    tools::logger()->warn("[Tracker] Large dt: {:.3f}s", dt);
    state_ = "lost";
  }

  armors.remove_if([&](const auto_aim::Armor & a) { return a.color != enemy_color_; });

  assign_priority(armors);

  armors.sort([this](const Armor & a, const Armor & b) {
    const cv::Point2f img_center = game_image_center_;
    return cv::norm(a.center - img_center) < cv::norm(b.center - img_center);
  });

  armors.sort([](const auto_aim::Armor & a, const auto_aim::Armor & b) { return a.priority < b.priority; });

  bool found;
  if (state_ == "lost") {
    found = set_target(armors, t);
  } else {
    found = update_target(armors, t);
  }

  state_machine(found);

  if (state_ != "lost" && target_.diverged()) {
    tools::logger()->debug("[Tracker] Target diverged!");
    state_ = "lost";
    return {};
  }

  if (std::accumulate(target_.ekf().recent_nis_failures.begin(),
                      target_.ekf().recent_nis_failures.end(), 0) >=
      (0.6 * target_.ekf().window_size)) {
    tools::logger()->debug("[Target] Bad Converge Found!");
    state_ = "lost";
    return {};
  }

  if (state_ == "lost") return {};

  std::list<Target> targets = {target_};
  return targets;
}

std::tuple<omniperception::DetectionResult, std::list<Target>> Tracker::track(
  const std::vector<omniperception::DetectionResult> & detection_queue, std::list<Armor> & armors,
  std::chrono::steady_clock::time_point t, bool use_enemy_color)
{
  (void)use_enemy_color;

  omniperception::DetectionResult switch_target{std::list<Armor>(), t, 0, 0};
  omniperception::DetectionResult temp_target{std::list<Armor>(), t, 0, 0};
  if (!detection_queue.empty()) temp_target = detection_queue.front();

  auto dt = tools::delta_time(t, last_timestamp_);
  last_timestamp_ = t;

  if (state_ != "lost" && dt > game_reset_gap_seconds_) {
    tools::logger()->warn("[Tracker] Large dt: {:.3f}s", dt);
    state_ = "lost";
  }

  assign_priority(armors);
  armors.sort([this](const Armor & a, const Armor & b) {
    const cv::Point2f img_center = game_image_center_;
    return cv::norm(a.center - img_center) < cv::norm(b.center - img_center);
  });
  armors.sort([](const Armor & a, const Armor & b) { return a.priority < b.priority; });

  bool found;
  if (state_ == "lost") {
    found = set_target(armors, t);
  } else if (state_ == "tracking" && !armors.empty() && armors.front().priority < target_.priority) {
    found = set_target(armors, t);
    tools::logger()->debug("auto_aim switch target to {}", ARMOR_NAMES[armors.front().name]);
  } else if (state_ == "tracking" && !temp_target.armors.empty() &&
             temp_target.armors.front().priority < target_.priority && target_.convergened()) {
    state_ = "switching";
    switch_target = omniperception::DetectionResult{
      temp_target.armors, t, temp_target.delta_yaw, temp_target.delta_pitch};
    omni_target_priority_ = temp_target.armors.front().priority;
    found = false;
    tools::logger()->debug("omniperception find higher priority target");
  } else if (state_ == "switching") {
    found = !armors.empty() && armors.front().priority == omni_target_priority_;
  } else if (state_ == "detecting" && pre_state_ == "switching") {
    found = set_target(armors, t);
  } else {
    found = update_target(armors, t);
  }

  pre_state_ = state_;
  state_machine(found);

  if (state_ != "lost" && target_.diverged()) {
    tools::logger()->debug("[Tracker] Target diverged!");
    state_ = "lost";
    return {switch_target, {}};
  }

  if (state_ == "lost") return {switch_target, {}};

  std::list<Target> targets = {target_};
  return {switch_target, targets};
}

double Tracker::last_match_age() const
{
  return game_has_match_ ? tools::delta_time(last_timestamp_, game_last_seen_)
                         : std::numeric_limits<double>::infinity();
}

void Tracker::state_machine(bool found)
{
  const auto now = last_timestamp_;
  game_matched_this_frame_ = found;
  if (found) game_has_match_ = true;
  if (state_ == "lost" || state_ == "switching") {
    if (!found) { state_ = "lost"; return; }
    state_ = "detecting";
    detect_count_ = 1;
    game_first_detection_ = game_last_seen_ = now;
    return;
  }
  if (state_ == "detecting") {
    if (!found) { detect_count_ = 0; state_ = "lost"; return; }
    ++detect_count_;
    game_last_seen_ = now;
    if (detect_count_ >= 3 &&
        tools::delta_time(now, game_first_detection_) + 1e-9 >= game_confirm_seconds_)
      state_ = "tracking";
    return;
  }
  if (found) {
    game_last_seen_ = now;
    state_ = "tracking";
    return;
  }
  // Age is measured from the last actual observation, not from the first miss.
  // This gives the same retention time at 12, 60, 100 ms and irregular cadence.
  state_ = tools::delta_time(now, game_last_seen_) > game_loss_grace_seconds_ + 1e-9
             ? "lost" : "temp_lost";
}


bool Tracker::set_target(std::list<Armor> & armors, std::chrono::steady_clock::time_point t)
{
  if (armors.empty()) return false;

  auto & armor = armors.front();
  if (whuga::uv::config.enabled) ++whuga::uv::stats.pnpCalls;
  solver_.solve(armor);

  auto is_balance = (armor.type == ArmorType::big) &&
                    (armor.name == ArmorName::three || armor.name == ArmorName::four ||
                     armor.name == ArmorName::five);

  if (is_balance) {
    Eigen::VectorXd P0_dig{{1, 64, 1, 64, 1, 64, 0.4, 100, 1, 1, 1}};
    target_ = Target(armor, t, 0.2, 2, P0_dig);
  } else if (armor.name == ArmorName::outpost) {
    Eigen::VectorXd P0_dig{{1, 64, 1, 64, 1, 81, 0.4, 100, 1e-4, 0, 0}};
    target_ = Target(armor, t, 0.2765, 3, P0_dig);
  } else if (armor.name == ArmorName::base) {
    Eigen::VectorXd P0_dig{{1, 64, 1, 64, 1, 64, 0.4, 100, 1e-4, 0, 0}};
    target_ = Target(armor, t, 0.3205, 3, P0_dig);
  } else {
    Eigen::VectorXd P0_dig{{1, 64, 1, 64, 1, 64, 0.4, 100, 1, 1, 1}};
    target_ = Target(armor, t, 0.2, 4, P0_dig);
  }

  target_.configure_phase_jump_guard(
    use_phase_jump_guard_, phase_jump_score_thresh_, phase_jump_guard_time_,
    phase_jump_dist_R_scale_, phase_jump_angle_R_scale_);

  return true;
}

bool Tracker::update_target(std::list<Armor> & armors, std::chrono::steady_clock::time_point t)
{
  target_.predict(t);
  if (whuga::uv::config.enabled) {
    const Armor* best_armor=nullptr;
    MatchResult best_match;
    for (const auto& armor:armors) {
      if(armor.name!=target_.name||armor.type!=target_.armor_type)continue;
      const auto match=target_.uv_match(armor);
      if(match.valid&&(!best_armor||match.score<best_match.score)){best_armor=&armor;best_match=match;}
    }
    return best_armor&&target_.uv_update(*best_armor,best_match);
  }

  std::optional<Armor> best_armor;
  MatchResult best_match;

  for (auto & armor : armors) {
    if (armor.name != target_.name || armor.type != target_.armor_type) continue;

    if (whuga::uv::config.enabled) ++whuga::uv::stats.pnpCalls;
  solver_.solve(armor);
    auto match_result = target_.match(armor);

    if (!match_result.valid) continue;

    if (match_result.score > MATCH_SCORE_LIMIT) {
      tools::logger()->info("[T] REJECT score={:.3f}", match_result.score);
      continue;
    }

    if (!best_armor.has_value() || match_result.score < best_match.score) {
      best_armor = armor;
      best_match = match_result;
    }
  }

  if (!best_armor.has_value()) return false;

  target_.update(*best_armor, best_match);
  return true;
}

}  // namespace auto_aim
