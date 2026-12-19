#include "game_observation_research.hpp"
#include <iostream>
int main() {
  int checks=0;
  auto require=[&](bool value){++checks;if(!value)throw std::runtime_error("observation model assertion failed");};
  using namespace whuga::research;
  for(double correlation:{0.,.2,.7})for(double amplitude:{0.,.1,1.,5.,100.}) {
    Eigen::Matrix4d S=Eigen::Matrix4d::Identity();S(0,1)=S(1,0)=correlation;
    S(2,2)=.2;S(3,3)=.04;
    const Eigen::Vector4d innovation(amplitude,-.2,.05,.01);
    const double nis=association_nis(innovation,S);
    require(std::abs(nis-innovation.dot(S.inverse()*innovation))<1e-8);
    require(std::abs(association_nis(2*innovation,S)-4*nis)<1e-7);
    require(association_nis(innovation,2*S)<=nis+1e-10);
    const Eigen::MatrixXd R=Eigen::Matrix4d::Identity()*.01;
    observation_config.huber=false;
    require((huber_innovation_covariance(R,S,innovation)-R).norm()==0);
    observation_config.huber=true;
    const auto robust=huber_innovation_covariance(R,S,innovation);
    require(robust.allFinite());require((robust-robust.transpose()).norm()<1e-10);
    Eigen::SelfAdjointEigenSolver<Eigen::MatrixXd> eigen(robust-R);
    require(eigen.eigenvalues().minCoeff()>-1e-8);
    if(amplitude<=1)require((robust-R).norm()<1e-12);
  }
  const Eigen::Matrix4d R=Eigen::Matrix4d::Identity()*.1,P=Eigen::Matrix4d::Identity()*.5;
  const Eigen::Matrix4d S=P+R;
  const Eigen::Vector4d large(100,0,0,0);
  observation_config.huber=true;
  const auto robust=huber_innovation_covariance(R,S,large);
  const Eigen::Vector4d oldStep=P*S.inverse()*large,newStep=P*(P+robust).inverse()*large;
  require(newStep.norm()<oldStep.norm()/10);
  require(association_nis(Eigen::Vector4d::Zero(),S)==0);
  auto invalid=S;invalid(0,0)=-1;
  require(!std::isfinite(association_nis(large,invalid)));
  require((huber_innovation_covariance(R,invalid,large)-R).norm()==0);
  std::cout<<"{\"test\":\"observation-model\",\"checks\":"<<checks<<",\"passed\":true,\"oldCorrection\":"<<oldStep.norm()<<",\"robustCorrection\":"<<newStep.norm()<<"}\n";
}
