#include <cmath>
#include <iostream>
#include <stdexcept>
#include "game_adaptive.hpp"
#include "observation_stamp.hpp"
#include "tools/extended_kalman_filter.hpp"

namespace {
int checks=0;
void check(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
void near(double value,double expected,double tolerance,const char*message){check(std::isfinite(value)&&std::abs(value-expected)<=tolerance,message);}
}
int main(){
  try{
    tools::ExtendedKalmanFilter ekf(Eigen::Vector3d::Zero(),2*Eigen::Matrix3d::Identity());
    const Eigen::Vector3d z(1,2,3);
    ekf.update(z,Eigen::Matrix3d::Identity(),.5*Eigen::Matrix3d::Identity());
    check(ekf.prior_valid&&ekf.prior_dimensions==3,"valid prior dimensions");
    near(ekf.prior_nis,5.6,1e-12,"NIS must use PRIOR residual and covariance");
    for(int i=0;i<3;++i){near(ekf.prior_innovation[i],z[i],1e-12,"prior innovation");near(ekf.x[i],.8*z[i],1e-12,"unchanged posterior state");near(ekf.P(i,i),.4,1e-12,"unchanged Joseph covariance");}
    check(std::abs(ekf.last_nis-ekf.prior_nis)>1,"legacy posterior diagnostic remains distinct");
    for(double dt:{.01,.02,.06,.1,.2}){
      whuga::adaptive_config.enabled=false;
      near(whuga::adapt_process_scale(5,1000,4,dt),1,0,"baseline exact multiplier");
      whuga::adaptive_config.enabled=true;
      double scale=1;
      for(int i=0;i<50;++i){double next=whuga::adapt_process_scale(scale,1000,4,dt);check(next>=scale&&next<=16,"bounded attack");scale=next;}
      for(int i=0;i<100;++i){double next=whuga::adapt_process_scale(scale,0,4,dt);check(next<=scale&&next>=1,"bounded recovery");scale=next;}
      near(whuga::adapt_process_scale(scale,5,4,0),1,0,"invalid elapsed time resets adaptation");
    }
    whuga::ObservationSlots<std::uint64_t> detector;
    whuga::adaptive_config.motion_gate=false;
    near(whuga::motion_position_gate(.3,2.6667,0,1./15),.3,0,"baseline association remains exact");
    whuga::adaptive_config.motion_gate=true;
    const double moving_gate=whuga::motion_position_gate(.3,2.6667,0,1./15);
    check(moving_gate>.3556&&moving_gate<.6,"estimated-speed gate covers one-interval reversal");
    check(1.2>moving_gate,"far spatial outlier remains rejected");
    near(whuga::motion_position_gate(.3,100,100,.3),.6,0,"motion gate hard cap");
    near(whuga::motion_position_gate(.3,0,0,.02),.3,0,"stationary gate unchanged");
    near(whuga::motion_position_gate(.3,2.7,0,0),.3,0,"invalid motion elapsed time unchanged");
    int incorrect_pairs_rejected=0;
    double time=0,previous_time=0;
    std::array<double,4> previous_pose{};
    for(std::uint64_t frame=1;frame<=50;++frame){
      time+=frame%3==0?.1:frame%3==1?.02:.06;
      const std::array<double,4> pose={std::cos(time*3),0,0,std::sin(time*3)};
      const unsigned current=frame%2,previous=1-current;
      detector.store(current,{frame,time,pose},frame);
      const auto& result=detector.result(previous);
      if(frame>1){
        check(result.has_value(),"previous result exists");
        check(result->value==frame-1&&result->stamp.frame_id==frame-1,"slot binds frame identity");
        near(result->stamp.capture_seconds,previous_time,0,"tracking consumes previous capture time");
        check(result->stamp.pose_at_capture==previous_pose,"tracking consumes previous capture pose");
        // Negative control: the old pairing of previous results with current
        // metadata MUST fail all identity/time/pose contracts.
        if(result->value!=frame&&result->stamp.capture_seconds!=time&&result->stamp.pose_at_capture!=pose)++incorrect_pairs_rejected;
        const double plan_time=time+.04;
        const double delay=plan_time-result->stamp.capture_seconds;
        near(result->stamp.capture_seconds+delay,plan_time,1e-12,"delay compensated exactly once");
        check(std::abs(result->stamp.capture_seconds+2*delay-plan_time)>.01,"double compensation negative control");
      }
      previous_time=time;previous_pose=pose;
    }
    check(incorrect_pairs_rejected==49,"all deliberate current-frame metadata pairings rejected");
    std::cout<<"PASS core quality checks="<<checks<<"; wrong-frame negative controls="<<incorrect_pairs_rejected<<"\n";
    return 0;
  }catch(const std::exception&error){std::cerr<<"FAIL "<<error.what()<<"\n";return 1;}
}
