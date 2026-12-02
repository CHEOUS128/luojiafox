#include "game_uv_joint.hpp"
#include <iostream>
#include <stdexcept>

int main(){
  int checks=0;double jacobianWorst=0,sharedJacobianWorst=0,minimumEigenvalue=1;
  auto require=[&](bool condition){++checks;if(!condition)throw std::runtime_error("UV joint assertion "+std::to_string(checks));};
  auto psd=[&](const Eigen::MatrixXd& P){
    Eigen::SelfAdjointEigenSolver<Eigen::MatrixXd> solver(P);
    require(solver.info()==Eigen::Success);minimumEigenvalue=std::min(minimumEigenvalue,solver.eigenvalues().minCoeff());
    require(solver.eigenvalues().minCoeff()>=-1e-9);require((P-P.transpose()).norm()<1e-9);
  };
  whuga::uv::begin_frame(640,360,300,300,319.5,179.5,.03,-.02);
  const auto camera=whuga::uv::context;
  whuga::uvjoint::Config joint;joint.joint=true;
  Eigen::VectorXd x(11);x<<5,.2,.3,-.1,-.15,0,-.6,.7,.24,.03,.02;
  Eigen::MatrixXd B(11,11);for(int i=0;i<11;i++)for(int j=0;j<11;j++)B(i,j)=std::sin(.17+i*.31+j*.23)*.02;
  const Eigen::MatrixXd P=B*B.transpose()+Eigen::MatrixXd::Identity(11,11)*.01;
  auto make=[&](const Eigen::VectorXd& state,int id){
    const auto p=whuga::uv::project(state,id,4,.1463,.103664,camera);require(p.valid);
    return whuga::uvjoint::Observation{p.pixels,.1463,.103664};
  };
  auto a=make(x,0),b=make(x,1);a.pixels[0]+=.03;b.pixels[3]-=.02;
  const auto solo=whuga::uvjoint::observe(x,P,{a},4,camera,.75,26.125,40,joint);
  const auto projection=whuga::uv::project(x,0,4,a.width,a.height,camera);
  const auto innovation=whuga::uv::innovation(a.pixels,projection,P,.75);
  const auto original=whuga::uv::correct(x,P,projection,innovation,.75);
  require(solo.valid&&original.valid);require(solo.matches.size()==1&&solo.matches[0].id==0);
  require((solo.update.x-original.x).norm()<1e-10);require((solo.update.P-original.P).norm()<1e-10);psd(solo.update.P);

  const auto pair=whuga::uvjoint::observe(x,P,{a,b},4,camera,.75,26.125,40,joint);
  const auto reverse=whuga::uvjoint::observe(x,P,{b,a},4,camera,.75,26.125,40,joint);
  require(pair.valid&&reverse.valid);require(pair.matches.size()==2&&pair.matches[0].id==0&&pair.matches[1].id==1);
  require(pair.diagnostic.dimensions==16&&pair.diagnostic.uniquePixels==8&&pair.diagnostic.jointUpdates==1);
  require((pair.update.x-reverse.update.x).norm()==0);require((pair.update.P-reverse.update.P).norm()==0);psd(pair.update.P);
  const auto duplicate=whuga::uvjoint::observe(x,P,{b,a,a},4,camera,.75,26.125,40,joint);
  require(duplicate.valid&&duplicate.diagnostic.duplicates==1);require(duplicate.diagnostic.dimensions==16);
  require((duplicate.update.P-pair.update.P).norm()==0);require((duplicate.update.x-pair.update.x).norm()==0);
  // Same-class vehicle negative control. The algorithm receives only pixels:
  // a far-away second vehicle is rejected by the current vehicle's innovation
  // gate; a near-identical vehicle remains intrinsically ambiguous (no true-ID
  // claim). This is not a multi-vehicle tracker.
  auto otherState=x;otherState[2]+=6.;auto farVehicle=make(otherState,0);
  const auto clutter=whuga::uvjoint::observe(x,P,{farVehicle,b,a},4,camera,.75,26.125,40,joint);
  require(clutter.valid&&clutter.diagnostic.assignedBoards==2);require(clutter.diagnostic.rejected>0);
  require((clutter.update.x-pair.update.x).norm()==0);require((clutter.update.P-pair.update.P).norm()==0);
  auto disguised=a;disguised.pixels.array()+=.001;
  const auto ambiguousVehicle=whuga::uvjoint::observe(x,P,{disguised},4,camera,.75,26.125,40,joint);
  require(ambiguousVehicle.valid); // expected ambiguity, not a safe-ID guarantee
  auto conflicting=a;conflicting.width*=1.2;
  const auto ambiguous=whuga::uvjoint::observe(x,P,{a,conflicting,b},4,camera,.75,26.125,40,joint);
  require(ambiguous.valid&&ambiguous.diagnostic.ambiguousDuplicates==2&&ambiguous.diagnostic.assignedBoards==1);
  auto sharedPixel=b;sharedPixel.pixels.segment<2>(0)=a.pixels.segment<2>(0);
  const auto deDup=whuga::uvjoint::observe(x,P,{a,sharedPixel},4,camera,.75,1e8,1e4,joint);
  require(deDup.valid&&deDup.diagnostic.assignedBoards==2);require(deDup.diagnostic.dimensions==14&&deDup.diagnostic.uniquePixels==7);

  // Stack Jacobians by inferred ID and compare central differences, including
  // alternate radius/height columns. Association is not supplied by an engine.
  for(int j=0;j<11;j++){
    auto plus=x,minus=x;plus[j]+=1e-6;minus[j]-=1e-6;
    Eigen::VectorXd pp(16),pm(16);
    for(int i=0;i<2;i++){
      const auto hp=whuga::uv::project(plus,pair.matches[i].id,4,a.width,a.height,camera);
      const auto hm=whuga::uv::project(minus,pair.matches[i].id,4,a.width,a.height,camera);
      require(hp.valid&&hm.valid);pp.segment<8>(8*i)=hp.pixels;pm.segment<8>(8*i)=hm.pixels;
    }
    const double error=((pp-pm)/(2e-6)-pair.H.col(j)).cwiseAbs().maxCoeff();jacobianWorst=std::max(jacobianWorst,error);require(error<2e-6);
  }

  auto correlated=joint;correlated.sharedPoseRadians=.05*whuga::uv::pi/180.;correlated.sharedFocalRelative=.001;correlated.sharedPrincipalPixels=.1;
  const auto shared=whuga::uvjoint::observe(x,P,{b,a},4,camera,.75,26.125,40,correlated);
  require(shared.valid);psd(shared.R);psd(shared.update.P);psd((shared.R-pair.R).eval());
  require(shared.R.block(0,8,8,8).norm()>0);
  auto distortedCamera=camera;distortedCamera.hasDistortion=true;distortedCamera.distortion[0]=.01;
  require(!whuga::uvjoint::observe(x,P,{a},4,distortedCamera,.75,26.125,40,correlated).valid);
  // Independently rotate a camera ray; do not numerically differentiate the
  // same analytic shared_jacobian expression.
  for(int k=0;k<4;k++){
    const double u=projection.pixels[2*k],v=projection.pixels[2*k+1];
    const Eigen::Vector3d ray((u-camera.cx)/camera.fx,(v-camera.cy)/camera.fy,1);
    const auto G=whuga::uvjoint::shared_jacobian(u,v,camera);
    for(int axis=0;axis<3;axis++){
      const Eigen::Vector3d direction=Eigen::Vector3d::Unit(axis);
      const Eigen::Vector3d plus=Eigen::AngleAxisd(1e-6,direction)*ray,minus=Eigen::AngleAxisd(-1e-6,direction)*ray;
      const Eigen::Vector2d pp(camera.cx+camera.fx*plus.x()/plus.z(),camera.cy+camera.fy*plus.y()/plus.z());
      const Eigen::Vector2d pm(camera.cx+camera.fx*minus.x()/minus.z(),camera.cy+camera.fy*minus.y()/minus.z());
      const double error=((pp-pm)/(2e-6)-G.col(axis)).cwiseAbs().maxCoeff();sharedJacobianWorst=std::max(sharedJacobianWorst,error);require(error<2e-6);
    }
  }

  // Schmidt: geometry means and Pgg remain the prior; cross-covariance is kept
  // and updated. Its covariance cannot be more optimistic than full EKF here.
  auto protectedConfig=joint;protectedConfig.schmidt=true;
  const auto protectedSingle=whuga::uvjoint::observe(x,P,{a},4,camera,.75,26.125,40,protectedConfig);
  require(protectedSingle.valid&&protectedSingle.schmidtApplied);require(protectedSingle.diagnostic.independentGeometryRank<3);
  require((protectedSingle.update.x.segment(8,3)-x.segment(8,3)).norm()==0);
  require((protectedSingle.update.P.block(8,8,3,3)-P.block(8,8,3,3)).norm()<1e-13);
  require((protectedSingle.update.P.block(0,8,8,3)-P.block(0,8,8,3)).norm()>1e-10);
  psd(protectedSingle.update.P);psd((protectedSingle.update.P-solo.update.P).eval());
  const auto protectedPair=whuga::uvjoint::observe(x,P,{a,b},4,camera,.75,26.125,40,protectedConfig);
  require(protectedPair.valid&&!protectedPair.schmidtApplied);require((protectedPair.update.P-pair.update.P).norm()==0);
  auto zPrior=x;auto pPrior=P;
  for(int i=0;i<10;i++){
    const auto updated=whuga::uvjoint::observe(zPrior,pPrior,{a},4,camera,.75,26.125,40,protectedConfig);
    require(updated.valid&&updated.schmidtApplied);zPrior=updated.update.x;pPrior=updated.update.P;
    require((zPrior.segment(8,3)-x.segment(8,3)).norm()==0);require((pPrior.block(8,8,3,3)-P.block(8,8,3,3)).norm()<1e-12);psd(pPrior);
  }
  auto invalid=a;invalid.pixels.setConstant(1);require(!whuga::uvjoint::observe(x,P,{invalid},4,camera,.75,26.125,40,joint).valid);
  require(!whuga::uvjoint::observe(x,P,{},4,camera,.75,26.125,40,joint).valid);
  require(!whuga::uvjoint::observe(x,P,{a},5,camera,.75,26.125,40,joint).valid);
  require(!whuga::uvjoint::observe(x,P,{a},4,camera,0,26.125,40,joint).valid);
  require(!whuga::uvjoint::observe(x,P,{a},4,camera,.75,std::numeric_limits<double>::quiet_NaN(),40,joint).valid);
  auto bad=correlated;bad.sharedPoseRadians=-1;require(!whuga::uvjoint::valid_config(bad));
  std::cout<<"{\"test\":\"UV-joint-Schmidt-model\",\"passed\":true,\"checks\":"<<checks
    <<",\"maxStackJacobianAbsoluteError\":"<<jacobianWorst<<",\"maxSharedRotationJacobianAbsoluteError\":"<<sharedJacobianWorst
    <<",\"minimumTestedEigenvalue\":"<<minimumEigenvalue
    <<",\"scope\":\"numeric/PSD/association/ordering/duplicate/degenerate tests only; zero projectile emissions\"}\n";
}
