// Game-only, line-delimited JSON observation worker. No image inference, camera,
// network, serial, hardware controller or firing output. Optional prediction is
// solely for whugamaster's virtual projectile and optical camera angles.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <list>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
#include <windows.h>
#include <nlohmann/json.hpp>
#include <yaml-cpp/yaml.h>
#include "game_geometry.hpp"
#include "game_adaptive.hpp"
#include "game_quality.hpp"
#include "game_planner.hpp"
#ifdef WHUGA_RESEARCH_OBSERVATION
#include "game_observation_research.hpp"
#endif
#ifdef WHUGA_RESEARCH_PNP_HYPOTHESIS
#include "game_pnp_hypothesis.hpp"
#endif
#ifdef WHUGA_RESEARCH_UV
#include "game_uv_research.hpp"
#endif
#ifdef WHUGA_RESEARCH_UV_IMM
#include "game_uv_imm.hpp"
#endif
#ifdef WHUGA_RESEARCH_UV_JOINT
#include "game_uv_joint.hpp"
#endif
#ifdef WHUGA_RESEARCH_UV_PLATE
#include "game_plate_choice.hpp"
#endif
#ifdef WHUGA_RESEARCH_MEASUREMENT
#include "game_measurement_research.hpp"
#endif
#ifdef WHUGA_RESEARCH_GEOMETRY
#include "game_solver_research.hpp"
#endif
#ifdef WHUGA_RESEARCH_INTERCEPT
#include "game_intercept.hpp"
#endif
#include "tasks/auto_aim/solver.hpp"
#include "tasks/auto_aim/tracker.hpp"

