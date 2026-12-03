#pragma once
#include <Eigen/Dense>
#include <array>
#include <cmath>
#include <stdexcept>
namespace whuga::dynamics {
enum class Mode { cv,ca,singer };
inline thread_local Mode mode=Mode::cv;
constexpr double tau=.25,accelerationVariance=9.,jerkSpectralDensity=72.;
inline bool enabled(){return mode!=Mode::cv;}
inline const char* name(){return mode==Mode::cv?"cv":mode==Mode::ca?"ca":"singer";}
inline Eigen::Matrix3d transition(double dt,Mode selected) {
  if(!std::isfinite(dt)||std::abs(dt)>4)throw std::runtime_error("invalid dynamics step");
  Eigen::Matrix3d f=Eigen::Matrix3d::Identity();f(0,1)=dt;
  if(selected==Mode::singer){
    const double beta=1/tau,x=beta*dt,e=std::exp(-x);
    double va=-std::expm1(-x)/beta,pa=(dt-va)/beta;
    if(std::abs(x)<.01){
      // Stable entire-function series near zero, including negative steps.
      double term=1.,sv=1.,sp=.5;
      for(int k=1;k<=10;++k){term*=(-x)/(k+1);sv+=term;sp+=term/(k+2);}
      va=dt*sv;pa=dt*dt*sp;
    }
    f(0,2)=pa;f(1,2)=va;f(2,2)=e;
  }else {f(0,2)=dt*dt*.5;f(1,2)=dt;}
  return f;
}
inline Eigen::Matrix3d process_noise(double dt,Mode selected) {
  if(!std::isfinite(dt)||dt<0||dt>4)throw std::runtime_error("process noise requires nonnegative live step");
  Eigen::Matrix3d q=Eigen::Matrix3d::Zero();if(dt==0)return q;
  if(selected==Mode::ca){const double t2=dt*dt,t3=t2*dt,t4=t3*dt,t5=t4*dt;
    q<<t5/20,t4/8,t3/6,t4/8,t3/3,t2/2,t3/6,t2/2,dt;
    return jerkSpectralDensity*q;
  }
  // Q = q_j integral exp(Au) L L' exp(Au)' du. Positive Gauss weights
  // preserve PSD; segments <= 0.1 s bound quadrature error for tau=0.25 s.
  constexpr std::array<double,4> nodes{.1834346424956498,.5255324099163290,.7966664774136267,.9602898564975363};
  constexpr std::array<double,4> weights{.3626837833783620,.3137066458778873,.2223810344533745,.1012285362903763};
  const int segments=std::max(1,(int)std::ceil(dt/.1));const double h=dt/segments;
  for(int j=0;j<segments;++j)for(int k=0;k<4;++k)for(int sign:{-1,1}){
    const double u=(j+.5)*h+sign*.5*h*nodes[k];const Eigen::Vector3d g=transition(u,selected).col(2);
    q.noalias()+=weights[k]*.5*h*jerkSpectralDensity*(g*g.transpose());
  }
  return q;
}
inline void augment(Eigen::VectorXd& x,Eigen::VectorXd& diagonal){
  if(!enabled())return;
  if(x.size()!=11||diagonal.size()!=11)throw std::runtime_error("unexpected base dynamics dimension");
  x.conservativeResize(14);x.tail<3>().setZero();diagonal.conservativeResize(14);diagonal.tail<3>().setConstant(accelerationVariance);
}
inline void extend(Eigen::MatrixXd& f,Eigen::MatrixXd& q,double dt,bool forecast){
  if(!enabled())return;
  if(!forecast&&dt<0)throw std::runtime_error("negative live dynamics step");
  const Eigen::MatrixXd oldF=f,oldQ=q;
  f=Eigen::MatrixXd::Identity(14,14);q=Eigen::MatrixXd::Zero(14,14);
  f.topLeftCorner(11,11)=oldF;
  if(!forecast)q.topLeftCorner(11,11)=oldQ;
  const Eigen::Matrix3d axisF=transition(dt,mode),axisQ=forecast?Eigen::Matrix3d::Zero().eval():process_noise(dt,mode);
  for(int axis=0;axis<3;++axis){const std::array<int,3> idx{2*axis,2*axis+1,11+axis};
    for(int r=0;r<3;++r)for(int c=0;c<3;++c){f(idx[r],idx[c])=axisF(r,c);q(idx[r],idx[c])=axisQ(r,c);}
  }
}
}
