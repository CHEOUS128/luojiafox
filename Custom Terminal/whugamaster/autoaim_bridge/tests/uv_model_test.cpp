#include "game_uv_research.hpp"
#include <iostream>
#include <stdexcept>
int main(){
  int checks=0;double worst=0,projectionWorst=0;
  auto require=[&](bool v){++checks;if(!v)throw std::runtime_error("UV model assertion failed");};
  for(double cameraYaw:{-.3,0.,.3})for(double cameraPitch:{-.1,0.,.1})
  for(double distance:{3.,5.,8.})for(double angle:{-.5,0.,.5})for(int count:{2,3,4})for(double tilt:{-15.,0.,15.}){
    whuga::uv::begin_frame(640,360,300,300,319.5,179.5,cameraYaw,cameraPitch);
    whuga::uv::context.boardPitchRadians=tilt*whuga::uv::pi/180.;
    Eigen::VectorXd x(11);x<<distance,.2,.4,-.1,-.15,0,angle,.7,.25,.03,.02;
    const auto c=whuga::uv::context;
    const auto h=whuga::uv::project(x,0,count,.1463,.103664,c);require(h.valid);
    // Independent renderer-coordinate projection, not a call to project().
    for(int k=0;k<4;++k){const int rs[4]={1,-1,-1,1},us[4]={1,1,-1,-1};const double s=rs[k]*.1463/2;
      const double u0=us[k]*.103664/2.,sp0=std::sin(tilt*whuga::uv::pi/180.),cp0=std::cos(tilt*whuga::uv::pi/180.);
      const double ax=x[0]-x[8]*std::cos(angle)-std::sin(angle)*s+std::cos(angle)*sp0*u0;
      const double ay=x[2]-x[8]*std::sin(angle)+std::cos(angle)*s+std::sin(angle)*sp0*u0;
      const double az=x[4]+cp0*u0;
      const double gx=ax,gy=az,gz=-ay,cy=std::cos(cameraYaw),sy=std::sin(cameraYaw),cp=std::cos(cameraPitch),sp=std::sin(cameraPitch);
      const double f=gx*cy+gz*sy,dep=f*cp+gy*sp;
      const double u=319.5+300*(gz*cy-gx*sy)/dep,v=179.5-300*(gy*cp-f*sp)/dep;
      projectionWorst=std::max(projectionWorst,std::max(std::abs(u-h.pixels[2*k]),std::abs(v-h.pixels[2*k+1])));
    }
    for(int j=0;j<11;++j){auto a=x,b=x;const double eps=1e-6;a[j]+=eps;b[j]-=eps;
      const auto pa=whuga::uv::project(a,0,count,.1463,.103664,c),pb=whuga::uv::project(b,0,count,.1463,.103664,c);
      require(pa.valid&&pb.valid);const auto numeric=(pa.pixels-pb.pixels)/(2*eps);
      const double error=(numeric-h.H.col(j)).cwiseAbs().maxCoeff();worst=std::max(worst,error);require(error<2e-6);
    }
    const Eigen::MatrixXd P=Eigen::MatrixXd::Identity(11,11)*.02;
    auto z=h.pixels;z[0]+=.5;z[3]-=.3;
    const auto v=whuga::uv::innovation(z,h,P,.75);require(v.valid);
    const auto updated=whuga::uv::correct(x,P,h,v,.75);require(updated.valid);
    require((updated.P-updated.P.transpose()).norm()<1e-10);
    Eigen::SelfAdjointEigenSolver<Eigen::MatrixXd> eigen(updated.P);require(eigen.eigenvalues().minCoeff()>-1e-10);
  }
  // Alternate radius/height columns must be exercised independently of id 0.
  whuga::uv::begin_frame(640,360,300,300,319.5,179.5,0,0);
  for(int id:{1,3}){
    Eigen::VectorXd x(11);x<<5,0,0,0,-.15,0,-id*whuga::uv::pi/2+.2,0,.25,.03,.02;
    const auto h=whuga::uv::project(x,id,4,.1463,.103664,whuga::uv::context);require(h.valid);
    for(int j:{6,8,9,10}){auto a=x,b=x;a[j]+=1e-6;b[j]-=1e-6;const auto ap=whuga::uv::project(a,id,4,.1463,.103664,whuga::uv::context),bp=whuga::uv::project(b,id,4,.1463,.103664,whuga::uv::context);const double e=((ap.pixels-bp.pixels)/(2e-6)-h.H.col(j)).cwiseAbs().maxCoeff();worst=std::max(worst,e);require(e<2e-6);}
  }
  Eigen::VectorXd invalid=Eigen::VectorXd::Zero(11);invalid[0]=-.5;invalid[8]=.2;
  require(!whuga::uv::project(invalid,0,4,.1,.1,whuga::uv::context).valid);
  invalid[0]=5;invalid[8]=.2;invalid[6]=whuga::uv::pi;
  require(!whuga::uv::project(invalid,0,4,.1,.1,whuga::uv::context).valid);
  require(projectionWorst<1e-10);
  std::cout<<"{\"test\":\"UV-pixel-model\",\"passed\":true,\"checks\":"<<checks<<",\"maxJacobianAbsoluteError\":"<<worst<<",\"maxIndependentProjectionPixelError\":"<<projectionWorst<<"}\n";
}
