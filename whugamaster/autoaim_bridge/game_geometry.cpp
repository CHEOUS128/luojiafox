#include "game_geometry.hpp"
#include <stdexcept>
#include <unordered_map>

namespace whuga {
namespace {
struct Geometry { double width, height; };
thread_local std::unordered_map<const auto_aim::Armor*, Geometry> geometries;
thread_local Geometry active{};
thread_local double flight_time = -1;
}
void clear_geometry() { geometries.clear(); active = {}; }
void register_geometry(const auto_aim::Armor& armor, double width, double height) {
  geometries.emplace(&armor, Geometry{width, height});
}
void activate_geometry(const auto_aim::Armor& armor) {
  const auto found = geometries.find(&armor);
  if (found == geometries.end()) throw std::runtime_error("missing game observation dimensions");
  active = found->second;
}
std::vector<cv::Point3f> active_object_points() {
  if (!(active.width > 0 && active.height > 0)) throw std::runtime_error("inactive game geometry");
  const float w = static_cast<float>(active.width / 2.0), h = static_cast<float>(active.height / 2.0);
  return {{0, w, h}, {0, -w, h}, {0, -w, -h}, {0, w, -h}};
}
void begin_planning() { flight_time = -1; }
void record_flight_time(double seconds) { flight_time = seconds; }
double planning_flight_time() { return flight_time; }
}