using Json = nlohmann::json;
namespace fs = std::filesystem;
namespace {
constexpr const char* kSchema = "whuga-observation-v1";
constexpr const char* kBuild = "whuga-game-original-input-20261129-v6";
const char* worker_build() {
#ifdef WHUGA_RESEARCH_UV_JOINT
  if(whuga::uvjoint::config.joint||whuga::uvjoint::config.schmidt)return "whuga-game-uv-joint-research-20261202-v1";
#endif
#ifdef WHUGA_RESEARCH_UV_PLATE
  if(whuga::plate::mode==whuga::plate::Mode::face_on)return "whuga-game-uv-face-on-research-20261202-v2";
  if(whuga::plate::mode==whuga::plate::Mode::observed_visible)return "whuga-game-uv-observed-visible-research-20261202-v2";
#endif
#ifdef WHUGA_RESEARCH_PNP_HYPOTHESIS
  if(whuga::research::use_pnp_hypotheses)return "whuga-game-pnp-hypotheses-20261202-v1";
#endif
#ifdef WHUGA_RESEARCH_UV_IMM
  if(whuga::imm::config.enabled)return "whuga-game-uv-imm-research-20261202-v3";
#endif
#ifdef WHUGA_RESEARCH_OBSERVATION
  return whuga::research::observation_build();
#endif
#ifdef WHUGA_RESEARCH_UV
  if(whuga::uv::config.enabled)return "whuga-game-uv-research-20261202-v1";
#endif
#ifdef WHUGA_RESEARCH_MEASUREMENT
  if (whuga::research::measurement_config.scaled)
    return "whuga-game-measurement-research-20261202-v1";
#endif
#ifdef WHUGA_RESEARCH_INTERCEPT
  if (whuga::research::iterative_intercept)
    return "whuga-game-intercept-research-20261202-v1";
#endif
#ifdef WHUGA_RESEARCH_GEOMETRY
  if (whuga::research::use_sqpnp)
    return "whuga-game-pnp-sqpnp-research-20261202-v1";
#endif
  return kBuild;
}
constexpr const char* kInputProfile = "competition-observation-v1";
constexpr double kPi = 3.14159265358979323846;
constexpr double kWidth = 1280, kHeight = 1024;

double number(const Json& node, const char* key, double low, double high) {
  if (!node.contains(key) || !node.at(key).is_number()) throw std::runtime_error(std::string("missing numeric ") + key);
  const double value = node.at(key).get<double>();
  if (!std::isfinite(value) || value < low || value > high) throw std::runtime_error(std::string("out of range ") + key);
  return value;
}
double scalar(const Json& node, double low, double high) {
  if (!node.is_number()) throw std::runtime_error("non-numeric coordinate");
  const double value = node.get<double>();
  if (!std::isfinite(value) || value < low || value > high) throw std::runtime_error("out of range coordinate");
  return value;
}
void keys(const Json& node, std::initializer_list<const char*> allowed) {
  if (!node.is_object()) throw std::runtime_error("expected protocol object");
  for (auto it = node.begin(); it != node.end(); ++it)
    if (std::none_of(allowed.begin(), allowed.end(), [&](const char* key) {return it.key() == key;}))
      throw std::runtime_error("unapproved observation field: " + it.key());
}
// TinyMPC's original error/verbose streams must not enter the JSON channel.
struct PlannerStderr {
  std::streambuf* previous = std::cout.rdbuf(std::cerr.rdbuf());
  ~PlannerStderr() {std::cout.rdbuf(previous);}
};
std::string session_id(const Json& frame) {
  const auto session = frame.at("session").get<std::string>();
  if (session.size() != 32 || !std::all_of(session.begin(), session.end(), [](unsigned char c) {
    return c >= '0' && c <= '9' || c >= 'a' && c <= 'f' || c >= 'A' && c <= 'F';
  })) throw std::runtime_error("session must contain 32 hexadecimal characters");
  return session;
}
auto_aim::ArmorName armor_name(int value) {
  switch (value) {
    case 1: return auto_aim::one;
    case 2: return auto_aim::two;
    case 3: return auto_aim::three;
    case 4: return auto_aim::four;
    case 5: return auto_aim::five;
    case 7: return auto_aim::sentry;
    case 8: return auto_aim::outpost;
    case 9: return auto_aim::base;
    default: throw std::runtime_error("unsupported game armor number");
  }
}
int game_number(auto_aim::ArmorName name) {
  switch (name) {
    case auto_aim::one: return 1;
    case auto_aim::two: return 2;
    case auto_aim::three: return 3;
    case auto_aim::four: return 4;
    case auto_aim::five: return 5;
    case auto_aim::sentry: return 7;
    case auto_aim::outpost: return 8;
    case auto_aim::base: return 9;
    default: return 0;
  }
}
Json vec3(const Eigen::Vector3d& value) {
  if (!value.allFinite()) throw std::runtime_error("non-finite estimate");
  return {value.x(), value.y(), value.z()};
}

struct Camera {
  double width, height, fx, fy, cx, cy;
  bool operator==(const Camera& other) const {
    return width == other.width && height == other.height && fx == other.fx && fy == other.fy && cx == other.cx && cy == other.cy;
  }
};
struct Observation {
  std::vector<cv::Point2f> points;
  auto_aim::Color color;
  auto_aim::ArmorName name;
  auto_aim::ArmorType type;
  double width, height;
};
struct Frame {
  struct Prediction {double speed, gravity, delay;};
  std::string session;
  int seq;
  double time, yaw, pitch;
  bool reset;
  Camera camera;
  std::optional<Prediction> prediction;
  std::vector<Observation> observations;
};
Frame parse_frame(const Json& node) {
  if (!node.is_object() || node.value("schema", "") != kSchema) throw std::runtime_error("unsupported schema");
  keys(node, {"schema","session","seq","time","reset","camera","yaw","pitch","armors","prediction"});
  Frame frame{};
  frame.session = session_id(node);
  if (!node.at("seq").is_number_integer()) throw std::runtime_error("seq must be an integer");
  const auto seq = node.at("seq").get<int64_t>();
  if (seq < 0 || seq > 2147483647) throw std::runtime_error("seq out of range");
  frame.seq = static_cast<int>(seq);
  frame.time = number(node, "time", 0, 86400);
  frame.yaw = number(node, "yaw", -1000 * kPi, 1000 * kPi);
  frame.pitch = number(node, "pitch", -kPi / 2, kPi / 2);
  frame.reset = node.value("reset", false);
  if (node.contains("prediction")) {
    const auto& p = node.at("prediction");
    keys(p, {"speed","gravity","delaySeconds"});
    Frame::Prediction value{number(p, "speed", 22, 22), number(p, "gravity", 9.7833, 9.7833),
      number(p, "delaySeconds", 0, .5)};
    frame.prediction = value;
  }
  const auto& camera = node.at("camera");
  keys(camera, {"width","height","fx","fy","cx","cy"});
  frame.camera = {number(camera, "width", 1, 16384), number(camera, "height", 1, 16384),
    number(camera, "fx", .001, 10000000), number(camera, "fy", .001, 10000000),
    number(camera, "cx", -32768, 32768), number(camera, "cy", -32768, 32768)};
  const auto& armors = node.at("armors");
  if (!armors.is_array() || armors.size() > 64) throw std::runtime_error("armors must be an array of at most 64 observations");
  for (const auto& armor : armors) {
    keys(armor, {"points","color","number","type","width","height"});
    Observation value{};
    const auto color = armor.at("color").get<std::string>();
    if (color != "blue" && color != "red") throw std::runtime_error("invalid armor color");
    value.color = color == "red" ? auto_aim::red : auto_aim::blue;
    value.name = armor_name(armor.at("number").get<int>());
    const auto type = armor.at("type").get<std::string>();
    if (type != "small" && type != "big") throw std::runtime_error("invalid armor type");
    value.type = type == "big" ? auto_aim::big : auto_aim::small;
    value.width = number(armor, "width", .0001, 10);
    value.height = number(armor, "height", .0001, 10);
    const auto& points = armor.at("points");
    if (!points.is_array() || points.size() != 4) throw std::runtime_error("exactly four points are required");
    for (const auto& point : points) {
      if (!point.is_array() || point.size() != 2) throw std::runtime_error("point must contain [u,v]");
      value.points.emplace_back(
        static_cast<float>(scalar(point[0], -100000, 100000) * kWidth / frame.camera.width),
        static_cast<float>(scalar(point[1], -100000, 100000) * kHeight / frame.camera.height));
    }
    // Four points are an ordered quadrilateral, never its axis-aligned box.
    double sign = 0;
    for (int i = 0; i < 4; ++i) {
      const auto a = value.points[(i + 1) % 4] - value.points[i];
      const auto b = value.points[(i + 2) % 4] - value.points[(i + 1) % 4];
      const double cross = a.x * b.y - a.y * b.x;
      if (std::abs(cross) < 1e-5 || sign * cross < 0) throw std::runtime_error("degenerate or unordered four points");
      sign = cross;
    }
    frame.observations.push_back(std::move(value));
  }
  return frame;
}

struct RuntimeDirectory {
  fs::path previous, folder;
  RuntimeDirectory() {
    std::vector<wchar_t> module(32768);
    const auto length = GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size()));
    if (!length || length >= module.size()) throw std::runtime_error("cannot locate worker executable");
    previous = fs::current_path();
    folder = fs::path(std::wstring(module.data(), length)).parent_path() / "runtime" / std::to_string(GetCurrentProcessId());
    fs::create_directories(folder);
    // The original yaml-cpp callers use narrow file names. An ASCII relative
    // name from a Unicode-aware working directory also works on Chinese paths.
    fs::current_path(folder);
  }
  ~RuntimeDirectory() {
    std::error_code ignored;
    fs::current_path(previous, ignored);
    fs::remove_all(folder, ignored);
  }
};

