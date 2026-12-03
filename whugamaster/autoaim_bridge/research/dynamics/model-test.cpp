#include "dynamics_model.hpp"
#include <iostream>
#include <stdexcept>
using namespace whuga::dynamics;
int checks=0;void check(bool test){if(!test)throw std::runtime_error("dynamics model assertion failed");++checks;}
int main(){
  double maxSemigroup=0,maxInverse=0,maxQCompose=0,maxIntegral=0;
  for(auto selected:{Mode::ca,Mode::singer})for(double t:{.00001,.001,.01,.02,.05,.1,.35,.5,1.,3.}){
    const auto f=transition(t,selected),q=process_noise(t,selected),half=transition(t/2,selected),qh=process_noise(t/2,selected);
    double semigroup=(f-half*half).cwiseAbs().maxCoeff(),inverse=(transition(-t,selected)*f-Eigen::Matrix3d::Identity()).cwiseAbs().maxCoeff();
    double compose=(q-half*qh*half.transpose()-qh).cwiseAbs().maxCoeff();
    maxSemigroup=std::max(maxSemigroup,semigroup);maxInverse=std::max(maxInverse,inverse);maxQCompose=std::max(maxQCompose,compose);
    check(semigroup<1e-12);check(inverse<1e-9);check(compose<1e-9);
    Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> eigen(q);check(eigen.eigenvalues().minCoeff()>-1e-12);check((q-q.transpose()).norm()<1e-12);
    Eigen::Matrix3d numerical=Eigen::Matrix3d::Zero();const int n=4000;for(int i=0;i<n;++i){const Eigen::Vector3d g=transition((i+.5)*t/n,selected).col(2);numerical+=g*g.transpose()*(jerkSpectralDensity*t/n);}
    const double integral=(numerical-q).norm()/std::max(1.,q.norm());maxIntegral=std::max(maxIntegral,integral);check(integral<3e-6);
  }
  for(auto selected:{Mode::ca,Mode::singer}){
    mode=selected;Eigen::VectorXd state=Eigen::VectorXd::Zero(11),p=Eigen::VectorXd::Ones(11);augment(state,p);check(state.size()==14&&p[11]==9);
    state[0]=4;state[1]=-2;state[11]=3;Eigen::MatrixXd f=Eigen::MatrixXd::Identity(11,11),q=Eigen::MatrixXd::Identity(11,11);
    extend(f,q,-.51,true);Eigen::VectorXd walked=f*state;
    for(int i=0;i<51;++i){f=Eigen::MatrixXd::Identity(11,11);q=Eigen::MatrixXd::Identity(11,11);extend(f,q,.01,true);check(q.norm()==0);walked=f*walked;}
    check((walked-state).norm()<1e-10);check((f*state).allFinite());
    bool rejected=false;try{extend(f,q,-.01,false);}catch(const std::runtime_error&){rejected=true;}check(rejected);
  }
  mode=Mode::cv;Eigen::VectorXd x=Eigen::VectorXd::Ones(11),p=x;augment(x,p);check(x.size()==11);check(process_noise(0,Mode::ca).norm()==0);
  std::cout<<"{\"passed\":true,\"checks\":"<<checks<<",\"maxSemigroup\":"<<maxSemigroup<<",\"maxInverse\":"<<maxInverse<<",\"maxQCompose\":"<<maxQCompose<<",\"maxIndependentMidpointIntegral\":"<<maxIntegral<<"}\n";
}
