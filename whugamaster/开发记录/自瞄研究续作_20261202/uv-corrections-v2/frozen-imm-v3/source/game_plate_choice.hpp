#pragma once
#include <Eigen/Dense>
#include <array>
#include <cmath>
#include <limits>
#include <vector>
namespace whuga::plate {
enum class Mode { nearest, face_on, observed_visible };
inline thread_local Mode mode=Mode::nearest;
inline const char* mode_name(){return mode==Mode::nearest?"nearest":mode==Mode::face_on?"face-on":"observed-visible";}
struct Choice { int board=-1,observed=-1;double facing=-2;bool anchorUsed=false; };
inline double facing(const Eigen::Vector4d& board,double pitch){
  const Eigen::Vector3d p=board.head<3>();const double length=p.norm();if(!p.allFinite()||length<1e-6)return -2.;
  const Eigen::Vector3d inward(std::cos(board[3])*std::cos(pitch),std::sin(board[3])*std::cos(pitch),-std::sin(pitch));
  return inward.dot(p)/length;
}
inline Choice choose(const std::vector<Eigen::Vector4d>& boards,int observed,double pitch){
  Choice out;out.observed=observed;if(boards.empty())return out;
  if(mode==Mode::observed_visible&&observed>=0&&observed<static_cast<int>(boards.size())){
    const double face=facing(boards[observed],pitch);
    if(face>1e-6){out.board=observed;out.facing=face;out.anchorUsed=true;return out;}
  }
  double bestDistance=std::numeric_limits<double>::infinity(),bestFacing=-2.;
  for(int i=0;i<static_cast<int>(boards.size());++i){
    const double distance=boards[i].head<2>().norm(),face=facing(boards[i],pitch);
    if(!std::isfinite(distance)||distance<1e-6)continue;
    if(mode==Mode::nearest){if(distance<bestDistance){bestDistance=distance;out.board=i;out.facing=face;}}
    else if(face>bestFacing+1e-12||(std::abs(face-bestFacing)<=1e-12&&distance<bestDistance)){
      bestFacing=face;bestDistance=distance;out.board=i;out.facing=face;
    }
  }
  return out;
}
struct Trace {
  int previousReferenceBoard=-1,observedBoard=-1,referenceBoard=-1,sampleCount=0;
  Choice lastAim;
  std::array<int,100> boards{};
  std::array<double,100> facings{};
  std::array<bool,100> anchorUsed{};
};
inline thread_local Trace trace;
inline thread_local int lastReferenceBoard=-1;
inline void begin_plan(bool reinitialized){if(reinitialized)lastReferenceBoard=-1;trace={};trace.previousReferenceBoard=lastReferenceBoard;}
inline void record_sample(int i,const Choice& c){trace.boards.at(i)=c.board;trace.facings.at(i)=c.facing;trace.anchorUsed.at(i)=c.anchorUsed;trace.observedBoard=c.observed;trace.sampleCount=i+1;if(i==50)trace.referenceBoard=c.board;}
inline void complete_plan(){lastReferenceBoard=trace.referenceBoard;}
}
