#pragma once
#include "game_uv_research.hpp"
#include <array>
namespace whuga::imm {
struct Config { bool enabled=false; double lowQ=.25,highQ=4.,switchRate=1.25; };
inline thread_local Config config;
struct State { Eigen::VectorXd x;Eigen::MatrixXd P; };
inline double wrap(double a){return std::atan2(std::sin(a),std::cos(a));}
inline State mixture(const std::array<State,2>& states,const Eigen::Vector2d& weights){
  State out;out.x=states[0].x*weights[0]+states[1].x*weights[1];
  out.x[6]=wrap(states[0].x[6]+weights[1]*wrap(states[1].x[6]-states[0].x[6]));
  out.P=Eigen::MatrixXd::Zero(11,11);
  for(int i=0;i<2;++i){Eigen::VectorXd d=states[i].x-out.x;d[6]=wrap(d[6]);out.P+=weights[i]*(states[i].P+d*d.transpose());}
  out.P=(out.P+out.P.transpose()).eval()/2.;return out;
}
struct Bank {
  bool initialized=false;
  std::array<State,2> states;
  Eigen::Vector2d weights{.5,.5};
  std::array<double,2> lastNis{{-1,-1}},lastLogLikelihood{{0,0}};
  int geometryResets=0;
  void initialize(const Eigen::VectorXd& x,const Eigen::MatrixXd& P){
    states={State{x,P},State{x,P}};weights<<.5,.5;initialized=true;geometryResets=0;
  }
  // The two branches share a board phase convention. If it no longer agrees,
  // choose the likelier estimate and restart the other; never average plates.
  void ensure_compatible(int boardCount){
    if(std::abs(wrap(states[1].x[6]-states[0].x[6]))>whuga::uv::pi/std::max(2,boardCount)||
       std::abs(states[1].x[8]-states[0].x[8])>.12||
       std::abs(states[1].x[8]+states[1].x[9]-states[0].x[8]-states[0].x[9])>.12){
      const int best=weights[1]>weights[0]?1:0;
      states[1-best]=states[best];weights[best]=.75;weights[1-best]=.25;++geometryResets;
    }
  }
  State predict(const Eigen::MatrixXd& F,const Eigen::MatrixXd& Q,double dt,int boardCount){
    ensure_compatible(boardCount);
    // Continuous-time symmetric transition avoids making mode switching depend
    // on how many image frames happen to arrive. Backward Planner samples do not
    // switch modes; that is a by-value prediction, not a past observation.
    const double change=dt>0?.5*(1.-std::exp(-2.*config.switchRate*dt)):0.;
    Eigen::Matrix2d T;T<<1.-change,change,change,1.-change;
    const Eigen::Vector2d nextWeights=T*weights;
    std::array<State,2> mixed;
    for(int i=0;i<2;++i){Eigen::Vector2d w;for(int j=0;j<2;++j)w[j]=T(i,j)*weights[j]/nextWeights[i];mixed[i]=mixture(states,w);}
    for(int i=0;i<2;++i){
      Eigen::MatrixXd modeQ=Q;modeQ.topLeftCorner(6,6)*=i==0?config.lowQ:config.highQ;
      states[i].x=F*mixed[i].x;states[i].x[6]=wrap(states[i].x[6]);
      states[i].P=F*mixed[i].P*F.transpose()+modeQ;
    }
    weights=nextWeights;return mixture(states,weights);
  }
  whuga::uv::Update observe(const whuga::uv::Pixels& z,int id,int count,double width,double height,
      const whuga::uv::Context& camera,double sigma,double radiusMin,double radiusMax){
    whuga::uv::Update out;
    Eigen::Vector2d logWeight;std::array<State,2> corrected;
    for(int i=0;i<2;++i){
      const auto h=whuga::uv::project(states[i].x,id,count,width,height,camera);
      const auto v=whuga::uv::innovation(z,h,states[i].P,sigma);
      if(!v.valid)return out;
      const auto update=whuga::uv::correct(states[i].x,states[i].P,h,v,sigma);
      if(!update.valid)return out;
      corrected[i]={update.x,update.P};
      corrected[i].x[8]=std::clamp(corrected[i].x[8],radiusMin,radiusMax);
      corrected[i].x[9]=std::clamp(corrected[i].x[8]+corrected[i].x[9],radiusMin,radiusMax)-corrected[i].x[8];
      const auto decomposition=v.S.ldlt();
      double logDet=0;for(int j=0;j<8;++j)logDet+=std::log(decomposition.vectorD()[j]);
      lastNis[i]=v.nis;lastLogLikelihood[i]=-.5*(v.nis+logDet+8.*std::log(2.*whuga::uv::pi));
      logWeight[i]=std::log(std::max(1e-12,weights[i]))+lastLogLikelihood[i];
    }
    const double top=logWeight.maxCoeff();Eigen::Vector2d probability=(logWeight.array()-top).exp().matrix();probability/=probability.sum();
    // Numerical floor preserves a branch, but it never uses a motion label.
    probability=probability.cwiseMax(1e-8);weights=probability/probability.sum();states=corrected;
    ensure_compatible(count);const auto fused=mixture(states,weights);
    out.x=fused.x;out.P=fused.P;out.valid=out.x.allFinite()&&out.P.allFinite();return out;
  }
};
}
