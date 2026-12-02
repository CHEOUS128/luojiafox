// Generated geometry adaptation; original rotation-only camera origin retained.
#include "tasks/auto_aim/solver.hpp"
#include "game_geometry.hpp"
#include "game_pnp_hypothesis.hpp"
#include "game_observation_research.hpp"

#include <yaml-cpp/yaml.h>

#include <vector>

#include "tools/logger.hpp"
#include "tools/math_tools.hpp"

namespace auto_aim
{
constexpr double LIGHTBAR_LENGTH = 56e-3;     // m
constexpr double BIG_ARMOR_WIDTH = 230e-3;    // m
constexpr double SMALL_ARMOR_WIDTH = 135e-3;  // m
// constexpr double LIGHTBAR_LENGTH = 22e-3;     // m
// constexpr double BIG_ARMOR_WIDTH = 230e-3;    // m
// constexpr double SMALL_ARMOR_WIDTH = 50e-3;  // m

const std::vector<cv::Point3f> BIG_ARMOR_POINTS{
  {0, BIG_ARMOR_WIDTH / 2, LIGHTBAR_LENGTH / 2},
  {0, -BIG_ARMOR_WIDTH / 2, LIGHTBAR_LENGTH / 2},
  {0, -BIG_ARMOR_WIDTH / 2, -LIGHTBAR_LENGTH / 2},
  {0, BIG_ARMOR_WIDTH / 2, -LIGHTBAR_LENGTH / 2}};
const std::vector<cv::Point3f> SMALL_ARMOR_POINTS{
  {0, SMALL_ARMOR_WIDTH / 2, LIGHTBAR_LENGTH / 2},
  {0, -SMALL_ARMOR_WIDTH / 2, LIGHTBAR_LENGTH / 2},
  {0, -SMALL_ARMOR_WIDTH / 2, -LIGHTBAR_LENGTH / 2},
  {0, SMALL_ARMOR_WIDTH / 2, -LIGHTBAR_LENGTH / 2}};

Solver::Solver(const std::string & config_path) : R_gimbal2world_(Eigen::Matrix3d::Identity())
{
  auto yaml = YAML::LoadFile(config_path);

  auto R_gimbal2imubody_data = yaml["R_gimbal2imubody"].as<std::vector<double>>();
  auto R_camera2gimbal_data = yaml["R_camera2gimbal"].as<std::vector<double>>();
  auto t_camera2gimbal_data = yaml["t_camera2gimbal"].as<std::vector<double>>();
  R_gimbal2imubody_ = Eigen::Matrix<double, 3, 3, Eigen::RowMajor>(R_gimbal2imubody_data.data());
  R_camera2gimbal_ = Eigen::Matrix<double, 3, 3, Eigen::RowMajor>(R_camera2gimbal_data.data());
  t_camera2gimbal_ = Eigen::Matrix<double, 3, 1>(t_camera2gimbal_data.data());

  auto camera_matrix_data = yaml["camera_matrix"].as<std::vector<double>>();
  auto distort_coeffs_data = yaml["distort_coeffs"].as<std::vector<double>>();
  Eigen::Matrix<double, 3, 3, Eigen::RowMajor> camera_matrix(camera_matrix_data.data());
  Eigen::Matrix<double, 1, 5> distort_coeffs(distort_coeffs_data.data());
  cv::eigen2cv(camera_matrix, camera_matrix_);
  cv::eigen2cv(distort_coeffs, distort_coeffs_);
}

Eigen::Matrix3d Solver::R_gimbal2world() const { return R_gimbal2world_; }

void Solver::set_R_gimbal2world(const Eigen::Quaterniond & q)
{
  Eigen::Matrix3d R_imubody2imuabs = q.toRotationMatrix();
  R_gimbal2world_ = R_gimbal2imubody_.transpose() * R_imubody2imuabs * R_gimbal2imubody_;
}

//solvePnP（获得姿态）
void Solver::solve(Armor & armor) const
{
  whuga::activate_geometry(armor);
  const auto object_points = whuga::active_object_points();

  cv::Vec3d rvec, tvec;
  if (whuga::research::use_pnp_hypotheses) {
    if(!whuga::research::choose_ippe_hypothesis(object_points,armor.points,camera_matrix_,distort_coeffs_,
      R_gimbal2world_*R_camera2gimbal_,R_gimbal2world_*t_camera2gimbal_,rvec,tvec))
      throw std::runtime_error("No finite positive-depth IPPE hypothesis");
  } else {
  // IPPE can return non-finite vectors for an exactly frontal four-point plane.
  // A visible game panel must not poison all later tracking through that result.
  auto finite_pose = [&]() {
    for (int i = 0; i < 3; ++i)
      if (!std::isfinite(rvec[i]) || !std::isfinite(tvec[i])) return false;
    return tvec[2] > 1e-6;
  };
  bool solved = false;
  try {
    solved = cv::solvePnP(object_points, armor.points, camera_matrix_, distort_coeffs_,
                         rvec, tvec, false, cv::SOLVEPNP_IPPE);
  } catch (const cv::Exception &) { }
  if (!solved || !finite_pose()) {
    rvec = cv::Vec3d(0, 0, 0); tvec = cv::Vec3d(0, 0, 0);
    solved = cv::solvePnP(object_points, armor.points, camera_matrix_, distort_coeffs_,
                         rvec, tvec, false, cv::SOLVEPNP_ITERATIVE);
  }
  if (!solved || !finite_pose()) throw std::runtime_error("No finite front-facing game panel pose");

  }

  Eigen::Vector3d xyz_in_camera;
  cv::cv2eigen(tvec, xyz_in_camera);
  armor.xyz_in_gimbal = R_camera2gimbal_ * xyz_in_camera + t_camera2gimbal_;
  armor.xyz_in_world = R_gimbal2world_ * armor.xyz_in_gimbal;

  cv::Mat rmat;
  cv::Rodrigues(rvec, rmat);
  Eigen::Matrix3d R_armor2camera;
  cv::cv2eigen(rmat, R_armor2camera);
  Eigen::Matrix3d R_armor2gimbal = R_camera2gimbal_ * R_armor2camera;
  Eigen::Matrix3d R_armor2world = R_gimbal2world_ * R_armor2gimbal;
  armor.ypr_in_gimbal = tools::eulers(R_armor2gimbal, 2, 1, 0);
  armor.ypr_in_world = tools::eulers(R_armor2world, 2, 1, 0);

  armor.ypd_in_world = tools::xyz2ypd(armor.xyz_in_world);
  whuga::research::record_baseline_pnp_pose(armor);

  // 平衡不做yaw优化，因为pitch假设不成立
  auto is_balance = (armor.type == ArmorType::big) &&
                    (armor.name == ArmorName::three || armor.name == ArmorName::four ||
                     armor.name == ArmorName::five);
  if (is_balance) return;

  optimize_yaw(armor);
  whuga::research::record_observation_pose(armor);
  whuga::research::compute_pixel_covariance(armor,[&](const Eigen::Vector3d & xyz,double yaw) {
    return reproject_armor(xyz,yaw,armor.type,armor.name);
  });
}

std::vector<cv::Point2f> Solver::reproject_armor(
  const Eigen::Vector3d & xyz_in_world, double yaw, ArmorType type, ArmorName name) const
{
  auto sin_yaw = std::sin(yaw);
  auto cos_yaw = std::cos(yaw);

  const double pitch = 0.0;  // whugamaster's upright game panels
  auto sin_pitch = std::sin(pitch);
  auto cos_pitch = std::cos(pitch);

  // clang-format off
  const Eigen::Matrix3d R_armor2world {
    {cos_yaw * cos_pitch, -sin_yaw, cos_yaw * sin_pitch},
    {sin_yaw * cos_pitch,  cos_yaw, sin_yaw * sin_pitch},
    {         -sin_pitch,        0,           cos_pitch}
  };
  // clang-format on

  // get R_armor2camera t_armor2camera
  const Eigen::Vector3d & t_armor2world = xyz_in_world;
  Eigen::Matrix3d R_armor2camera =
    R_camera2gimbal_.transpose() * R_gimbal2world_.transpose() * R_armor2world;
  Eigen::Vector3d t_armor2camera =
    R_camera2gimbal_.transpose() * (R_gimbal2world_.transpose() * t_armor2world - t_camera2gimbal_);

  // get rvec tvec
  cv::Vec3d rvec;
  cv::Mat R_armor2camera_cv;
  cv::eigen2cv(R_armor2camera, R_armor2camera_cv);
  cv::Rodrigues(R_armor2camera_cv, rvec);
  cv::Vec3d tvec(t_armor2camera[0], t_armor2camera[1], t_armor2camera[2]);

  // reproject
  std::vector<cv::Point2f> image_points;
  const auto object_points = whuga::active_object_points();
  cv::projectPoints(object_points, rvec, tvec, camera_matrix_, distort_coeffs_, image_points);
  return image_points;
}

double Solver::oupost_reprojection_error(Armor armor, const double & pitch)
{
  // solve
  whuga::activate_geometry(armor);
  const auto object_points = whuga::active_object_points();

  cv::Vec3d rvec, tvec;
  if (whuga::research::use_pnp_hypotheses) {
    if(!whuga::research::choose_ippe_hypothesis(object_points,armor.points,camera_matrix_,distort_coeffs_,
      R_gimbal2world_*R_camera2gimbal_,R_gimbal2world_*t_camera2gimbal_,rvec,tvec))
      throw std::runtime_error("No finite positive-depth IPPE hypothesis");
  } else {
  // IPPE can return non-finite vectors for an exactly frontal four-point plane.
  // A visible game panel must not poison all later tracking through that result.
  auto finite_pose = [&]() {
    for (int i = 0; i < 3; ++i)
      if (!std::isfinite(rvec[i]) || !std::isfinite(tvec[i])) return false;
    return tvec[2] > 1e-6;
  };
  bool solved = false;
  try {
    solved = cv::solvePnP(object_points, armor.points, camera_matrix_, distort_coeffs_,
                         rvec, tvec, false, cv::SOLVEPNP_IPPE);
  } catch (const cv::Exception &) { }
  if (!solved || !finite_pose()) {
    rvec = cv::Vec3d(0, 0, 0); tvec = cv::Vec3d(0, 0, 0);
    solved = cv::solvePnP(object_points, armor.points, camera_matrix_, distort_coeffs_,
                         rvec, tvec, false, cv::SOLVEPNP_ITERATIVE);
  }
  if (!solved || !finite_pose()) throw std::runtime_error("No finite front-facing game panel pose");

  }

  Eigen::Vector3d xyz_in_camera;
  cv::cv2eigen(tvec, xyz_in_camera);
  armor.xyz_in_gimbal = R_camera2gimbal_ * xyz_in_camera + t_camera2gimbal_;
  armor.xyz_in_world = R_gimbal2world_ * armor.xyz_in_gimbal;

  cv::Mat rmat;
  cv::Rodrigues(rvec, rmat);
  Eigen::Matrix3d R_armor2camera;
  cv::cv2eigen(rmat, R_armor2camera);
  Eigen::Matrix3d R_armor2gimbal = R_camera2gimbal_ * R_armor2camera;
  Eigen::Matrix3d R_armor2world = R_gimbal2world_ * R_armor2gimbal;
  armor.ypr_in_gimbal = tools::eulers(R_armor2gimbal, 2, 1, 0);
  armor.ypr_in_world = tools::eulers(R_armor2world, 2, 1, 0);

  armor.ypd_in_world = tools::xyz2ypd(armor.xyz_in_world);
  whuga::research::record_baseline_pnp_pose(armor);

  auto yaw = armor.ypr_in_world[0];
  auto xyz_in_world = armor.xyz_in_world;

  auto sin_yaw = std::sin(yaw);
  auto cos_yaw = std::cos(yaw);

  auto sin_pitch = std::sin(pitch);
  auto cos_pitch = std::cos(pitch);

  // clang-format off
  const Eigen::Matrix3d _R_armor2world {
    {cos_yaw * cos_pitch, -sin_yaw, cos_yaw * sin_pitch},
    {sin_yaw * cos_pitch,  cos_yaw, sin_yaw * sin_pitch},
    {         -sin_pitch,        0,           cos_pitch}
  };
  // clang-format on

  // get R_armor2camera t_armor2camera
  const Eigen::Vector3d & t_armor2world = xyz_in_world;
  Eigen::Matrix3d _R_armor2camera =
    R_camera2gimbal_.transpose() * R_gimbal2world_.transpose() * _R_armor2world;
  Eigen::Vector3d t_armor2camera =
    R_camera2gimbal_.transpose() * (R_gimbal2world_.transpose() * t_armor2world - t_camera2gimbal_);

  // get rvec tvec
  cv::Vec3d _rvec;
  cv::Mat R_armor2camera_cv;
  cv::eigen2cv(_R_armor2camera, R_armor2camera_cv);
  cv::Rodrigues(R_armor2camera_cv, _rvec);
  cv::Vec3d _tvec(t_armor2camera[0], t_armor2camera[1], t_armor2camera[2]);

  // reproject
  std::vector<cv::Point2f> image_points;
  cv::projectPoints(object_points, _rvec, _tvec, camera_matrix_, distort_coeffs_, image_points);

  auto error = 0.0;
  for (int i = 0; i < 4; i++) error += cv::norm(armor.points[i] - image_points[i]);
  return error;
}

void Solver::optimize_yaw(Armor & armor) const
{
  if (whuga::research::observation_config.boundedYaw) {
    const double raw = armor.ypr_in_world[0];
    armor.yaw_raw = raw;
    armor.ypr_in_world[0] = whuga::research::bounded_yaw_search(armor,
      [&](double yaw,double inclined){return armor_reprojection_error(armor,yaw,inclined);});
    return;
  }

  // Upright game panels can be visible beyond the old camera +/-70deg window.
  // Keep the PnP candidate and compare the entire *visible* hemisphere around
  // the actual viewing ray. Tracker provides temporal plate association.
  const Eigen::Vector3d relative = armor.xyz_in_world;
  const double ray = std::atan2(relative.y(), relative.x());
  const double raw = armor.ypr_in_world[0];
  double best_yaw = raw;
  double min_error = 1e100;
  auto consider = [&](double yaw) {
    yaw = tools::limit_rad(yaw);
    if (std::cos(tools::limit_rad(yaw - ray)) <= 0) return;
    ++whuga::research::observation_stats.yawEvaluations;
    const double error = armor_reprojection_error(armor, yaw, yaw - ray);
    if (std::isfinite(error) && error + 1e-6 < min_error) {
      min_error = error;
      best_yaw = yaw;
    }
  };
  consider(raw);
  if (min_error < .01) {
    ++whuga::research::observation_stats.rawFastReturns;
    armor.yaw_raw = raw;
    return;
  }
  for (int i = -179; i <= 179; ++i) consider(ray + i * CV_PI / 360.0);
  const double coarse = best_yaw;
  for (int i = -10; i <= 10; ++i) consider(coarse + i * CV_PI / 3600.0);
  if (!std::isfinite(min_error) || min_error == 1e100)
    throw std::runtime_error("No visible game panel pose");
  armor.yaw_raw = raw;
  armor.ypr_in_world[0] = best_yaw;
}

double Solver::armor_reprojection_error(
  const Armor & armor, double yaw, const double & inclined) const
{
  auto image_points = reproject_armor(armor.xyz_in_world, yaw, armor.type, armor.name);
  auto error = 0.0;
  for (int i = 0; i < 4; i++) error += cv::norm(armor.points[i] - image_points[i]);
  // auto error = SJTU_cost(image_points, armor.points, inclined);

  return error;
}

// 世界坐标到像素坐标的转换
std::vector<cv::Point2f> Solver::world2pixel(const std::vector<cv::Point3f> & worldPoints)
{
  Eigen::Matrix3d R_world2camera = R_camera2gimbal_.transpose() * R_gimbal2world_.transpose();
  Eigen::Vector3d t_world2camera = -R_camera2gimbal_.transpose() * t_camera2gimbal_;

  cv::Mat rvec;
  cv::Mat tvec;
  cv::eigen2cv(R_world2camera, rvec);
  cv::eigen2cv(t_world2camera, tvec);

  std::vector<cv::Point3f> valid_world_points;
  for (const auto & world_point : worldPoints) {
    Eigen::Vector3d world_point_eigen(world_point.x, world_point.y, world_point.z);
    Eigen::Vector3d camera_point = R_world2camera * world_point_eigen + t_world2camera;

    if (camera_point.z() > 0) {
      valid_world_points.push_back(world_point);
    }
  }
  // 如果没有有效点，返回空vector
  if (valid_world_points.empty()) {
    return std::vector<cv::Point2f>();
  }
  std::vector<cv::Point2f> pixelPoints;
  cv::projectPoints(valid_world_points, rvec, tvec, camera_matrix_, distort_coeffs_, pixelPoints);
  return pixelPoints;
}
}  // namespace auto_aim