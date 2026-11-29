#pragma once
#include "tasks/auto_aim/armor.hpp"

namespace whuga {
void clear_geometry();
void register_geometry(const auto_aim::Armor& armor, double width, double height);
void activate_geometry(const auto_aim::Armor& armor);
std::vector<cv::Point3f> active_object_points();
// The original Solver has a rotating frame but no translating camera origin.
// These game-only transforms add/remove the public observer position in auto XYZ.
void set_observer_position(const Eigen::Vector3d& position);
Eigen::Vector3d observer_position();
Eigen::Vector3d world_position(const Eigen::Vector3d& relative);
Eigen::Vector3d camera_relative_position(const Eigen::Vector3d& world);
void begin_planning(const Eigen::Vector3d& origin);
Eigen::Vector3d planning_position(const Eigen::Vector3d& world);
void record_flight_time(double seconds);
double planning_flight_time();
}