class Worker {
  whuga::HitCalibration calibration_;
  std::string session_;
  Camera camera_{};
  auto_aim::Color color_ = auto_aim::red;
  std::unique_ptr<auto_aim::Solver> solver_;
  std::unique_ptr<auto_aim::Tracker> tracker_;
  std::unique_ptr<auto_aim::Planner> planner_;
  int last_seq_ = -1;
  double last_time_ = -1;
  void ensure_planner() {
    if (planner_) return;
    // Read the source configuration copied by CMake, via a Unicode-aware stream.
    // Only numerical MPC costs/limits and its unused fire threshold are reused;
    // ideal game angles have no old calibration offset or hidden extra delay.
    std::ifstream original(fs::path("..") / ".." / "planner-standard3.yaml", std::ios::binary);
    if (!original) throw std::runtime_error("missing copied original Planner configuration");
    const auto source = YAML::Load(original);
    YAML::Node config;
    for (const auto* key : {"max_yaw_acc", "Q_yaw", "R_yaw", "max_pitch_acc", "Q_pitch", "R_pitch", "fire_thresh", "decision_speed"}) {
      if (!source[key].IsDefined()) throw std::runtime_error(std::string("missing original Planner setting ") + key);
      config[key] = YAML::Clone(source[key]);
    }
    config["yaw_offset"] = 0;
    config["pitch_offset"] = 0;
    config["high_speed_delay_time"] = 0;
    config["low_speed_delay_time"] = 0;
    config["use_ultra_spin_fire_gate"] = false;
    {
      std::ofstream out("game-planner.yaml", std::ios::binary | std::ios::trunc);
      if (!out) throw std::runtime_error("cannot create local game Planner configuration");
      out << config << '\n';
    }
    PlannerStderr stderr_scope;
    planner_ = std::make_unique<auto_aim::Planner>("game-planner.yaml");
  }
  void configure(const Frame& frame, auto_aim::Color color) {
#ifdef WHUGA_RESEARCH_OBSERVATION
    whuga::research::reset_observation_history();
#endif
    tracker_.reset();
    solver_.reset();
    YAML::Node config;
    config["enemy_color"] = color == auto_aim::red ? "red" : "blue";
    config["min_detect_count"] = 5;
    config["max_temp_lost_count"] = 15;
    config["outpost_max_temp_lost_count"] = 75;
    config["game_confirm_seconds"] = .12;
    config["game_loss_grace_seconds"] = .18;
    config["game_reset_gap_seconds"] = .35;
    config["R_gimbal2imubody"] = std::vector<double>{1,0,0,0,1,0,0,0,1};
    config["R_camera2gimbal"] = std::vector<double>{0,0,1,-1,0,0,0,-1,0};
    config["t_camera2gimbal"] = std::vector<double>{0,0,0};
    config["camera_matrix"] = std::vector<double>{
      frame.camera.fx * kWidth / frame.camera.width, 0, frame.camera.cx * kWidth / frame.camera.width,
      0, frame.camera.fy * kHeight / frame.camera.height, frame.camera.cy * kHeight / frame.camera.height,
      0,0,1};
    config["distort_coeffs"] = std::vector<double>{0,0,0,0,0};
    {
      std::ofstream out("game-camera.yaml", std::ios::binary | std::ios::trunc);
      if (!out) throw std::runtime_error("cannot create local game camera configuration");
      out << config << '\n';
    }
    solver_ = std::make_unique<auto_aim::Solver>("game-camera.yaml");
    tracker_ = std::make_unique<auto_aim::Tracker>("game-camera.yaml", *solver_);
    camera_ = frame.camera;
    color_ = color;
    session_ = frame.session;
  }
public:
  Json process(const Frame& frame) {
    const auto start = std::chrono::steady_clock::now();
#ifdef WHUGA_RESEARCH_PNP_HYPOTHESIS
    whuga::research::begin_pnp_hypothesis_frame();
#endif
#ifdef WHUGA_RESEARCH_OBSERVATION
    whuga::research::begin_observation_frame(frame.time,frame.camera.width,frame.camera.height);
#endif
#ifdef WHUGA_RESEARCH_UV
    whuga::uv::begin_frame(frame.camera.width,frame.camera.height,frame.camera.fx,frame.camera.fy,
      frame.camera.cx,frame.camera.cy,frame.yaw,frame.pitch);
#endif
#ifdef WHUGA_RESEARCH_UV_JOINT
    whuga::uvjoint::begin_frame();
#endif
#ifdef WHUGA_RESEARCH_GEOMETRY
    whuga::research::begin_solver_frame();
#endif
    if (!session_.empty() && session_ != frame.session && !frame.reset) throw std::runtime_error("session change requires reset");
    if (session_ == frame.session && !frame.reset && (frame.seq <= last_seq_ || frame.time <= last_time_)) throw std::runtime_error("seq and simulated time must increase");
    const auto color = frame.observations.empty() ? color_ : frame.observations.front().color;
    if (std::any_of(frame.observations.begin(), frame.observations.end(), [&](const Observation& value) {return value.color != color;})) throw std::runtime_error("send only one enemy color per frame");
    if (!tracker_ || frame.reset || session_ != frame.session || !(camera_ == frame.camera) || color_ != color) configure(frame, color);
    solver_->set_R_gimbal2world(Eigen::AngleAxisd(-frame.yaw, Eigen::Vector3d::UnitZ()) * Eigen::AngleAxisd(-frame.pitch, Eigen::Vector3d::UnitY()));
    std::list<auto_aim::Armor> armors;
    whuga::clear_geometry();
    for (const auto& observation : frame.observations) {
      float left = observation.points[0].x, right = left, top = observation.points[0].y, bottom = top;
      for (const auto& point : observation.points) {left = std::min(left, point.x); right = std::max(right, point.x); top = std::min(top, point.y); bottom = std::max(bottom, point.y);}
      armors.emplace_back(observation.color == auto_aim::blue ? 0 : 1, 3, 1.f,
        cv::Rect(static_cast<int>(left), static_cast<int>(top), std::max(1, static_cast<int>(right-left)), std::max(1, static_cast<int>(bottom-top))), observation.points);
      auto& armor = armors.back();
      armor.color = observation.color;
      armor.name = observation.name;
      armor.type = observation.type;
      whuga::register_geometry(armor, observation.width, observation.height);
    }
    // Only simulated frame time advances tracking; wall time is diagnostics.
    const auto time = std::chrono::steady_clock::time_point{} + std::chrono::microseconds(static_cast<int64_t>(frame.time * 1000000));
    const auto targets = tracker_->track(armors, time);
    last_seq_ = frame.seq;
    last_time_ = frame.time;
    Json result = {{"schema", kSchema}, {"build", worker_build()}, {"source", "luojiafox-cpp-game-geometry"}, {"seq", frame.seq}, {"time", frame.time},
      {"status", tracker_->state()}, {"valid", false}, {"observationCount", frame.observations.size()}};
    result["inputProfile"] = kInputProfile;
    result["coordinateFrame"] = "rotation-stabilized-camera-origin";
    result["velocityMeaning"] = "apparent relative motion; observer and target translation are not separated";
    result["predictionApplied"] = false;
    result["matchedThisFrame"] = tracker_->matched_this_frame();
    const double match_age = tracker_->last_match_age();
    result["lastMatchAge"] = std::isfinite(match_age) ? Json(match_age) : Json(nullptr);
    result["controlEligible"] = false;
    result["trackingMode"] = whuga::adaptive_config.enabled ? "adaptive" : "baseline";
    result["motionGate"] = whuga::adaptive_config.motion_gate;
#ifdef WHUGA_RESEARCH_MEASUREMENT
    result["measurementDiagnostics"] = {
      {"version", "fixed-measurement-research-v1"},
      {"mode", whuga::research::measurement_config.scaled ? "scaled" : "baseline"},
      {"positionSigmaMetres", whuga::research::measurement_position_sigma()},
      {"yawSigmaDegrees", whuga::research::measurement_yaw_sigma() * 180. / kPi},
      {"meaning", "fixed R ablation; not pixel covariance propagation or true noise input"}};
#endif
    result["quality"] = {{"valid",false},{"calibrated",false},{"probability",nullptr},
      {"level","unknown"},{"reason","not_tracking"},{"profileId",""}};
    if (!targets.empty()) {
      const auto& target = targets.front();
#ifdef WHUGA_RESEARCH_UV_IMM
      result["motionDiagnostics"]={{"model",whuga::imm::config.enabled?"two-CV-IMM":"UV-CV-baseline"},
        {"weights",target.uv_imm_weights()},{"geometryResets",target.uv_imm_geometry_resets()},
        {"invalidBranches",target.uv_imm_invalid_branches()},{"allBranchesInvalid",target.uv_imm_all_branches_invalid()},
        {"lastUpdateValid",target.uv_imm_last_update_valid()},
        {"turnRateConstraints",target.uv_imm_turn_rate_constraints()},
        {"lowQ",whuga::imm::config.lowQ},{"highQ",whuga::imm::config.highQ},{"switchRatePerSecond",whuga::imm::config.switchRate}};
#endif
      const auto state = target.ekf_x();
      const auto positions = target.armor_xyza_list();
      if (!state.allFinite() || positions.empty()) throw std::runtime_error("non-finite or empty target estimate");
      const int selected = std::clamp(target.last_id, 0, static_cast<int>(positions.size()) - 1);
      const Eigen::Vector3d position = positions[selected].head<3>();
      const Eigen::Vector3d relative = position;
      if (!position.allFinite() || relative.norm() < 1e-6) throw std::runtime_error("invalid estimated game position");
      result["valid"] = true;
      result["yaw"] = -std::atan2(relative.y(), relative.x());
      result["pitch"] = std::atan2(relative.z(), std::hypot(relative.x(), relative.y()));
      result["position"] = vec3(position);
      result["center"] = {state[0], state[2], state[4]};
      result["velocity"] = {state[1], state[3], state[5]};
      result["number"] = game_number(target.name);
      result["innovation"] = {{"valid",target.ekf().prior_valid},
        {"nis",target.ekf().prior_valid ? Json(target.ekf().prior_nis) : Json(nullptr)},
        {"dimensions",target.ekf().prior_dimensions},{"kind","prior_innovation"}};
      result["adaptiveQScale"] = target.adaptive_q_scale();
      result["selectedArmor"] = selected;
      result["armors"] = Json::array();
      for (const auto& xyza : positions) result["armors"].push_back(vec3(xyza.head<3>()));
      if (frame.prediction) {
        ensure_planner();
        auto planning_target = target;
#ifdef WHUGA_RESEARCH_UV_IMM
        if(whuga::imm::config.enabled)planning_target.use_forecast_only();
#endif
        planning_target.predict(frame.prediction->delay);
        whuga::begin_planning();
#ifdef WHUGA_RESEARCH_UV_PLATE
        whuga::plate::begin_plan(frame.reset||whuga::uv::stats.pnpCalls>0);
#endif
#ifdef WHUGA_RESEARCH_INTERCEPT
        whuga::research::reset_planner_diagnostics();
#endif
        auto_aim::Plan plan{};
        {
          PlannerStderr stderr_scope;
          // Use the by-value overload: optional<Target> would read wall time.
          plan = planner_->plan(planning_target, frame.prediction->speed);
        }
#ifdef WHUGA_RESEARCH_UV_PLATE
        const auto & plate_trace=whuga::plate::trace;
        result["plateChoiceDiagnostics"]={{"mode",whuga::plate::mode_name()},
          {"previousReferenceBoard",plate_trace.previousReferenceBoard},{"observedBoard",plate_trace.observedBoard},
          {"referenceBoard",plate_trace.referenceBoard},
          {"sampleBoards",std::vector<int>(plate_trace.boards.begin(),plate_trace.boards.begin()+plate_trace.sampleCount)},
          {"sampleFacings",std::vector<double>(plate_trace.facings.begin(),plate_trace.facings.begin()+plate_trace.sampleCount)},
          {"sampleAnchorUsed",std::vector<bool>(plate_trace.anchorUsed.begin(),plate_trace.anchorUsed.begin()+plate_trace.sampleCount)}};
#endif
#ifdef WHUGA_RESEARCH_INTERCEPT
        const auto & pd = whuga::research::planner_diagnostics;
        result["plannerDiagnostics"] = {
          {"schema", "whuga-planner-research-v1"},
          {"interceptMode", whuga::research::iterative_intercept ? "iterative" : "baseline"},
          {"interceptConverged", pd.intercept.converged}, {"interceptReason", pd.intercept.reason},
          {"interceptIterations", pd.intercept.iterations},
          {"initialFlightSeconds", pd.initialFlightSeconds},
          {"interceptSeconds", pd.intercept.seconds},
          {"interceptResidualSeconds", pd.intercept.residualSeconds},
          {"referenceFlightResidualSeconds", pd.referenceFlightResidualSeconds},
          {"interceptEstimatedBoard", pd.interceptBoard},
          {"referenceEstimatedBoard", pd.referenceBoard},
          {"referenceSampleBoards", std::vector<int>(pd.referenceBoards.begin(), pd.referenceBoards.begin() + pd.sampleCount)},
          {"identitySource", "estimated Target geometry; not Tracker::last_id or engine identity"}};
#endif
        result["source"] = "luojiafox-cpp-game-geometry-planner";
        result["predictionApplied"] = true;
        result["predictionDelaySeconds"] = frame.prediction->delay;
        result["planningTime"] = frame.time + frame.prediction->delay;
        result["projectileSpeed"] = frame.prediction->speed;
        result["gravity"] = frame.prediction->gravity;
        result["plannerConfigSource"] = "autoaim/my_lf_INF_20261025/configs/standard3.yaml; game offsets=0; delay supplied in simulated seconds";
        result["planControl"] = plan.control;
        result["valid"] = plan.control;
        if (plan.control) {
          if (!std::isfinite(plan.yaw) || !std::isfinite(plan.pitch) || !std::isfinite(plan.target_yaw) || !std::isfinite(plan.target_pitch)) throw std::runtime_error("non-finite game Planner output");
          result["yaw"] = -plan.yaw;
          result["pitch"] = -plan.pitch;
           result["yawRate"] = -plan.yaw_vel;
           result["pitchRate"] = -plan.pitch_vel;
          result["predictedTargetYaw"] = -plan.target_yaw;
          result["predictedTargetPitch"] = -plan.target_pitch;
          result["predictionStatus"] = "ready";
          result["flightTime"] = whuga::planning_flight_time();
          result["flightTimeSource"] = "game wrapper records original Planner initial Trajectory estimate; not a Plan field";
#ifdef WHUGA_RESEARCH_INTERCEPT
          if (whuga::research::iterative_intercept)
            result["flightTimeSource"] = "research fixed-estimated-board intercept iteration; actual reference board also diagnosed";
#endif
          double width = 10, height = 10;
          for (const auto& observation:frame.observations) {
            width=std::min(width,observation.width);height=std::min(height,observation.height);
          }
          result["quality"] = whuga::estimate_quality(target,selected,width,height,
            whuga::planning_flight_time(),frame.prediction->delay+std::max(0.,match_age),
            frame.yaw,frame.pitch,-plan.target_yaw,-plan.target_pitch,
            position.norm(),
            tracker_->state()=="tracking" && tracker_->matched_this_frame() &&
              game_number(target.name)!=8 && game_number(target.name)!=9);
          result["quality"]["evaluatedAt"] = frame.time+frame.prediction->delay;
          result["quality"]["domain"] = "whugamaster-original-input-v2";
          result["quality"]["inputProfile"] = kInputProfile;
          result["quality"]["coordinateFrame"] = "rotation-stabilized-camera-origin";
          result["quality"]["trackingMode"] = whuga::adaptive_config.enabled ? "adaptive" : "baseline";
          result["quality"]["motionGate"] = whuga::adaptive_config.motion_gate;
          result["quality"]["workerBuild"] = worker_build();
          result["quality"]["targetNumber"] = game_number(target.name);
          result["quality"]["projectileSpeed"] = frame.prediction->speed;
          result["quality"]["gravity"] = frame.prediction->gravity;
          result["quality"]["referenceYaw"] = -plan.target_yaw;
          result["quality"]["referencePitch"] = -plan.target_pitch;
          result["quality"]["referenceYawRate"] = -plan.target_yaw_vel;
          result["quality"]["referencePitchRate"] = -plan.target_pitch_vel;
          result["quality"]["rateSource"] = "original-reference-trajectory-derivative";
          result["quality"]["observationAge"] = frame.prediction->delay+std::max(0.,match_age);
          result["quality"]["frameId"] = frame.seq;
          result["quality"]["captureTime"] = frame.time;
          result["quality"]["panelWidth"] = width;
          result["quality"]["panelHeight"] = height;
          calibration_.apply(result["quality"]);
        } else {
          result.erase("yaw"); result.erase("pitch");
          result["predictionStatus"] = "unsolvable";
        }
      }
    }
    result["controlEligible"] = result["valid"].get<bool>() &&
      (tracker_->state() == "tracking" || (tracker_->state() == "temp_lost" && match_age <= .18));
    result["processingMs"] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
#ifdef WHUGA_RESEARCH_OBSERVATION
    const auto & obs_stats=whuga::research::observation_stats;
    result["researchObservation"]={{"version","observation-research-v1"},
      {"gateCounterMeaning","candidate board hypotheses; angle/position counts are legacy-bound exceedances, not final frame rejections in Mahalanobis mode"},
      {"boundedYaw",whuga::research::observation_config.boundedYaw},
      {"pixelCovariance",whuga::research::observation_config.pixelCovariance},
      {"mahalanobis",whuga::research::observation_config.mahalanobis},{"huber",whuga::research::observation_config.huber},
      {"pixelSigma",whuga::research::observation_config.pixelSigma},
      {"jacobianStepScale",whuga::research::observation_config.jacobianStepScale},
      {"covarianceMeaning","approximate R from local upright-panel projection; not calibrated PnP/yaw estimator covariance"},
      {"yawEvaluations",obs_stats.yawEvaluations},{"localAccepted",obs_stats.localAccepted},
      {"globalFallbacks",obs_stats.globalFallbacks},{"rawFastReturns",obs_stats.rawFastReturns},
      {"covarianceComputed",obs_stats.covarianceComputed},{"covarianceDegenerate",obs_stats.covarianceDegenerate},
      {"covarianceMissing",obs_stats.covarianceMissing},{"covarianceMs",obs_stats.covarianceMs},
      {"associationHypotheses",obs_stats.associationHypotheses},{"angleRejected",obs_stats.angleRejected},
      {"positionRejected",obs_stats.positionRejected},{"noMatch",obs_stats.noMatch},{"accepted",obs_stats.accepted},
      {"usedVariance",obs_stats.usedVariance},{"finalUsedVariance",obs_stats.finalUsedVariance},
      {"solvedPoses",obs_stats.solvedPoses},{"conditions",obs_stats.conditions},{"gateNis",obs_stats.gateNis},
      {"mahalanobisRejected",obs_stats.mahalanobisRejected},{"robustUpdates",obs_stats.robustUpdates},
      {"downweightedComponents",obs_stats.downweightedComponents},{"invalidInnovationCovariance",obs_stats.invalidInnovationCovariance}};
#endif
#ifdef WHUGA_RESEARCH_UV
    const auto & uv_stats=whuga::uv::stats;
    result["uvDiagnostics"]={{"mode",whuga::uv::config.enabled?"pixel":"baseline"},
      {"sigmaPixels",whuga::uv::config.sigmaPixels},{"pnpCalls",uv_stats.pnpCalls},
      {"associations",uv_stats.associations},{"rejected",uv_stats.rejected},{"updates",uv_stats.updates},
      {"lastNis",uv_stats.lastNis},{"lastRmsPixels",uv_stats.lastRmsPixels},{"selectedEstimatedBoard",uv_stats.selectedEstimatedBoard}};
#endif
#ifdef WHUGA_RESEARCH_UV_JOINT
    const auto& joint_stats=whuga::uvjoint::stats;
    result["uvJointDiagnostics"]={{"joint",whuga::uvjoint::config.joint},{"schmidt",whuga::uvjoint::config.schmidt},
      {"sharedPoseRadians",whuga::uvjoint::config.sharedPoseRadians},{"sharedFocalRelative",whuga::uvjoint::config.sharedFocalRelative},
      {"sharedPrincipalPixels",whuga::uvjoint::config.sharedPrincipalPixels},{"inputObservations",joint_stats.inputObservations},
      {"duplicates",joint_stats.duplicates},{"ambiguousDuplicates",joint_stats.ambiguousDuplicates},
      {"hypotheses",joint_stats.hypotheses},{"rejected",joint_stats.rejected},{"assignedBoards",joint_stats.assignedBoards},
      {"usedBoards",joint_stats.usedBoards},{"uniquePixels",joint_stats.uniquePixels},{"dimensions",joint_stats.dimensions},
      {"jointUpdates",joint_stats.jointUpdates},{"schmidtUpdates",joint_stats.schmidtUpdates},
      {"independentGeometryRank",joint_stats.independentGeometryRank},{"nis",joint_stats.nis},{"rmsPixels",joint_stats.rmsPixels}};
#endif
#ifdef WHUGA_RESEARCH_GEOMETRY
    const auto & geometry_stats=whuga::research::solver_frame_stats;
    result["researchGeometry"]={{"version","geometry-research-v1"},
      {"pnpMethod",whuga::research::use_sqpnp ? "sqpnp" : "baseline-ippe"},
      {"fallbackMethod","iterative"},{"pnpCalls",geometry_stats.pnpCalls},
      {"fallbackCalls",geometry_stats.fallbackCalls},{"yawCalls",geometry_stats.yawCalls},
      {"solverCalls",geometry_stats.solverCalls},{"pnpMs",geometry_stats.pnpMs},
      {"yawMs",geometry_stats.yawMs},{"solverMs",geometry_stats.solverMs},
      {"pnpPoses",geometry_stats.pnpPoses}};
#endif
#ifdef WHUGA_RESEARCH_PNP_HYPOTHESIS
    result["pnpHypothesisDiagnostics"]={{"mode",whuga::research::use_pnp_hypotheses?"history":"baseline"},
      {"pixelCostMargin",4.},{"historyPositionScaleMetres",.25},{"historyYawScaleDegrees",20.},
      {"baselineRawPoses",whuga::research::baseline_pnp_poses},{"sets",Json::array()}};
    for(const auto & record:whuga::research::pnp_hypothesis_records) {
      Json row={{"selected",record.selected},{"minReprojection",record.minReprojection},
        {"historyUsed",record.historyUsed},{"ambiguous",record.ambiguous},{"baselineFallback",record.baselineFallback},
        {"fallbackValid",record.fallbackValid},{"fallbackPose",record.fallbackPose},
        {"reason",record.reason},{"candidates",Json::array()}};
      for(const auto & candidate:record.candidates)row["candidates"].push_back({{"index",candidate.index},
        {"finite",candidate.finite},{"positiveDepth",candidate.positiveDepth},{"pose",candidate.pose},
        {"pixelRmsInternal",candidate.pixelRms},{"normalizedPixelCost",candidate.pixelCost},
        {"historyDistance",candidate.historyDistance},{"historyYawDifference",candidate.historyYawDifference},
        {"rankScore",candidate.rankScore}});
      result["pnpHypothesisDiagnostics"]["sets"].push_back(std::move(row));
    }
#endif
    return result;
  }
  void discard() {tracker_.reset(); solver_.reset();}
};
}

