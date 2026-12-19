#pragma once
#include "tasks/auto_aim/armor.hpp"

namespace whuga {
void clear_geometry();
void register_geometry(const auto_aim::Armor& armor, double width, double height);
void activate_geometry(const auto_aim::Armor& armor);
std::vector<cv::Point3f> active_object_points();
// Match the competition Solver's rotating, camera-origin reference. No map
// translation is accepted; tracking velocity is apparent relative motion.
void begin_planning();
void record_flight_time(double seconds);
double planning_flight_time();
}
