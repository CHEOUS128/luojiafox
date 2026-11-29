// Direct regression of the original UA Target and EKF mathematical components.
// Known observations are supplied after matching; no image, device or game
// adapter is involved. Failure checks remain enabled in Release builds too.
#include "target.hpp"
#include "tools/math_tools.hpp"
#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace {
int checks = 0, failures = 0;
void check(bool pass, const std::string & message)
{
  ++checks;
  if (!pass) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
void close(double value, double expected, double tolerance, const std::string & name)
{
  check(std::isfinite(value) && std::abs(value - expected) <= tolerance,
        name + ": got " + std::to_string(value) + ", expected " + std::to_string(expected));
}
auto stamp(double seconds)
{
  return std::chrono::steady_clock::time_point{} +
         std::chrono::microseconds(100000000 + std::llround(seconds * 1e6));
}
auto_aim::Armor armor(double t, int id = 0, double phase = 0, double velocity = 1)
{
  auto_aim::Armor a(0, 3, 1.f, cv::Rect(0, 0, 10, 10),
                   {{0,0},{10,0},{10,10},{0,10}});
  a.color = auto_aim::blue; a.name = auto_aim::three;
  a.type = auto_aim::small; a.priority = auto_aim::ArmorPriority::first;
  const double yaw = tools::limit_rad(phase + id * CV_PI / 2);
  a.xyz_in_world = {4.2 - .2 * std::cos(yaw), -.8 + velocity * t - .2 * std::sin(yaw), .3};
  a.ypr_in_world = {yaw, 0, 0};
  a.ypd_in_world = tools::xyz2ypd(a.xyz_in_world);
  return a;
}
auto_aim::Target make_target(double velocity = 1)
{
  Eigen::VectorXd p{{1,64,1,64,1,64,.4,100,1,1,1}};
  return auto_aim::Target(armor(0,0,0,velocity), stamp(0), .2, 4, p);
}
void observe(auto_aim::Target & target, double t, int id = 0, bool phase_jump = false,
             double phase = 0, double velocity = 1)
{
  target.predict(stamp(t));
  target.update(armor(t,id,phase,velocity), auto_aim::MatchResult{true,id,0,phase_jump});
  check(target.ekf_x().allFinite() && target.armor_kf_vel().allFinite(), "finite state after observation");
}
auto_aim::Target constant(double dt)
{
  auto target = make_target();
  const int count = static_cast<int>(std::round(3 / dt));
  for (int i = 1; i <= count; ++i) observe(target, i * dt);
  const auto car = target.ekf_x(); const auto plate = target.armor_kf_vel();
  close(plate[1], 1, .015, "plate velocity at dt=" + std::to_string(dt));
  close(car[3], 1, .06, "center velocity at dt=" + std::to_string(dt));
  std::cout << "constant dt=" << dt << " plate_vy=" << plate[1] << " center_vy=" << car[3] << '\n';
  return target;
}
void filter_dimensions()
{
  for (int size : {3, 4}) {
    tools::ExtendedKalmanFilter filter(Eigen::VectorXd::Zero(size), Eigen::MatrixXd::Identity(size,size));
    Eigen::VectorXd z(size); for (int i = 0; i < size; ++i) z[i] = i + 1;
    filter.update(z, Eigen::MatrixXd::Identity(size,size), Eigen::MatrixXd::Identity(size,size));
    check((filter.x - z / 2).norm() < 1e-12, "3D/4D EKF state update remains correct");
    close(filter.data.at("residual_angle"), size == 4 ? 2 : 0, 1e-12, "dimension-aware angle diagnostic");
    close(filter.data.at("residual_distance"), 1.5, 1e-12, "third residual retained");
  }
}
void reset_checks(const auto_aim::Target & mature)
{
  for (const std::string mode : {"switch", "phase_jump", "long_gap", "same_time", "backward_time"}) {
    auto target = mature;
    const int id = mode == "switch" ? 1 : 0;
    const double t = mode == "long_gap" ? 3.18 : mode == "same_time" ? 3 : mode == "backward_time" ? 2.98 : 3.02;
    if (mode == "long_gap") {target.predict(stamp(3.06)); target.predict(stamp(3.12));}
    observe(target,t,id,mode == "phase_jump");
    close(target.armor_kf_vel().norm(), 0, 1e-12, mode + ": new plate filter does not invent velocity");
    check((target.armor_kf_xyz() - armor(t,id).xyz_in_world).norm() < 1e-12,
          mode + ": restarted filter uses the current observation");
    close(target.ekf_x()[3], 1, .12, mode + ": auxiliary reset does not zero mature center speed");
    std::cout << mode << " plate_speed=" << target.armor_kf_vel().norm()
              << " center_vy=" << target.ekf_x()[3] << '\n';
  }
}
void irregular_observations()
{
  auto target = make_target();
  const std::vector<double> periods{.01,.03,.06,.09,.02,.08};
  double t = 0; size_t index = 0;
  while (t < 4) {t += periods[index++ % periods.size()]; observe(target,t);}
  close(target.armor_kf_vel()[1], 1, .02, "irregular accepted observation intervals");
  close(target.ekf_x()[3], 1, .06, "irregular center velocity");
  target = make_target();
  for (int i = 1; i <= 300; ++i) {
    const double now = i * .012;
    target.predict(stamp(now));
    if (i % 5 == 0) target.update(armor(now), auto_aim::MatchResult{true,0,0,false});
  }
  close(target.armor_kf_vel()[1], 1, .02, "missed observations use 60 ms, not last 12 ms prediction");
  close(target.ekf_x()[3], 1, .06, "missed observations retain center speed");
  const auto original = target.ekf_x();
  auto planning_copy = target; planning_copy.predict(.25);
  check((target.ekf_x() - original).norm() == 0, "prediction on a copy cannot mutate live observation time or state");
  observe(target,3.66);
  close(target.armor_kf_vel()[1], 1, .02, "future planning copy does not change the next observation interval");
}
void low_speed_rotation()
{
  auto target = make_target(0);
  for (int i = 1; i <= 250; ++i) observe(target,i*.02,0,false,i*.02*.4,0);
  const auto x = target.ekf_x();
  const double center_speed = std::hypot(x[1],x[3]);
  const auto plate = target.armor_kf_vel();
  check(center_speed < .035, "stationary rotating center is not assigned the moving plate velocity");
  check(plate.head<2>().norm() > .04, "auxiliary model still measures actual plate motion");
  std::cout << "low_rotation center_speed=" << center_speed << " plate_speed=" << plate.head<2>().norm() << '\n';
}
}
int main()
{
  std::cout << std::setprecision(9);
  filter_dimensions();
  for (double dt : {.012,.02,.06,.1}) constant(dt);
  const auto mature = constant(.02);
  irregular_observations(); reset_checks(mature); low_speed_rotation();
  std::cout << "checks=" << checks << " failures=" << failures << '\n';
  return failures ? 1 : 0;
}
