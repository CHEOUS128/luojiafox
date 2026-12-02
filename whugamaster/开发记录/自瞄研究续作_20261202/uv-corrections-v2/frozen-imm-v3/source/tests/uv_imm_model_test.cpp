#include "game_uv_imm.hpp"
#include <iostream>
#include <stdexcept>
int main(){
  int checks=0;auto require_impl=[&](bool v,int line){++checks;if(!v){std::cerr<<"UV IMM assertion line "<<line<<" checks "<<checks<<std::endl;throw std::runtime_error("UV IMM model assertion failed at "+std::to_string(line));}};
#define require(v) require_impl((v),__LINE__)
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
  // A compatible pair can straddle the visible hemisphere. The invalid
  // branch must have zero likelihood, not veto the valid branch's update.
  whuga::imm::Bank edge;edge.initialize(x,P);
  edge.states[0].x[6]=1.4;edge.states[1].x[6]=1.7;
  require(std::abs(whuga::imm::wrap(edge.states[0].x[6]-edge.states[1].x[6]))<whuga::uv::pi/4);
  auto visible=whuga::uv::project(edge.states[0].x,0,4,.1463,.103664,whuga::uv::context);
  require(visible.valid&&!whuga::uv::project(edge.states[1].x,0,4,.1463,.103664,whuga::uv::context).valid);
  const auto one=edge.observe(visible.pixels,0,4,.1463,.103664,whuga::uv::context,.75,.12,.4);
  require(one.valid);require(edge.lastUpdateValid[0]&&!edge.lastUpdateValid[1]);
  require(edge.weights[0]==1&&edge.weights[1]==0&&edge.invalidBranches==1);
  const auto zeroStep=edge.predict(I,zero,0.,4);require(zeroStep.x.allFinite()&&zeroStep.P.allFinite());
  const auto backStep=edge.predict(I,zero,-.01,4);require(backStep.x.allFinite()&&backStep.P.allFinite());
  edge.predict(I,zero,.01,4);require(edge.weights.minCoeff()>0);
  whuga::imm::Bank numerical;numerical.initialize(x,P);
  numerical.states[1].P(0,0)=std::numeric_limits<double>::quiet_NaN();
  const auto numericalObservation=whuga::uv::project(x,0,4,.1463,.103664,whuga::uv::context);
  const auto numericalUpdate=numerical.observe(numericalObservation.pixels,0,4,.1463,.103664,whuga::uv::context,.75,.12,.4);
  require(numericalUpdate.valid&&numerical.weights[1]==0&&numericalUpdate.P.allFinite());
  const auto numericalPrediction=numerical.predict(I,zero,.01,4);
  require(numericalPrediction.x.allFinite()&&numericalPrediction.P.allFinite());
  whuga::imm::Bank invisible;invisible.initialize(x,P);
  invisible.states[0].x[6]=invisible.states[1].x[6]=2.;const auto oldState=invisible.states[0];
  const auto none=invisible.observe(visible.pixels,0,4,.1463,.103664,whuga::uv::context,.75,.12,.4);
  require(!none.valid&&invisible.allBranchesInvalid==1&&invisible.invalidBranches==2);
  require((invisible.states[0].x-oldState.x).norm()==0&&(invisible.states[0].P-oldState.P).norm()==0);
  // Preserve the original public outpost angular-speed constraint in both
  // branches, including after the bank was already initialized.
  for(double rate:{2.51,-2.51}){
    whuga::imm::Bank outpost;outpost.initialize(x,P);
    outpost.states[0].x[7]=3.2;outpost.states[1].x[7]=-2.8;
    outpost.constrain_turn_rate(rate);
    Eigen::MatrixXd F=I;F(6,7)=.02;
    const auto p=outpost.predict(F,zero,.02,3);
    require(std::abs(p.x[7]-rate)<1e-12&&std::abs(p.x[6]-rate*.02)<1e-12);
    require(std::abs(outpost.states[0].x[7]-rate)<1e-12&&std::abs(outpost.states[1].x[7]-rate)<1e-12);
  }
  for(double dt:{.0166666666667,.0333333333333,.0666666666667}){
    whuga::imm::Bank model;model.initialize(x,P);
    Eigen::MatrixXd F=I;F(0,1)=F(2,3)=F(4,5)=F(6,7)=dt;
    Eigen::MatrixXd Q=zero;for(int k:{0,2,4}){Q(k,k)=dt*dt*dt*dt*25;Q(k,k+1)=Q(k+1,k)=dt*dt*dt*50;Q(k+1,k+1)=dt*dt*100;}
    for(int n=0;n<30;++n){const auto predicted=model.predict(F,Q,dt,4);const auto h=whuga::uv::project(predicted.x,0,4,.1463,.103664,whuga::uv::context);
      require(h.valid);const auto u=model.observe(h.pixels,0,4,.1463,.103664,whuga::uv::context,.75,.12,.4);require(u.valid);
      require(model.weights.minCoeff()>0&&std::abs(model.weights.sum()-1)<1e-12);require((u.P-u.P.transpose()).norm()<1e-9);
    }
  }
  // Diagnose, do not hide, an existing IMM/Planner semantic issue. Planner
  // traverses backward and then forward to its centre sample. A mode reset
  // along that path can make that centre differ from the direct prediction.
  auto midpoint=[&](bool divergentRates,bool forecastOnly){
    whuga::imm::Bank m;m.initialize(x,P);
    whuga::imm::State forecastState;bool hypothetical=false;
    m.states[0].x[6]=.1;m.states[1].x[6]=divergentRates?.2:.12;
    m.states[0].x[7]=divergentRates?6.:.3;m.states[1].x[7]=divergentRates?-2.:.35;
    auto step=[&](double dt){
      Eigen::MatrixXd F=I;F(0,1)=F(2,3)=F(4,5)=F(6,7)=dt;
      Eigen::MatrixXd Q=zero;for(int k:{0,2,4,6}){
        const double q=k==6?400.:100.;Q(k,k)=dt*dt*dt*dt*q/4;
        Q(k,k+1)=Q(k+1,k)=dt*dt*dt*q/2;Q(k+1,k+1)=dt*dt*q;
      }
      if(hypothetical&&forecastOnly){forecastState=whuga::imm::forecast(forecastState,F,Q);return forecastState;}
      return m.predict(F,Q,dt,4);
    };
    const auto direct=step(.3);forecastState=direct;hypothetical=true;step(-.51);whuga::imm::State returned;
    for(int i=0;i<51;++i)returned=step(.01);
    Eigen::VectorXd d=returned.x-direct.x;d[6]=whuga::imm::wrap(d[6]);
    return std::array<double,3>{{d.cwiseAbs().maxCoeff(),(returned.P-direct.P).norm(),double(m.geometryResets)}};
  };
  const auto ordinaryMidpoint=midpoint(false,true),divergentMidpoint=midpoint(true,true);
  const auto legacyOrdinaryMidpoint=midpoint(false,false),legacyDivergentMidpoint=midpoint(true,false);
  const bool midpointConsistent=ordinaryMidpoint[0]<1e-9&&divergentMidpoint[0]<1e-9;
  require(midpointConsistent);
  require(legacyDivergentMidpoint[0]>.1&&legacyDivergentMidpoint[2]>0);
  std::cout<<"{\"test\":\"two-CV-pixel-IMM-v3\",\"passed\":true,\"checks\":"<<checks
    <<",\"singleInvalidBranchAccepted\":true,\"outpostConstraintRetained\":true,\"accelerationState\":false,\"sameObservationSpace\":true"
    <<",\"plannerMidpoint\":{\"consistent\":"<<(midpointConsistent?"true":"false")
    <<",\"ordinaryStateMaxError\":"<<ordinaryMidpoint[0]<<",\"ordinaryCovarianceNormError\":"<<ordinaryMidpoint[1]
    <<",\"divergentStateMaxError\":"<<divergentMidpoint[0]<<",\"divergentCovarianceNormError\":"<<divergentMidpoint[1]
    <<",\"divergentGeometryResets\":"<<divergentMidpoint[2]
    <<",\"legacyBankTraversalStateMaxError\":"<<legacyDivergentMidpoint[0]<<",\"legacyBankTraversalResets\":"<<legacyDivergentMidpoint[2]
    <<"},\"promotionEligible\":false,\"promotionReason\":\"functionality_only_not_hit_acceptance\"}\n";
}