int main(int argc, char** argv) {
  if (argc > 1 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "--version")) {
    std::cout << kBuild << "\nGame-only JSON-lines stdin/stdout: " << kSchema
      << "\nOriginal rotation-only camera origin; no observer position or velocity inputs; original Planner/TinyMPC/Trajectory."
      << "\nOnly virtual camera angles; no cameras, networking, serial ports or firing output.\n";
#ifdef WHUGA_RESEARCH_INTERCEPT
    std::cout << "Research-only build: --intercept=baseline|iterative (baseline default).\n"
      << "Planner diagnostics distinguish actual reference-board selection from Tracker::last_id.\n";
#endif
#ifdef WHUGA_RESEARCH_GEOMETRY
    std::cout << "Research-only build: --pnp=baseline|sqpnp (baseline default); geometry stage costs are diagnostics.\n";
#endif
#ifdef WHUGA_RESEARCH_OBSERVATION
    std::cout << "Research-only: --yaw-search=baseline|bounded --measurement=baseline|pixel --pixel-sigma=0.5 (fixed original-image pixel prior).\n"
      << "--association=baseline|mahalanobis --robust=baseline|huber --jacobian-step-scale=1.\n";
#endif
#ifdef WHUGA_RESEARCH_PNP_HYPOTHESIS
    std::cout << "Research-only: --pnp-choice=baseline|history; planar IPPE hypotheses, public geometry and past observed poses only.\n";
#endif
#ifdef WHUGA_RESEARCH_UV
    std::cout << "Research-only: --uv=baseline|pixel --uv-sigma-pixels=0.75.\n";
#endif
#ifdef WHUGA_RESEARCH_UV_PLATE
    std::cout << "Research-only: --plate-choice=nearest|face-on|observed-visible; non-nearest requires --uv=pixel.\n";
#endif
#ifdef WHUGA_RESEARCH_UV_JOINT
    std::cout << "Research-only: --uv-joint=baseline|stacked --uv-geometry=baseline|schmidt (both default baseline).\n"
      << "Shared sensor priors (default zero): --uv-shared-pose-deg=0 --uv-shared-focal-relative=0 --uv-shared-principal-pixels=0.\n";
#endif
    return 0;
  }
  try {
    RuntimeDirectory runtime;
    try {
      std::ifstream input(fs::path("..")/".."/"game-tracking.json");
      if(input) {
        Json config;input>>config;
        whuga::adaptive_config.enabled=config.value("mode","baseline")=="adaptive";
        whuga::adaptive_config.motion_gate=config.value("motionGate",false);
        whuga::adaptive_config.maximum=config.value("qMax",16.);
        whuga::adaptive_config.gain=config.value("gain",2.);
        whuga::adaptive_config.attack=config.value("attackSeconds",.025);
        whuga::adaptive_config.recovery=config.value("recoverySeconds",.2);
      }
    } catch(...) {throw std::runtime_error("invalid game-tracking.json");}
    for(int i=1;i<argc;++i) {
      const std::string option=argv[i];
      if(option=="--tracking=baseline")whuga::adaptive_config.enabled=false;
#ifdef WHUGA_RESEARCH_UV_JOINT
      else if(option=="--uv-joint=baseline")whuga::uvjoint::config.joint=false;
      else if(option=="--uv-joint=stacked")whuga::uvjoint::config.joint=true;
      else if(option=="--uv-geometry=baseline")whuga::uvjoint::config.schmidt=false;
      else if(option=="--uv-geometry=schmidt")whuga::uvjoint::config.schmidt=true;
      else if(option.rfind("--uv-shared-pose-deg=",0)==0||option.rfind("--uv-shared-focal-relative=",0)==0||option.rfind("--uv-shared-principal-pixels=",0)==0){
        const auto equals=option.find('=');const auto text=option.substr(equals+1);
        std::size_t end=0;const double value=std::stod(text,&end);
        if(end!=text.size())throw std::runtime_error("invalid shared sensor prior");
        if(option.rfind("--uv-shared-pose-deg=",0)==0)whuga::uvjoint::config.sharedPoseRadians=value*kPi/180.;
        else if(option.rfind("--uv-shared-focal-relative=",0)==0)whuga::uvjoint::config.sharedFocalRelative=value;
        else whuga::uvjoint::config.sharedPrincipalPixels=value;
      }
#endif
#ifdef WHUGA_RESEARCH_UV_PLATE
      else if(option=="--plate-choice=nearest")whuga::plate::mode=whuga::plate::Mode::nearest;
      else if(option=="--plate-choice=face-on")whuga::plate::mode=whuga::plate::Mode::face_on;
      else if(option=="--plate-choice=observed-visible")whuga::plate::mode=whuga::plate::Mode::observed_visible;
#endif
#ifdef WHUGA_RESEARCH_PNP_HYPOTHESIS
      else if(option=="--pnp-choice=baseline")whuga::research::use_pnp_hypotheses=false;
      else if(option=="--pnp-choice=history")whuga::research::use_pnp_hypotheses=true;
#endif
#ifdef WHUGA_RESEARCH_UV_IMM
      else if(option=="--motion-model=baseline")whuga::imm::config.enabled=false;
      else if(option=="--motion-model=imm")whuga::imm::config.enabled=true;
#endif
#ifdef WHUGA_RESEARCH_OBSERVATION
      else if(option=="--yaw-search=baseline")whuga::research::observation_config.boundedYaw=false;
      else if(option=="--yaw-search=bounded")whuga::research::observation_config.boundedYaw=true;
      else if(option=="--measurement=baseline")whuga::research::observation_config.pixelCovariance=false;
      else if(option=="--measurement=pixel")whuga::research::observation_config.pixelCovariance=true;
      else if(option=="--association=baseline")whuga::research::observation_config.mahalanobis=false;
      else if(option=="--association=mahalanobis")whuga::research::observation_config.mahalanobis=true;
      else if(option=="--robust=baseline")whuga::research::observation_config.huber=false;
      else if(option=="--robust=huber")whuga::research::observation_config.huber=true;
      else if(option.rfind("--pixel-sigma=",0)==0) {
        const auto text=option.substr(std::string("--pixel-sigma=").size());
        std::size_t end=0;const double value=std::stod(text,&end);
        if(end!=text.size())throw std::runtime_error("invalid pixel sigma");
        whuga::research::observation_config.pixelSigma=value;
      }
      else if(option.rfind("--jacobian-step-scale=",0)==0) {
        const auto text=option.substr(std::string("--jacobian-step-scale=").size());
        std::size_t end=0;const double value=std::stod(text,&end);
        if(end!=text.size())throw std::runtime_error("invalid Jacobian step scale");
        whuga::research::observation_config.jacobianStepScale=value;
      }
#endif
#ifdef WHUGA_RESEARCH_UV
      else if(option=="--uv=baseline")whuga::uv::config.enabled=false;
      else if(option=="--uv=pixel")whuga::uv::config.enabled=true;
      else if(option.rfind("--uv-sigma-pixels=",0)==0) {
        const auto text=option.substr(std::string("--uv-sigma-pixels=").size());
        std::size_t end=0;const double value=std::stod(text,&end);
        if(end!=text.size())throw std::runtime_error("invalid UV pixel sigma");
        whuga::uv::config.sigmaPixels=value;
      }
#endif
#ifdef WHUGA_RESEARCH_MEASUREMENT
      else if(option=="--measurement=baseline")whuga::research::measurement_config.scaled=false;
      else if(option=="--measurement=scaled")whuga::research::measurement_config.scaled=true;
      else if(option.rfind("--measurement-position-sigma=",0)==0) {
        const auto text=option.substr(std::string("--measurement-position-sigma=").size());
        std::size_t end=0; const double value=std::stod(text,&end);
        if(end!=text.size()) throw std::runtime_error("invalid measurement position sigma");
        whuga::research::measurement_config.positionSigmaMetres=value;
      }
      else if(option.rfind("--measurement-yaw-sigma-deg=",0)==0) {
        const auto text=option.substr(std::string("--measurement-yaw-sigma-deg=").size());
        std::size_t end=0; const double value=std::stod(text,&end);
        if(end!=text.size()) throw std::runtime_error("invalid measurement yaw sigma");
        whuga::research::measurement_config.yawSigmaDegrees=value;
      }
#endif
#ifdef WHUGA_RESEARCH_GEOMETRY
      else if(option=="--pnp=baseline")whuga::research::use_sqpnp=false;
      else if(option=="--pnp=sqpnp")whuga::research::use_sqpnp=true;
#endif
#ifdef WHUGA_RESEARCH_INTERCEPT
      else if(option=="--intercept=baseline")whuga::research::iterative_intercept=false;
      else if(option=="--intercept=iterative")whuga::research::iterative_intercept=true;
#endif
      else if(option=="--tracking=adaptive")whuga::adaptive_config.enabled=true;
      else if(option=="--motion-gate")whuga::adaptive_config.motion_gate=true;
      else if(option=="--no-motion-gate")whuga::adaptive_config.motion_gate=false;
      else if(option.rfind("--q-max=",0)==0)whuga::adaptive_config.maximum=std::stod(option.substr(8));
      else if(option.rfind("--q-gain=",0)==0)whuga::adaptive_config.gain=std::stod(option.substr(9));
      else if(option.rfind("--q-attack=",0)==0)whuga::adaptive_config.attack=std::stod(option.substr(11));
      else if(option.rfind("--q-recovery=",0)==0)whuga::adaptive_config.recovery=std::stod(option.substr(13));
      else throw std::runtime_error("unsupported worker option");
    }
#ifdef WHUGA_RESEARCH_MEASUREMENT
    if(!whuga::research::valid_measurement_config())
      throw std::runtime_error("measurement noise settings outside limits");
#endif
#ifdef WHUGA_RESEARCH_OBSERVATION
    if(!whuga::research::valid_observation_config())throw std::runtime_error("pixel prior outside limits");
#endif
#ifdef WHUGA_RESEARCH_UV
    if(!whuga::uv::valid_config())throw std::runtime_error("UV settings outside limits");
#endif
#ifdef WHUGA_RESEARCH_UV_IMM
    if(whuga::imm::config.enabled&&!whuga::uv::config.enabled)throw std::runtime_error("IMM requires --uv=pixel");
#endif
#ifdef WHUGA_RESEARCH_UV_PLATE
    if(whuga::plate::mode!=whuga::plate::Mode::nearest&&!whuga::uv::config.enabled)throw std::runtime_error("non-nearest plate choice requires --uv=pixel");
#endif
#ifdef WHUGA_RESEARCH_UV_JOINT
    if(!whuga::uvjoint::valid_config())throw std::runtime_error("UV joint settings outside limits");
    const bool joint_active=whuga::uvjoint::config.joint||whuga::uvjoint::config.schmidt;
    if(joint_active&&!whuga::uv::config.enabled)throw std::runtime_error("UV joint/Schmidt requires --uv=pixel");
    if(!joint_active&&(whuga::uvjoint::config.sharedPoseRadians>0||whuga::uvjoint::config.sharedFocalRelative>0||whuga::uvjoint::config.sharedPrincipalPixels>0))
      throw std::runtime_error("Shared sensor priors require an active UV joint/Schmidt experiment");
#endif
    const auto& adaptive=whuga::adaptive_config;
    if(!std::isfinite(adaptive.maximum)||adaptive.maximum<1||adaptive.maximum>128||
       !std::isfinite(adaptive.gain)||adaptive.gain<0||adaptive.gain>64||
       !std::isfinite(adaptive.attack)||adaptive.attack<.001||adaptive.attack>2||
       !std::isfinite(adaptive.recovery)||adaptive.recovery<.001||adaptive.recovery>5)
      throw std::runtime_error("adaptive process settings outside limits");
    Worker worker;
    std::string line;
    while (std::getline(std::cin, line)) {
      if (line.empty()) continue;
      Json input;
      try {
        if (line.size() > 262144) throw std::runtime_error("observation frame too large");
        input = Json::parse(line);
        std::cout << worker.process(parse_frame(input)).dump() << '\n' << std::flush;
      } catch (const std::exception& error) {
        worker.discard();
        Json response = {{"schema", kSchema}, {"build", worker_build()}, {"status", "error"}, {"valid", false},
          {"error", error.what()}, {"processingMs", 0}};
        if (input.is_object()) {
          if (input.contains("seq")) response["seq"] = input["seq"];
          if (input.contains("time")) response["time"] = input["time"];
        }
        std::cout << response.dump() << '\n' << std::flush;
      }
    }
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "Game observation worker: " << error.what() << '\n';
    return 2;
  }
}
