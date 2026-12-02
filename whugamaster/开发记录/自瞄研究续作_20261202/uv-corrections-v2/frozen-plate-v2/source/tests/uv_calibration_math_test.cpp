#include "game_uv_research.hpp"
#define whuga frozen_whuga
#include "../../开发记录/自瞄研究续作_20261202/uv-joint/frozen-source/game_uv_research.hpp"
#undef whuga
#include <opencv2/calib3d.hpp>
#include <fstream>
#include <sstream>
#include <iostream>
#include <cstring>
#include <iomanip>

std::vector<double> flat_list(const std::string& file,const std::string& key,int expected) {
  std::ifstream input(file);if(!input)throw std::runtime_error("cannot read public calibration YAML");
  std::string line;while(std::getline(input,line))if(line.rfind(key+":",0)==0) {
    const auto first=line.find('['),last=line.find(']');if(first==std::string::npos||last==std::string::npos)break;
    auto text=line.substr(first+1,last-first-1);for(auto& c:text)if(c==',')c=' ';
    std::istringstream stream(text);std::vector<double> values;double value;
    while(stream>>value)values.push_back(value);
    if(values.size()!=expected)throw std::runtime_error("public numeric YAML list changed: "+key);return values;
  }
  throw std::runtime_error("missing public numeric YAML list: "+key);
}
Eigen::Matrix3d matrix(const std::vector<double>& data){Eigen::Matrix3d out;for(int r=0;r<3;r++)for(int c=0;c<3;c++)out(r,c)=data.at(3*r+c);return out;}
// Independent reference: original Solver's camera transform, an armor rigid
// transform, then OpenCV's own Rodrigues/projectPoints with public distortion.
whuga::uv::Pixels reference(const Eigen::VectorXd& x,int id,int count,double width,double height,
    const Eigen::Matrix3d& Rcg,const Eigen::Vector3d& tcg,const Eigen::Matrix3d& Rgr,
    const std::vector<double>& K,const std::array<double,5>& distortion,double pitch) {
  const double angle=x[6]+id*2*whuga::uv::pi/count,r=x[8]+(count==4&&id%2?x[9]:0);
  const Eigen::Vector3d centre(x[0]-r*std::cos(angle),x[2]-r*std::sin(angle),x[4]+(count==4&&id%2?x[10]:0));
  const Eigen::Matrix3d Rar=(Eigen::AngleAxisd(angle,Eigen::Vector3d::UnitZ())*Eigen::AngleAxisd(pitch,Eigen::Vector3d::UnitY())).toRotationMatrix();
  const Eigen::Matrix3d Rac=Rcg.transpose()*Rgr.transpose()*Rar;
  const Eigen::Vector3d tac=Rcg.transpose()*(Rgr.transpose()*centre-tcg);
  cv::Mat rotation(3,3,CV_64F),intrinsic(3,3,CV_64F),dist(1,5,CV_64F),rvec;
  for(int a=0;a<3;a++)for(int b=0;b<3;b++){rotation.at<double>(a,b)=Rac(a,b);intrinsic.at<double>(a,b)=K.at(3*a+b);}
  for(int a=0;a<5;a++)dist.at<double>(a)=distortion[a];cv::Rodrigues(rotation,rvec);
  const std::vector<cv::Point3d> object{{0,width/2,height/2},{0,-width/2,height/2},{0,-width/2,-height/2},{0,width/2,-height/2}};
  std::vector<cv::Point2d> pixels;cv::projectPoints(object,rvec,cv::Vec3d(tac[0],tac[1],tac[2]),intrinsic,dist,pixels);
  whuga::uv::Pixels out;for(int a=0;a<4;a++){out[2*a]=pixels[a].x;out[2*a+1]=pixels[a].y;}return out;
}
int main(int argc,char** argv) {
  if(argc!=2)throw std::runtime_error("pass standard3.yaml public configuration path");
  int checks=0,legacyCases=0,calibratedCases=0;
  double projectionWorst=0,jacobianWorst=0;
  auto require=[&](bool value){checks++;if(!value)throw std::runtime_error("UV calibration mathematical assertion failed");};
  const auto K=flat_list(argv[1],"camera_matrix",9),D=flat_list(argv[1],"distort_coeffs",5);
  const auto Rcg=matrix(flat_list(argv[1],"R_camera2gimbal",9)),Rgb=matrix(flat_list(argv[1],"R_gimbal2imubody",9));
  const auto t=flat_list(argv[1],"t_camera2gimbal",3);const Eigen::Vector3d tcg(t[0],t[1],t[2]);
  std::array<double,5> distortion;std::copy(D.begin(),D.end(),distortion.begin());
  // Compare directly with frozen pre-change code, including every H entry.
  for(double yaw:{-.3,0.,.3})for(double pitch:{-.1,0.,.1})for(double distance:{3.,5.,8.})for(int count:{2,3,4})for(int id=0;id<count;id++) {
    Eigen::VectorXd x(11);x<<distance,.2,.3,-.1,-.15,0,.2-id*2*whuga::uv::pi/count,.7,.25,.03,.02;
    whuga::uv::begin_frame(640,360,300,300,319.5,179.5,yaw,pitch);
    frozen_whuga::uv::begin_frame(640,360,300,300,319.5,179.5,yaw,pitch);
    const auto a=whuga::uv::project(x,id,count,.1463,.103664,whuga::uv::context);
    const auto b=frozen_whuga::uv::project(x,id,count,.1463,.103664,frozen_whuga::uv::context);
    require(a.valid==b.valid);require(std::memcmp(a.pixels.data(),b.pixels.data(),sizeof(double)*8)==0);
    require(std::memcmp(a.H.data(),b.H.data(),sizeof(double)*8*11)==0);legacyCases++;
  }
  for(int calibration=0;calibration<2;calibration++)for(double yaw:{-.3,0.,.3})for(double pitch:{-.1,0.,.1})
  for(double boardPitch:{-whuga::uv::pi/12,0.,whuga::uv::pi/12})for(double distance:{3.,5.,8.})for(double face:{-.4,0.,.4})for(int count:{2,3,4}) {
    const Eigen::Matrix3d bodyToReference=(Eigen::AngleAxisd(-yaw,Eigen::Vector3d::UnitZ())*Eigen::AngleAxisd(-pitch,Eigen::Vector3d::UnitY())).toRotationMatrix();
    const Eigen::Matrix3d Rgr=Rgb.transpose()*bodyToReference*Rgb;
    const auto context=whuga::uv::context_from_capture_attitude(1280,1024,K[0],K[4],K[2],K[5],
      Rcg,calibration?tcg:Eigen::Vector3d::Zero(),Rgb,Eigen::Quaterniond(bodyToReference),boardPitch,calibration?distortion:std::array<double,5>{{0,0,0,0,0}});
    const auto offset=calibration?tcg:Eigen::Vector3d::Zero();const auto lens=calibration?distortion:std::array<double,5>{{0,0,0,0,0}};
    const int id=count==4?1:0;
    Eigen::VectorXd x(11);x<<distance,.2,.4,-.1,-.15,0,face-id*2*whuga::uv::pi/count,.7,.25,.03,.02;
    const auto a=whuga::uv::project(x,id,count,.1463,.103664,context);require(a.valid);
    const auto b=reference(x,id,count,.1463,.103664,Rcg,offset,Rgr,K,lens,boardPitch);
    projectionWorst=std::max(projectionWorst,(a.pixels-b).cwiseAbs().maxCoeff());
    for(int j=0;j<11;j++) {
      auto plus=x,minus=x;const double step=1e-6;plus[j]+=step;minus[j]-=step;
      const whuga::uv::Pixels numeric=(reference(plus,id,count,.1463,.103664,Rcg,offset,Rgr,K,lens,boardPitch)-
        reference(minus,id,count,.1463,.103664,Rcg,offset,Rgr,K,lens,boardPitch))/(2*step);
      const double error=(numeric-a.H.col(j)).cwiseAbs().maxCoeff();jacobianWorst=std::max(jacobianWorst,error);require(error<2e-5);
    }
    require((context.cameraOriginInReference-Rgr*offset).norm()<1e-12);calibratedCases++;
  }
  // Full normal, rather than XY-only facing, matters for public board tilt.
  const Eigen::Matrix3d ideal=(Eigen::Matrix3d()<<0,0,1,-1,0,0,0,-1,0).finished();
  for(double boardPitch:{-whuga::uv::pi/12,whuga::uv::pi/12}) {
    auto context=whuga::uv::calibrated_context(640,360,300,300,319.5,179.5,ideal,Eigen::Vector3d::Zero(),Eigen::Matrix3d::Identity(),boardPitch);
    Eigen::VectorXd x=Eigen::VectorXd::Zero(11);x[0]=.35;x[8]=.25;x[4]=boardPitch>0?2:-2;
    require(!whuga::uv::project(x,0,4,.1463,.103664,context).valid);
  }
  auto offsetContext=whuga::uv::calibrated_context(640,360,300,300,319.5,179.5,ideal,Eigen::Vector3d(.3,.5,0),Eigen::Matrix3d::Identity(),0);
  Eigen::VectorXd edge=Eigen::VectorXd::Zero(11);edge[0]=1;edge[2]=.35;edge[6]=whuga::uv::pi/2;edge[8]=.25;
  require(!whuga::uv::project(edge,0,4,.1463,.103664,offsetContext).valid);
  bool invalid=false;try{whuga::uv::calibrated_context(640,360,300,300,319.5,179.5,Eigen::Matrix3d::Zero(),tcg,Eigen::Matrix3d::Identity(),0);}catch(const std::invalid_argument&){invalid=true;}require(invalid);
  require(projectionWorst<1e-8);require(jacobianWorst<2e-5);
  std::cout<<std::setprecision(16)<<"{\"test\":\"uv-public-calibration-math\",\"passed\":true,\"checks\":"<<checks
    <<",\"legacyBitExactCases\":"<<legacyCases<<",\"calibratedCases\":"<<calibratedCases
    <<",\"maxOpenCvProjectionErrorPixels\":"<<projectionWorst<<",\"maxIndependentJacobianError\":"<<jacobianWorst
    <<",\"cudaEntryAcceptance\":false,\"newProjectiles\":0}\n";
}
