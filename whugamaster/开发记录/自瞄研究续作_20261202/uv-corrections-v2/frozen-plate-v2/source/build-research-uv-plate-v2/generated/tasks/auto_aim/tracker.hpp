// Generated game Tracker header; original source is unchanged.
#ifndef AUTO_AIM__TRACKER_HPP
#define AUTO_AIM__TRACKER_HPP

#include <Eigen/Dense>
#include <chrono>
#include <list>
#include <string>

#include "tasks/auto_aim/armor.hpp"
#include "tasks/auto_aim/solver.hpp"
#include "tasks/auto_aim/target.hpp"
#include "tasks/omniperception/perceptron.hpp"
#include "tools/thread_safe_queue.hpp"

namespace auto_aim
{
class Tracker
{
public:
  Tracker(const std::string & config_path, Solver & solver);

  std::string state() const;
  bool matched_this_frame() const { return game_matched_this_frame_; }
  double last_match_age() const;

  std::list<Target> track(
    std::list<Armor> & armors, std::chrono::steady_clock::time_point t,
    bool use_enemy_color = true);

  std::tuple<omniperception::DetectionResult, std::list<Target>> track(
    const std::vector<omniperception::DetectionResult> & detection_queue, std::list<Armor> & armors,
    std::chrono::steady_clock::time_point t, bool use_enemy_color = true);

private:
  Solver & solver_;
  Color enemy_color_;
  int min_detect_count_;
  int max_temp_lost_count_;
  int detect_count_;
  int temp_lost_count_;
  int outpost_max_temp_lost_count_;
  int normal_temp_lost_count_;
  std::string state_, pre_state_;
  Target target_;
  std::chrono::steady_clock::time_point last_timestamp_;
  ArmorPriority omni_target_priority_;
  bool game_matched_this_frame_ = false;
  bool game_has_match_ = false;
  cv::Point2f game_image_center_{};
  double game_confirm_seconds_ = 0.12;
  double game_loss_grace_seconds_ = 0.18;
  double game_reset_gap_seconds_ = 0.35;
  std::chrono::steady_clock::time_point game_first_detection_{};
  std::chrono::steady_clock::time_point game_last_seen_{};

  bool use_phase_jump_guard_;
  double phase_jump_score_thresh_;
  double phase_jump_guard_time_;
  double phase_jump_dist_R_scale_;
  double phase_jump_angle_R_scale_;

  void state_machine(bool found);

  bool set_target(std::list<Armor> & armors, std::chrono::steady_clock::time_point t);

  bool update_target(std::list<Armor> & armors, std::chrono::steady_clock::time_point t);
};

}  // namespace auto_aim

#endif  // AUTO_AIM__TRACKER_HPP