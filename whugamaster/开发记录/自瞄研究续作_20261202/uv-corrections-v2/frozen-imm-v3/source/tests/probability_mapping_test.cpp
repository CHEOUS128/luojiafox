#include <cmath>
#include <iostream>
#include <limits>
#include "probability_mapping.hpp"
#include "game_quality.hpp"
namespace {
int checks=0;
void check(bool ok,const char* label){++checks;if(!ok)throw std::runtime_error(label);}
void near(double a,double b){check(std::abs(a-b)<1e-12,"probability interpolation mismatch");}
void rejects(const nlohmann::json& points,double raw=.5){
  bool caught=false;
  try{(void)whuga::calibrate_probability(raw,points);}catch(const std::runtime_error&){caught=true;}
  check(caught,"invalid probability points accepted");
}
}
int main(){try{
  using J=nlohmann::json;
  const J points={{.2,.1},{.5,.7},{.8,.9}};
  near(whuga::calibrate_probability(0,points),.1);
  near(whuga::calibrate_probability(1,points),.9);
  near(whuga::calibrate_probability(.2,points),.1);
  near(whuga::calibrate_probability(.5,points),.7);
  near(whuga::calibrate_probability(.35,points),.4);
  near(whuga::calibrate_probability(.65,points),.8);
  near(whuga::calibrate_probability(.5,J{{0,.4},{1,.4}}),.4);
  rejects(J::array());rejects(J{{.5,.5}});rejects(J{{.5,.4},{.5,.8}});
  rejects(J{{.7,.4},{.5,.8}});rejects(J{{0,.8},{1,.4}});
  rejects(J{{-.1,0},{1,1}});rejects(J{{0,0},{1.1,1}});
  rejects(J{{0,-.1},{1,1}});rejects(J{{0,0},{1,1.1}});
  rejects(J{{0,0},{1,std::numeric_limits<double>::quiet_NaN()}});
  rejects(J{{0,0},{std::numeric_limits<double>::infinity(),1}});
  rejects(J{{0,0},{1,"bad"}});rejects(J{{0,0},{true,1}});
  rejects(J{{0,0},{1,1,1}});rejects(points,-.01);rejects(points,1.01);
  rejects(points,std::numeric_limits<double>::quiet_NaN());
  J model={{"schema","whuga-hit-calibration-v1"},{"validated",true},{"profileId","unit-only"},
    {"sampleCount",1000},{"featureNames",whuga::quality_feature_names},{"intercept",0},
    {"conditions",{{"domain","game-test"},{"targetNumbers",{3}},{"speed",22},{"gravity",9.7833},
      {"trackingMode","baseline"},{"motionGate",true},{"workerBuild","unit"}}},
    {"mean",{0,0,0,0,0,0,0,0}},{"scale",{1,1,1,1,1,1,1,1}},
    {"coefficients",{0,0,0,0,0,0,0,0}},
    {"bounds",{{-1,1},{-1,1},{-1,1},{-1,1},{-1,1},{-1,1},{-1,1},{-1,1}}},
    {"calibrationPoints",{{0,.1},{.5,.3},{1,.9}}}};
  const J basis={{"valid",true},{"domain","game-test"},{"targetNumber",3},{"projectileSpeed",22},
    {"gravity",9.7833},{"trackingMode","baseline"},{"motionGate",true},{"workerBuild","unit"},
    {"features",{0,0,0,0,0,0,0,0}}};
  J quality=basis;whuga::HitCalibration(model).apply(quality);
  check(quality["calibrated"]==true,"valid profile was rejected");
  near(quality["rawProbability"].get<double>(),.5);
  near(quality["probability"].get<double>(),.3);
  J no_curve=model;no_curve.erase("calibrationPoints");quality=basis;
  whuga::HitCalibration(no_curve).apply(quality);near(quality["probability"].get<double>(),.5);
  J supported=model;supported["supportedProbabilityBins"]={{.2,.4},{.8,1}};quality=basis;
  whuga::HitCalibration(supported).apply(quality);
  check(quality["calibrated"]==true,"supported calibrated probability rejected");
  near(quality["probability"].get<double>(),.3);
  J unsupported=model;unsupported["supportedProbabilityBins"]={{.5,.6}};quality=basis;
  whuga::HitCalibration(unsupported).apply(quality);
  check(quality["probability"].is_null()&&quality["calibrated"]==false&&
    quality["reason"]=="insufficient_calibration_support","unsupported probability leaked");
  near(quality["rawProbability"].get<double>(),.5);
  check(quality["calibration"]==unsupported,"support gate discarded model");
  unsupported["supportedProbabilityBins"]=J::array();quality=basis;
  whuga::HitCalibration(unsupported).apply(quality);
  check(quality["probability"].is_null()&&quality["reason"]=="insufficient_calibration_support","empty support bins leaked probability");
  check(whuga::has_probability_support(.2,J{{.2,.4}})&&whuga::has_probability_support(.4,J{{.2,.4}}),"support bin boundaries are closed");
  for(const J bins:{J("bad"),J{{.4,.2}},J{{-.1,.2}},J{{.2,1.1}},J{{false,.4}},
      J{{.2,std::numeric_limits<double>::quiet_NaN()}},J{{.2,.4},{.8,.5}}}){
    J invalid_support=model;invalid_support["supportedProbabilityBins"]=bins;quality=basis;
    whuga::HitCalibration(invalid_support).apply(quality);
    check(quality["probability"].is_null()&&quality["reason"]=="invalid_profile","invalid support bins leaked probability");
  }
  J invalid_curve=model;invalid_curve["calibrationPoints"]={{.5,.3},{.5,.8}};quality=basis;
  whuga::HitCalibration(invalid_curve).apply(quality);
  check(quality["probability"].is_null()&&quality["calibrated"]==false&&quality["reason"]=="invalid_profile","invalid curve leaked probability");
  J unvalidated=model;unvalidated["validated"]=false;quality=basis;whuga::HitCalibration(unvalidated).apply(quality);
  check(quality["probability"].is_null()&&quality["calibrated"]==false,"unvalidated curve leaked probability");
  quality=basis;quality["features"][0]=2;whuga::HitCalibration(model).apply(quality);
  check(quality["probability"].is_null()&&quality["reason"]=="outside_profile","out-of-bounds feature leaked probability");
  quality=basis;quality["features"][0]="bad";whuga::HitCalibration(model).apply(quality);
  check(quality["probability"].is_null()&&quality["reason"]=="invalid_profile","invalid feature leaked probability");
  for(const char* field:{"domain","trackingMode","workerBuild","targetNumber","motionGate","projectileSpeed","gravity"}) {
    quality=basis;quality[field]="wrong";whuga::HitCalibration(model).apply(quality);
    check(quality["probability"].is_null()&&quality["calibrated"]==false,"out-of-profile context leaked probability");
  }
  // Every valid input remains bounded and monotone on a dense grid.
  double previous=-1;
  for(int i=0;i<=1000;++i){const double value=whuga::calibrate_probability(i/1000.,points);check(value>=previous&&value>=0&&value<=1,"probability monotonicity");previous=value;}
  std::cout<<"PASS probability mapping checks="<<checks<<"\n";return 0;
}catch(const std::exception&error){std::cerr<<"FAIL "<<error.what()<<"\n";return 1;}}
