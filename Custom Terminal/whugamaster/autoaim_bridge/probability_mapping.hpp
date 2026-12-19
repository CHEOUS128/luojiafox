#pragma once
#include <cmath>
#include <stdexcept>
#include <nlohmann/json.hpp>

namespace whuga {
inline bool has_probability_support(double probability,const nlohmann::json& bins) {
  if(!std::isfinite(probability)||probability<0||probability>1||!bins.is_array())
    throw std::runtime_error("invalid probability support bins");
  bool supported=false;
  for(const auto& bin:bins) {
    if(!bin.is_array()||bin.size()!=2||!bin[0].is_number()||!bin[1].is_number())
      throw std::runtime_error("invalid probability support bin");
    const double low=bin[0].get<double>(),high=bin[1].get<double>();
    if(!std::isfinite(low)||!std::isfinite(high)||low<0||high>1||low>high)
      throw std::runtime_error("probability support bin outside bounds");
    if(low<=probability&&probability<=high)supported=true;
  }
  return supported;
}
// Optional monotone calibration after the raw logistic probability. Full table
// validation happens before clamping/interpolation, including unused endpoints.
inline double calibrate_probability(double raw,const nlohmann::json& points) {
  if(!std::isfinite(raw)||raw<0||raw>1||!points.is_array()||points.size()<2)
    throw std::runtime_error("invalid probability calibration points");
  double previous_x=-1,previous_y=-1;
  for(const auto& point:points) {
    if(!point.is_array()||point.size()!=2||!point[0].is_number()||!point[1].is_number())
      throw std::runtime_error("invalid probability calibration point");
    const double x=point[0].get<double>(),y=point[1].get<double>();
    if(!std::isfinite(x)||!std::isfinite(y)||x<0||x>1||y<0||y>1||
       x<=previous_x||y<previous_y)
      throw std::runtime_error("non-monotone probability calibration points");
    previous_x=x;previous_y=y;
  }
  if(raw<=points.front()[0].get<double>())return points.front()[1].get<double>();
  for(size_t i=1;i<points.size();++i) {
    const double x1=points[i][0].get<double>();
    if(raw<=x1) {
      const double x0=points[i-1][0].get<double>();
      const double y0=points[i-1][1].get<double>(),y1=points[i][1].get<double>();
      return y0+(y1-y0)*(raw-x0)/(x1-x0);
    }
  }
  return points.back()[1].get<double>();
}
}
