#pragma once
// Opt-in planar-pose hypotheses for virtual-game observations. No engine state
// or persistent plate identity is available to this module.
#include "game_observation_research.hpp"
#include "tools/math_tools.hpp"
#include <opencv2/calib3d.hpp>
#include <string>

namespace whuga::research {
inline bool use_pnp_hypotheses=false;
struct PnpPoseHypothesis {
  int index=-1;
  bool finite=false,positiveDepth=false;
  std::array<double,4> pose{};
  double pixelRms=-1,pixelCost=-1,historyDistance=-1,historyYawDifference=-1,rankScore=-1;
  cv::Vec3d rotation{},translation{};
};
struct PnpHypothesisRecord {
  std::vector<PnpPoseHypothesis> candidates;
  int selected=-1,minReprojection=-1;
  bool historyUsed=false,ambiguous=false,baselineFallback=false;
  bool fallbackValid=false;
  std::array<double,4> fallbackPose{};
  std::string reason;
};
inline thread_local std::vector<PnpHypothesisRecord> pnp_hypothesis_records;
inline thread_local std::vector<std::array<double,4>> baseline_pnp_poses;
inline void begin_pnp_hypothesis_frame(){pnp_hypothesis_records.clear();baseline_pnp_poses.clear();}
inline void record_baseline_pnp_pose(const auto_aim::Armor & armor) {
  if(!use_pnp_hypotheses)baseline_pnp_poses.push_back({armor.xyz_in_world.x(),armor.xyz_in_world.y(),armor.xyz_in_world.z(),armor.ypr_in_world[0]});
}
inline bool finite_cv_pose(const cv::Vec3d & r,const cv::Vec3d & t) {
  for(int i=0;i<3;i++)if(!std::isfinite(r[i])||!std::isfinite(t[i]))return false;
  return t[2]>1e-6;
}
inline bool all_points_positive_depth(const std::vector<cv::Point3f> & objects,const cv::Vec3d & r,const cv::Vec3d & t) {
  if(!finite_cv_pose(r,t))return false;
  cv::Mat rotation;cv::Rodrigues(r,rotation);
  for(const auto & p:objects) {
    const double depth=rotation.at<double>(2,0)*p.x+rotation.at<double>(2,1)*p.y+rotation.at<double>(2,2)*p.z+t[2];
    if(!std::isfinite(depth)||depth<=1e-6)return false;
  }
  return true;
}
inline bool choose_ippe_hypothesis(const std::vector<cv::Point3f> & objects,
  const std::vector<cv::Point2f> & image,const cv::Mat & camera,const cv::Mat & distortion,
  const Eigen::Matrix3d & cameraToWorld,const Eigen::Vector3d & cameraOffset,
  cv::Vec3d & selectedRotation,cv::Vec3d & selectedTranslation) {
  PnpHypothesisRecord record;
  std::vector<cv::Mat> rotations,translations;
  try{cv::solvePnPGeneric(objects,image,camera,distortion,rotations,translations,false,cv::SOLVEPNP_IPPE);}
  catch(const cv::Exception &){record.reason="generic_ippe_exception";}
  const double sigmaX=observation_config.pixelSigma*1280/original_width;
  const double sigmaY=observation_config.pixelSigma*1024/original_height;
  for(std::size_t i=0;i<rotations.size()&&i<translations.size();i++) {
    PnpPoseHypothesis candidate;candidate.index=static_cast<int>(i);
    cv::Mat rr,tt;rotations[i].convertTo(rr,CV_64F);translations[i].convertTo(tt,CV_64F);
    for(int k=0;k<3;k++){candidate.rotation[k]=rr.at<double>(k);candidate.translation[k]=tt.at<double>(k);}
    candidate.finite=finite_cv_pose(candidate.rotation,candidate.translation);
    if(candidate.finite) {
      cv::Mat rotation;cv::Rodrigues(candidate.rotation,rotation);
      candidate.positiveDepth=all_points_positive_depth(objects,candidate.rotation,candidate.translation);
      if(candidate.positiveDepth) {
        Eigen::Matrix3d rotationEigen;for(int r=0;r<3;r++)for(int c=0;c<3;c++)rotationEigen(r,c)=rotation.at<double>(r,c);
        const Eigen::Vector3d world=cameraToWorld*Eigen::Vector3d(candidate.translation[0],candidate.translation[1],candidate.translation[2])+cameraOffset;
        const double yaw=tools::eulers(cameraToWorld*rotationEigen,2,1,0)[0];
        candidate.pose={world.x(),world.y(),world.z(),yaw};
        std::vector<cv::Point2f> projected;cv::projectPoints(objects,candidate.rotation,candidate.translation,camera,distortion,projected);
        double squared=0,pixelCost=0;
        for(int p=0;p<4;p++) {
          const double dx=projected[p].x-image[p].x,dy=projected[p].y-image[p].y;
          squared+=dx*dx+dy*dy;pixelCost+=dx*dx/(sigmaX*sigmaX)+dy*dy/(sigmaY*sigmaY);
        }
        candidate.pixelRms=std::sqrt(squared/8);candidate.pixelCost=pixelCost;
        candidate.rankScore=pixelCost;
      }
    }
    record.candidates.push_back(candidate);
  }
  double minimum=std::numeric_limits<double>::infinity();
  for(const auto & candidate:record.candidates)if(candidate.finite&&candidate.positiveDepth&&candidate.pixelCost>=0&&candidate.pixelCost<minimum) {
    minimum=candidate.pixelCost;record.minReprojection=candidate.index;
  }
  if(record.minReprojection>=0) {
    const auto & raw=record.candidates.at(record.minReprojection);
    const Eigen::Vector3d rawPosition(raw.pose[0],raw.pose[1],raw.pose[2]);
    const HistoryPose * history=nullptr;double closest=.75;
    for(const auto & previous:previous_yaw_history) {
      const double dt=observation_time-previous.time,d=(previous.position-rawPosition).norm();
      if(dt>0&&dt<=.2&&d<closest){closest=d;history=&previous;}
    }
    int closeCandidates=0;double bestScore=std::numeric_limits<double>::infinity();
    // Reprojection likelihood is the only criterion without previous legal
    // observation. History only breaks candidates within a fixed pixel-cost
    // margin; it cannot rescue a visibly inconsistent solution.
    for(auto & candidate:record.candidates) {
      if(!candidate.finite||!candidate.positiveDepth||candidate.pixelCost<0||candidate.pixelCost>minimum+4.)continue;
      ++closeCandidates;
      if(history) {
        candidate.historyDistance=(Eigen::Vector3d(candidate.pose[0],candidate.pose[1],candidate.pose[2])-history->position).norm();
        candidate.historyYawDifference=std::abs(observation_wrap(candidate.pose[3]-history->yaw));
        const double positionPenalty=candidate.historyDistance/.25;
        const double anglePenalty=candidate.historyYawDifference/(20*3.14159265358979323846/180);
        candidate.rankScore=candidate.pixelCost+positionPenalty*positionPenalty+anglePenalty*anglePenalty;
      }
      if(candidate.rankScore<bestScore){bestScore=candidate.rankScore;record.selected=candidate.index;}
    }
    record.ambiguous=closeCandidates>1;record.historyUsed=history&&record.ambiguous;
    record.reason=record.historyUsed?"near_tied_pixel_cost_ranked_by_past_observation":"minimum_reprojection_without_usable_history";
    const auto & chosen=record.candidates.at(record.selected);
    selectedRotation=chosen.rotation;selectedTranslation=chosen.translation;
    pnp_hypothesis_records.push_back(std::move(record));return true;
  }
  // Preserve the existing finite IPPE/ITERATIVE fallback if Generic fails on an
  // exactly frontal plane. This fallback is explicit, timed and recorded.
  record.baselineFallback=true;
  if(record.reason.empty())record.reason="no_finite_positive_depth_generic_pose";
  bool solved=false;
  try{solved=cv::solvePnP(objects,image,camera,distortion,selectedRotation,selectedTranslation,false,cv::SOLVEPNP_IPPE);}
  catch(const cv::Exception &){}
  if(!solved||!finite_cv_pose(selectedRotation,selectedTranslation)) {
    selectedRotation={0,0,0};selectedTranslation={0,0,0};
    solved=cv::solvePnP(objects,image,camera,distortion,selectedRotation,selectedTranslation,false,cv::SOLVEPNP_ITERATIVE);
  }
  record.fallbackValid=solved&&all_points_positive_depth(objects,selectedRotation,selectedTranslation);
  if(record.fallbackValid) {
    cv::Mat rotation;cv::Rodrigues(selectedRotation,rotation);
    Eigen::Matrix3d rotationEigen;for(int r=0;r<3;r++)for(int c=0;c<3;c++)rotationEigen(r,c)=rotation.at<double>(r,c);
    const Eigen::Vector3d world=cameraToWorld*Eigen::Vector3d(selectedTranslation[0],selectedTranslation[1],selectedTranslation[2])+cameraOffset;
    record.fallbackPose={world.x(),world.y(),world.z(),tools::eulers(cameraToWorld*rotationEigen,2,1,0)[0]};
  }
  const bool valid=record.fallbackValid;
  pnp_hypothesis_records.push_back(std::move(record));
  return valid;
}
}
