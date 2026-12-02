#pragma once
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include "tasks/auto_aim/target.hpp"
#include "probability_mapping.hpp"
#ifdef WHUGA_RESEARCH_UV_PLATE
#include "game_plate_choice.hpp"
#include "game_uv_research.hpp"
#endif

namespace whuga {
using QualityJson = nlohmann::json;
inline const std::array<const char*, 8> quality_feature_names = {
  "uncertaintyNorm", "aimYawNorm", "aimPitchNorm", "observationAge",
  "innovationNorm", "switchRecency", "speedFlightNorm", "turnRateAbs"};

class HitCalibration {
  QualityJson profile_;
public:
  explicit HitCalibration(QualityJson profile) : profile_(std::move(profile)) {}
  HitCalibration() {
    try {
      std::ifstream input(std::filesystem::path("..") / ".." / "hit-calibration.json");
      if (input) input >> profile_;
    } catch (...) { profile_ = nullptr; }
  }
  void apply(QualityJson& q) const {
    q["probability"] = nullptr; q["calibrated"] = false;
    q["calibration"] = profile_.is_object() ? profile_ : QualityJson(nullptr);
    q["profileId"] = profile_.is_object() ? profile_.value("profileId", "") : "";
    if (!q.value("valid", false)) return;
    q["reason"] = "uncalibrated";
    try {
      if (!profile_.is_object() || profile_.value("schema", "") != "whuga-hit-calibration-v1" ||
          !profile_.value("validated", false) || profile_.value("sampleCount", 0) < 100 ||
          profile_.value("profileId", "").empty()) return;
      const auto& conditions=profile_.at("conditions");
      for(const auto* key:{"trackingMode","workerBuild","motionGate","inputProfile"})
        if(conditions.contains(key) && conditions.at(key)!=q.at(key)) {q["reason"]="outside_profile";return;}
      if(conditions.at("domain")!=q.at("domain") ||
         conditions.at("speed")!=q.at("projectileSpeed") || conditions.at("gravity")!=q.at("gravity") ||
         !conditions.at("targetNumbers").is_array() ||
         std::find(conditions.at("targetNumbers").begin(),conditions.at("targetNumbers").end(),
                   q.at("targetNumber"))==conditions.at("targetNumbers").end()) {
        q["reason"]="outside_profile";return;
      }
      const QualityJson names = quality_feature_names;
      if (profile_.at("featureNames") != names) {q["reason"] = "profile_features"; return;}
      const auto& features = q.at("features");
      double score = profile_.at("intercept").get<double>();
      for (size_t i = 0; i < quality_feature_names.size(); ++i) {
        const double x = features.at(i).get<double>();
        const double lo = profile_.at("bounds").at(i).at(0).get<double>();
        const double hi = profile_.at("bounds").at(i).at(1).get<double>();
        const double mean = profile_.at("mean").at(i).get<double>();
        const double scale = profile_.at("scale").at(i).get<double>();
        const double weight = profile_.at("coefficients").at(i).get<double>();
        if (!std::isfinite(x) || !std::isfinite(lo) || !std::isfinite(hi) || lo > hi ||
            !std::isfinite(mean) || !std::isfinite(scale) || scale <= 0 || !std::isfinite(weight)) return;
        if (x < lo || x > hi) {q["reason"] = "outside_profile"; return;}
        score += weight * (x - mean) / scale;
      }
      if (!std::isfinite(score)) return;
      const double raw_probability=1. / (1. + std::exp(-std::clamp(score, -40., 40.)));
      const double probability=profile_.contains("calibrationPoints") ?
        calibrate_probability(raw_probability,profile_.at("calibrationPoints")) : raw_probability;
      q["rawProbability"]=raw_probability;
      if(profile_.contains("supportedProbabilityBins") &&
         !has_probability_support(probability,profile_.at("supportedProbabilityBins"))) {
        q["reason"]="insufficient_calibration_support";return;
      }
      q["probability"]=probability;
      q["calibrated"] = true; q["reason"] = "ready";
    } catch (...) { q["reason"] = "invalid_profile"; }
  }
};

// Geometry and uncertainty are derived from estimates and known panel geometry,
// never the evaluation target's true pose or future motion.
inline QualityJson estimate_quality(const auto_aim::Target& live, int selected,
    double panel_width, double panel_height, double flight, double age,
    double view_yaw, double view_pitch, double reference_yaw, double reference_pitch,
    double distance, bool reliable) {
  QualityJson q = {{"schema", "whuga-aim-quality-v1"}, {"valid", false},
    {"probability", nullptr}, {"calibrated", false}, {"profileId", ""},
    {"level", "unknown"}, {"reason", "not_tracking"}, {"featureNames", quality_feature_names}};
  if (!reliable || !std::isfinite(flight) || flight < 0 || flight > 3 ||
      !std::isfinite(age) || age < 0 || age > .2 || panel_width <= 0 || panel_height <= 0) {
    if (age > .2) q["reason"] = "stale";
    return q;
  }
  auto future = live;
#ifdef WHUGA_RESEARCH_UV_IMM
  if(whuga::imm::config.enabled)future.use_forecast_only();
#endif
  future.predict(age + flight);
  // The original Planner::aim chooses the minimum planar-distance armor at
  // the reference time. Match that selection, not the last observed board ID.
  const auto future_armors = future.armor_xyza_list();
  double nearest = std::numeric_limits<double>::infinity();
  for (size_t i=0;i<future_armors.size();++i) {
    const double planar=future_armors[i].head<2>().squaredNorm();
    if(planar<nearest){nearest=planar;selected=static_cast<int>(i);}
  }
#ifdef WHUGA_RESEARCH_UV_PLATE
  // Re-evaluate the *same* policy at this exact age+flight estimate. A board ID
  // from another time is insufficient: its facing and even its validity change.
  // Keep the nearest path byte-for-byte equivalent when the opt-in policy is off.
  if(whuga::plate::mode!=whuga::plate::Mode::nearest) {
    const auto choice=whuga::plate::choose(future_armors,live.last_id,
      whuga::uv::context.boardPitchRadians);
    q["selectionPolicy"]=whuga::plate::mode_name();
    q["selectionBasis"]="same policy re-evaluated at exact age plus flight estimate";
    if(choice.board<0||choice.facing<=1e-6) {
      q["reason"]="selected_plate_quality_unavailable";
      q["selectedFutureArmor"]=nullptr;q["predictedImpactPosition"]=nullptr;
      return q;
    }
    selected=choice.board;
    q["selectedFutureFacing"]=choice.facing;
    q["selectedFutureAnchorUsed"]=choice.anchorUsed;
  }
#endif
  distance=future_armors.at(selected).head<3>().norm();
  const auto x = future.ekf_x();
  const auto& p = future.ekf().P;
  const size_t armor_count = future.armor_xyza_list().size();
  const double angle = x[6] + selected * 2 * 3.14159265358979323846 / armor_count;
  const bool other_radius = armor_count == 4 && (selected == 1 || selected == 3);
  const double radius = x[8] + (other_radius ? x[9] : 0);
  Eigen::Matrix<double,3,11> j = Eigen::Matrix<double,3,11>::Zero();
  j(0,0)=1; j(1,2)=1; j(2,4)=1;
  j(0,6)=radius*std::sin(angle); j(1,6)=-radius*std::cos(angle);
  j(0,8)=-std::cos(angle); j(1,8)=-std::sin(angle);
  if (other_radius) {j(0,9)=j(0,8); j(1,9)=j(1,8); j(2,10)=1;}
  const Eigen::Matrix3d covariance = j * p * j.transpose();
  const Eigen::Vector3d tangent(-std::sin(angle), std::cos(angle), 0);
  const double horizontal_var = std::max(0., tangent.dot(covariance * tangent));
  const double vertical_var = std::max(0., covariance(2,2));
  const double uncertainty = std::sqrt(horizontal_var/(panel_width*panel_width*.25) +
                                     vertical_var/(panel_height*panel_height*.25));
  const double yaw_error = std::atan2(std::sin(reference_yaw-view_yaw), std::cos(reference_yaw-view_yaw));
  const double pitch_error = reference_pitch-view_pitch;
  const double normalized_yaw = std::abs(distance*std::tan(std::clamp(yaw_error,-1.4,1.4)))/(panel_width*.5);
  const double normalized_pitch = std::abs(distance*std::tan(std::clamp(pitch_error,-1.4,1.4)))/(panel_height*.5);
  const auto& ekf = live.ekf();
  const double innovation = ekf.prior_valid && ekf.prior_dimensions > 0 ?
    std::sqrt(ekf.prior_nis / ekf.prior_dimensions) : 0;
  const auto current = live.ekf_x();
  const double speed = std::sqrt(current[1]*current[1]+current[3]*current[3]+current[5]*current[5]);
  const std::array<double,8> features = {uncertainty, normalized_yaw, normalized_pitch, age,
    innovation, std::exp(-std::max(0.,live.time_since_last_switch())/.15),
    speed*flight/panel_width, std::abs(current[7])};
  for(double value:features) if(!std::isfinite(value)) {q["reason"]="nonfinite_basis";return q;}
  q["features"]=features; q["valid"]=true; q["reason"]="uncalibrated";
  q["level"] = normalized_yaw > 1 || normalized_pitch > 1 || uncertainty > 1 || innovation > 3 ?
    "low" : uncertainty > .5 || innovation > 1.5 ? "medium" : "high";
  q["basis"]="estimated future panel; minimum observed panel dimensions; current observation optical axis";
  q["futureSeconds"]=flight+age;
  q["selectedFutureArmor"]=selected;
  q["distance"]=distance;
  q["estimatedFutureArmorsAuto"]=QualityJson::array();
  for(const auto& armor:future.armor_xyza_list())
    q["estimatedFutureArmorsAuto"].push_back({armor[0],armor[1],armor[2]});
  q["predictedImpactPosition"]=q["estimatedFutureArmorsAuto"].at(selected);
  q["impactPositionBasis"]="minimum-planar-distance estimated armor at delay plus initial Planner flight time; rotation-stabilized camera-origin reference";
#ifdef WHUGA_RESEARCH_UV_PLATE
  if(whuga::plate::mode!=whuga::plate::Mode::nearest)
    q["impactPositionBasis"]="selected estimated armor under the active research policy at exact age plus initial Planner flight time; rotation-stabilized camera-origin reference";
#endif
  return q;
}
}
