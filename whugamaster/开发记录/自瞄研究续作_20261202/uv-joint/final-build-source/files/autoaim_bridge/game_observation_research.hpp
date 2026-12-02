#pragma once
// Research-only observation handling. Every input below comes from current or
// previous legal image observations, nominal geometry and camera calibration.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#include <Eigen/Dense>
#include "tasks/auto_aim/armor.hpp"

namespace whuga::research {
struct ObservationResearchConfig {
  bool boundedYaw=false, pixelCovariance=false;
  bool mahalanobis=false, huber=false;
  double pixelSigma=.5; // Public, fixed prior in the original input pixels.
  double jacobianStepScale=1.; // Numerical diagnostic, not a fitted noise label.
};
inline ObservationResearchConfig observation_config;
inline bool valid_observation_config() {return std::isfinite(observation_config.pixelSigma)&&observation_config.pixelSigma>=.05&&observation_config.pixelSigma<=3&&
  std::isfinite(observation_config.jacobianStepScale)&&observation_config.jacobianStepScale>=.25&&observation_config.jacobianStepScale<=4;}
inline const char * observation_build() {
  if(observation_config.mahalanobis||observation_config.huber)return "whuga-game-observation-robust-20261202-v1";
  if(observation_config.boundedYaw&&observation_config.pixelCovariance)return "whuga-game-bounded-yaw-pixel-r-20261202-v1";
  if(observation_config.boundedYaw)return "whuga-game-bounded-yaw-20261202-v1";
  if(observation_config.pixelCovariance)return "whuga-game-pixel-r-20261202-v1";
  return "whuga-game-original-input-20261129-v6";
}
struct ObservationResearchStats {
  int yawEvaluations=0, localAccepted=0, globalFallbacks=0, rawFastReturns=0;
  int covarianceComputed=0, covarianceDegenerate=0, covarianceMissing=0;
  int associationHypotheses=0, angleRejected=0, positionRejected=0, noMatch=0, accepted=0;
  int mahalanobisRejected=0, invalidInnovationCovariance=0, robustUpdates=0, downweightedComponents=0;
  double covarianceMs=0;
  std::vector<std::array<double,4>> usedVariance;
  std::vector<std::array<double,4>> solvedPoses;
  std::vector<double> conditions;
  std::vector<double> gateNis;
  std::vector<std::array<double,4>> finalUsedVariance;
};
inline thread_local ObservationResearchStats observation_stats;
struct HistoryPose {Eigen::Vector3d position;double yaw,time;};
struct CovariancePose {
  std::array<float,8> pixels;
  Eigen::Matrix4d covariance;
};
inline thread_local std::vector<HistoryPose> previous_yaw_history,current_yaw_history;
inline thread_local std::vector<CovariancePose> current_covariances;
inline thread_local double observation_time=-1,original_width=640,original_height=360;
inline double observation_wrap(double a) {return std::atan2(std::sin(a),std::cos(a));}
inline std::array<float,8> pixel_key(const auto_aim::Armor & armor) {
  std::array<float,8> key{};
  for(int i=0;i<4;i++){key[2*i]=armor.points[i].x;key[2*i+1]=armor.points[i].y;}
  return key;
}
inline void reset_observation_history() {
  previous_yaw_history.clear();current_yaw_history.clear();current_covariances.clear();
}
inline void begin_observation_frame(double time,double width,double height) {
  observation_stats={};
  if(time<=observation_time||time-observation_time>.35)reset_observation_history();
  previous_yaw_history=std::move(current_yaw_history);current_yaw_history.clear();current_covariances.clear();
  observation_time=time;original_width=width;original_height=height;
}
inline void record_observation_pose(const auto_aim::Armor & armor) {
  current_yaw_history.push_back({armor.xyz_in_world,armor.ypr_in_world[0],observation_time});
  observation_stats.solvedPoses.push_back({armor.xyz_in_world.x(),armor.xyz_in_world.y(),armor.xyz_in_world.z(),armor.ypr_in_world[0]});
}
template<class Error> double bounded_yaw_search(const auto_aim::Armor & armor,Error error) {
  constexpr double pi=3.14159265358979323846;
  const double ray=std::atan2(armor.xyz_in_world.y(),armor.xyz_in_world.x()),raw=armor.ypr_in_world[0];
  double best=raw,bestError=1e100;
  auto consider=[&](double angle) {
    angle=observation_wrap(angle);
    if(std::cos(observation_wrap(angle-ray))<=0)return;
    ++observation_stats.yawEvaluations;
    const double residual=error(angle,angle-ray);
    if(std::isfinite(residual)&&residual+1e-6<bestError){bestError=residual;best=angle;}
  };
  consider(raw);
  if(bestError<.01){++observation_stats.rawFastReturns;return best;}
  const HistoryPose * history=nullptr;double closest=.6;
  for(const auto & candidate:previous_yaw_history) {
    const double dt=observation_time-candidate.time,d=(candidate.position-armor.xyz_in_world).norm();
    if(dt>0&&dt<=.2&&d<closest){closest=d;history=&candidate;}
  }
  bool localAccepted=false;
  if(history&&std::abs(observation_wrap(raw-history->yaw))<30*pi/180) {
    consider(history->yaw);
    const double seed=best;
    for(int i=-15;i<=15;i++)consider(seed+i*pi/180);
    const double coarse=best;
    for(int i=-10;i<=10;i++)consider(coarse+i*pi/1800);
    const double internalSigma=observation_config.pixelSigma*std::max(1280./original_width,1024./original_height);
    const double maxResidual=std::max(.01,12*internalSigma);
    localAccepted=std::abs(observation_wrap(best-seed))<14*pi/180&&bestError<=maxResidual;
  }
  if(localAccepted)++observation_stats.localAccepted;
  else {
    ++observation_stats.globalFallbacks;
    // Same visible hemisphere, coarse/fine grids and residual as baseline.
    for(int i=-179;i<=179;i++)consider(ray+i*pi/360.);
    const double coarse=best;
    for(int i=-10;i<=10;i++)consider(coarse+i*pi/3600.);
  }
  if(!std::isfinite(bestError)||bestError==1e100)throw std::runtime_error("No visible panel in bounded yaw search");
  return best;
}
// This is an approximate R from local projection linearization. The actual
// estimator uses PnP translation and a separate yaw refinement; this matrix is
// not a calibrated covariance of that composite estimator.
template<class Project> void compute_pixel_covariance(const auto_aim::Armor & armor,Project project) {
  if(!observation_config.pixelCovariance)return;
  const auto started=std::chrono::steady_clock::now();
  Eigen::Matrix<double,8,4> J;
  const auto xyz=armor.xyz_in_world;const double yaw=armor.ypr_in_world[0];
  for(int axis=0;axis<4;axis++) {
    const double epsilon=(axis==3?.001:std::max(.0001,std::abs(xyz[axis])*.0002))*observation_config.jacobianStepScale;
    auto plus=xyz,minus=xyz;double yawPlus=yaw,yawMinus=yaw;
    if(axis<3){plus[axis]+=epsilon;minus[axis]-=epsilon;}else{yawPlus+=epsilon;yawMinus-=epsilon;}
    const auto a=project(plus,yawPlus),b=project(minus,yawMinus);
    if(a.size()!=4||b.size()!=4)throw std::runtime_error("Invalid covariance projection");
    for(int p=0;p<4;p++){
      J(2*p,axis)=(a[p].x-b[p].x)/(2*epsilon);
      J(2*p+1,axis)=(a[p].y-b[p].y)/(2*epsilon);
    }
  }
  // The worker scales pixels anisotropically; the fixed prior must undergo
  // exactly that scale too. The injected fixture noise is never consulted.
  const double sigmaX=observation_config.pixelSigma*1280/original_width;
  const double sigmaY=observation_config.pixelSigma*1024/original_height;
  Eigen::Matrix<double,8,8> W=Eigen::Matrix<double,8,8>::Zero();
  for(int p=0;p<4;p++){W(2*p,2*p)=1/(sigmaX*sigmaX);W(2*p+1,2*p+1)=1/(sigmaY*sigmaY);}
  Eigen::Matrix4d information=J.transpose()*W*J;
  Eigen::SelfAdjointEigenSolver<Eigen::Matrix4d> decomposition(information);
  if(!J.allFinite()||decomposition.info()!=Eigen::Success)throw std::runtime_error("Invalid pixel covariance Jacobian");
  const auto eigenvalues=decomposition.eigenvalues();
  const double largest=std::max(1e-12,eigenvalues.maxCoeff()),smallest=std::max(1e-12,eigenvalues.minCoeff());
  const double condition=largest/smallest;
  observation_stats.conditions.push_back(condition);
  if(condition>1e8)++observation_stats.covarianceDegenerate;
  Eigen::Vector4d inverse;
  for(int i=0;i<4;i++)inverse[i]=1/std::max(1e-9,eigenvalues[i]);
  Eigen::Matrix4d covariance=decomposition.eigenvectors()*inverse.asDiagonal()*decomposition.eigenvectors().transpose();
  // Bound unresolved directions instead of silently assigning millimetre
  // confidence. Diagonal rescaling preserves positive semidefiniteness.
  Eigen::Vector4d scale;
  const Eigen::Vector4d ceiling(1.,1.,1.,2.4674011002723395);
  for(int i=0;i<4;i++)scale[i]=std::sqrt(std::min(1.,ceiling[i]/std::max(1e-12,covariance(i,i))));
  covariance=scale.asDiagonal()*covariance*scale.asDiagonal();
  covariance.diagonal()+=Eigen::Vector4d(.000025,.000025,.000025,.00030461741978670857);
  covariance=(covariance+covariance.transpose()).eval()/2;
  if(!covariance.allFinite()||covariance.ldlt().info()!=Eigen::Success||!covariance.ldlt().isPositive())
    throw std::runtime_error("Non-positive propagated covariance");
  current_covariances.push_back({pixel_key(armor),covariance});
  ++observation_stats.covarianceComputed;
  observation_stats.covarianceMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
}
inline Eigen::MatrixXd observation_covariance(const auto_aim::Armor & armor,const Eigen::MatrixXd & baseline,bool phaseJump,double distanceScale,double angleScale,bool record=true) {
  if(!observation_config.pixelCovariance)return baseline;
  const auto key=pixel_key(armor);
  for(auto it=current_covariances.rbegin();it!=current_covariances.rend();++it)if(it->pixels==key) {
    Eigen::Matrix4d covariance=it->covariance;
    if(phaseJump){Eigen::Vector4d scale(1,1,std::sqrt(distanceScale),std::sqrt(angleScale));covariance=scale.asDiagonal()*covariance*scale.asDiagonal();}
    if(record)observation_stats.usedVariance.push_back({covariance(0,0),covariance(1,1),covariance(2,2),covariance(3,3)});
    return covariance;
  }
  ++observation_stats.covarianceMissing;
  return baseline;
}
inline double association_nis(const Eigen::Vector4d & residual,const Eigen::Matrix4d & covariance) {
  const auto decomposition=covariance.ldlt();
  if(!covariance.allFinite()||decomposition.info()!=Eigen::Success||!decomposition.isPositive()) {
    ++observation_stats.invalidInnovationCovariance;return std::numeric_limits<double>::infinity();
  }
  const double nis=residual.dot(decomposition.solve(residual));
  if(!std::isfinite(nis)||nis<0){++observation_stats.invalidInnovationCovariance;return std::numeric_limits<double>::infinity();}
  observation_stats.gateNis.push_back(nis);return nis;
}
inline Eigen::MatrixXd huber_innovation_covariance(const Eigen::MatrixXd & R,const Eigen::MatrixXd & S,const Eigen::VectorXd & innovation) {
  if(!observation_config.huber)return R;
  const Eigen::LLT<Eigen::MatrixXd> decomposition(S);
  if(!S.allFinite()||!innovation.allFinite()||decomposition.info()!=Eigen::Success){
    ++observation_stats.invalidInnovationCovariance;return R;
  }
  const Eigen::MatrixXd L=decomposition.matrixL();
  const Eigen::VectorXd white=L.triangularView<Eigen::Lower>().solve(innovation);
  Eigen::VectorXd extra=Eigen::VectorXd::Zero(white.size());
  bool changed=false;
  for(int i=0;i<white.size();i++) {
    // Huber influence in whitened innovation coordinates, bounded to avoid
    // unbounded numerical loss of information. All data are pre-update.
    const double weight=std::max(.04,std::min(1.,2.5/std::max(1e-12,std::abs(white[i]))));
    extra[i]=1/weight-1;
    if(weight<1){++observation_stats.downweightedComponents;changed=true;}
  }
  if(!changed)return R;
  ++observation_stats.robustUpdates;
  Eigen::MatrixXd result=R+L*extra.asDiagonal()*L.transpose();
  return (result+result.transpose()).eval()/2;
}
inline void record_final_covariance(const Eigen::MatrixXd & covariance) {
  observation_stats.finalUsedVariance.push_back({covariance(0,0),covariance(1,1),covariance(2,2),covariance(3,3)});
}
inline void record_association_gate(double yawError,double positionError,double yawGate,double positionGate) {
  ++observation_stats.associationHypotheses;
  if(yawError>yawGate)++observation_stats.angleRejected;
  if(positionError>positionGate)++observation_stats.positionRejected;
}
}
