#include "game_uv_imm.hpp"
#include <iostream>
#include <stdexcept>
int main(){
  int checks=0;auto require=[&](bool v){++checks;if(!v)throw std::runtime_error("UV IMM model assertion failed");};
  Eigen::VectorXd x=Eigen::VectorXd::Zero(11);x[0]=5;x[8]=.25;
  Eigen::MatrixXd P=Eigen::MatrixXd::Identity(11,11)*.01;
  std::array<whuga::imm::State,2> states{{{x,P},{x,P}}};states[1].x[0]+=.2;
  auto fused=whuga::imm::mixture(states,Eigen::Vector2d(.5,.5));
  require(std::abs(fused.x[0]-5.1)<1e-12);require(std::abs(fused.P(0,0)-.02)<1e-12);
  states[0].x[6]=whuga::uv::pi-.01;states[1].x[6]=-whuga::uv::pi+.01;
  fused=whuga::imm::mixture(states,Eigen::Vector2d(.5,.5));require(std::abs(std::abs(fused.x[6])-whuga::uv::pi)<1e-12);
  require(std::abs(fused.P(6,6)-.0101)<1e-10);
  whuga::imm::Bank a,b;a.initialize(x,P);b.initialize(x,P);a.weights<<.9,.1;b.weights=a.weights;
  const Eigen::MatrixXd I=Eigen::MatrixXd::Identity(11,11),zero=Eigen::MatrixXd::Zero(11,11);
  a.predict(I,zero,.1,4);b.predict(I,zero,.05,4);b.predict(I,zero,.05,4);
  require((a.weights-b.weights).norm()<1e-12);require(std::abs(a.weights.sum()-1)<1e-12);
  const auto before=a.weights;a.predict(I,zero,-.1,4);require((a.weights-before).norm()<1e-12);
  whuga::imm::Bank bad;bad.initialize(x,P);bad.states[1].x[6]=1.2;bad.weights<<.8,.2;
  bad.ensure_compatible(4);require(bad.geometryResets==1);require((bad.states[0].x-bad.states[1].x).norm()==0);
  bad.initialize(x,P);bad.states[1].x[8]+=.16;bad.ensure_compatible(4);require(bad.geometryResets==1);
  whuga::uv::begin_frame(640,360,300,300,319.5,179.5,0,0);
  whuga::imm::Bank bank;bank.initialize(x,P);
  bank.states[0].P=P*.0001;bank.states[1].P=P*10.;
  auto actual=x;actual[2]=.12;const auto observation=whuga::uv::project(actual,0,4,.1463,.103664,whuga::uv::context);require(observation.valid);
  const auto corrected=bank.observe(observation.pixels,0,4,.1463,.103664,whuga::uv::context,.75,.12,.4);
  require(corrected.valid);require(bank.weights[1]>.5);require(std::abs(bank.weights.sum()-1)<1e-12);
  Eigen::SelfAdjointEigenSolver<Eigen::MatrixXd> eigen(corrected.P);require(eigen.eigenvalues().minCoeff()>-1e-9);
  for(double dt:{.0166666666667,.0333333333333,.0666666666667}){
    whuga::imm::Bank model;model.initialize(x,P);
    Eigen::MatrixXd F=I;F(0,1)=F(2,3)=F(4,5)=F(6,7)=dt;
    Eigen::MatrixXd Q=zero;for(int k:{0,2,4}){Q(k,k)=dt*dt*dt*dt*25;Q(k,k+1)=Q(k+1,k)=dt*dt*dt*50;Q(k+1,k+1)=dt*dt*100;}
    for(int n=0;n<30;++n){const auto predicted=model.predict(F,Q,dt,4);const auto h=whuga::uv::project(predicted.x,0,4,.1463,.103664,whuga::uv::context);
      require(h.valid);const auto u=model.observe(h.pixels,0,4,.1463,.103664,whuga::uv::context,.75,.12,.4);require(u.valid);
      require(model.weights.minCoeff()>0&&std::abs(model.weights.sum()-1)<1e-12);require((u.P-u.P.transpose()).norm()<1e-9);
    }
  }
  std::cout<<"{\"test\":\"two-CV-pixel-IMM\",\"passed\":true,\"checks\":"<<checks<<",\"accelerationState\":false,\"sameObservationSpace\":true}\n";
}
