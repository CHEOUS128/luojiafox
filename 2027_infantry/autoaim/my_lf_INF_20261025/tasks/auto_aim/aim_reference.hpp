#pragma once
#include "tasks/auto_aim/planner/planner.hpp"
#include "tools/aim_reference_v1.hpp"
#include "io/video_sender/aim_video_wire.hpp"
#include <limits>
namespace auto_aim {
// Display-only adapter. Every state below comes from Tracker, Planner, feedback,
// or configured public plate dimensions; no simulator position/velocity API.
inline io::aim_wire::Header reference_header(const std::optional<Target>& live,
    const Plan& plan, bool tracking, double view_yaw, double view_pitch,
    double small_width,double big_width,double height,
    io::aim_wire::Header h) {
  h.flags=0;h.score01=0;h.reason=io::aim_wire::not_tracking;
  if(!live||!tracking||!plan.control)return h;
  if(!std::isfinite(plan.observation_age_seconds)||plan.observation_age_seconds<0||
      plan.observation_age_seconds>.2){h.reason=io::aim_wire::stale;return h;}
  const double width=live->armor_type==ArmorType::big?big_width:small_width;
  if(!(width>0&&height>0)){h.reason=io::aim_wire::invalid_basis;return h;}
  auto future=*live;
  future.predict(plan.prediction_seconds+plan.initial_flight_seconds);
  double nearest=std::numeric_limits<double>::infinity(),distance=0;
  for(const auto& a:future.armor_xyza_list())if(a.allFinite()&&a.head<2>().squaredNorm()<nearest){
    nearest=a.head<2>().squaredNorm();distance=a.head<3>().norm();
  }
  const auto x=live->ekf_x();
  if(x.size()<8){h.reason=io::aim_wire::invalid_basis;return h;}
  aim_reference_v1::ViewBasis b;
  b.features[3]=plan.observation_age_seconds;
  b.features[6]=std::sqrt(x[1]*x[1]+x[3]*x[3]+x[5]*x[5])*
    plan.initial_flight_seconds/width;
  b.features[7]=std::abs(x[7]);
  b.reference_yaw=plan.target_yaw;b.reference_pitch=plan.target_pitch;
  b.distance=distance;b.panel_width=width;b.panel_height=height;
  b.future_seconds=plan.prediction_seconds+plan.initial_flight_seconds;
  const auto score=aim_reference_v1::evaluate(b,view_yaw,view_pitch,0);
  if(!score){h.reason=io::aim_wire::invalid_basis;return h;}
  h.flags=io::aim_wire::valid|io::aim_wire::tracking|io::aim_wire::matched|
    io::aim_wire::control_eligible;
  h.reason=io::aim_wire::ready;h.score01=static_cast<float>(score->score01);
  return h;
}
}
