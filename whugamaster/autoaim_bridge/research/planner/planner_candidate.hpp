#pragma once
#include <Eigen/Dense>
#include <array>
#include <cmath>
#include <limits>
#include <vector>
namespace whuga::planner_candidate {
inline thread_local bool direct=false,sequence=false,hysteresis=false;
inline thread_local int previousBoard=-1,anchor=-1,currentBoard=-1,centerBoard=-1;
inline thread_local bool priorTracking=false;
inline thread_local int retained=0,switches=0;
inline thread_local std::array<std::array<double,4>,41> samples{};
inline thread_local std::array<int,100> referenceBoards{};
inline void begin(bool reset,bool tracking) {
  if(reset||!tracking||!priorTracking)previousBoard=-1;
  priorTracking=tracking;anchor=previousBoard;currentBoard=-1;centerBoard=-1;retained=0;switches=0;
  referenceBoards.fill(-1);
}
inline double facing(const Eigen::Vector4d& b) {
  const double length=b.head<3>().norm();
  return length>1e-8?(std::cos(b[3])*b[0]+std::sin(b[3])*b[1])/length:-1.;
}
inline int choose(const std::vector<Eigen::Vector4d>& boards) {
  int best=-1;double bestDistance=1e10;
  for(int i=0;i<(int)boards.size();++i) {
    const double d=boards[i].head<2>().norm();
    if(d<bestDistance){bestDistance=d;best=i;}
  }
  if(hysteresis&&anchor>=0&&anchor<(int)boards.size()&&best>=0) {
    const double oldDistance=boards[anchor].head<2>().norm();
    // Public fixed game armor pitch is zero. A 4cm distance margin and a
    // 70 degree facing limit are fixed candidates, never scene-dependent.
    if(facing(boards[anchor])>0.3420201433256687&&oldDistance<=bestDistance+.04) {
      if(best!=anchor)++retained;
      best=anchor;
    }
  }
  if(anchor>=0&&best!=anchor)++switches;
  anchor=best;currentBoard=best;return best;
}
inline void start_samples(){anchor=previousBoard;}
inline void record(int index,int board){referenceBoards.at(index)=board;if(index==50)centerBoard=board;}
inline void complete(){previousBoard=centerBoard;}
}
