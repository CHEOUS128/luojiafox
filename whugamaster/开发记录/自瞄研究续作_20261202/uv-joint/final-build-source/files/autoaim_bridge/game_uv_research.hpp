#pragma once
// Four-corner pixel observation of the same eleven-state vehicle model.
// No platform world translation, hidden plate identity or future sample enters.
#include <Eigen/Dense>
#include <Eigen/Geometry>
#include <algorithm>
#include <cmath>
#include <limits>
#include <array>
#include <stdexcept>
namespace whuga::uv {
using Pixels = Eigen::Matrix<double,8,1>;
using Jacobian = Eigen::Matrix<double,8,11>;
inline constexpr double pi = 3.14159265358979323846;
struct Config { bool enabled=false; double sigmaPixels=.75; double gateNis=26.125; double maxRmsPixels=40.; };
struct Context {
  double width=0,height=0,fx=0,fy=0,cx=0,cy=0;
  // Static public geometry, selected from the original configuration/category.
  // The game adapter sets 0; no opponent engine pose is supplied.
  double boardPitchRadians=0;
  Eigen::Matrix3d worldToCamera=Eigen::Matrix3d::Identity();
  // Optional original-entry calibration. This optical-centre offset is derived
  // solely from fixed installation t and the existing capture attitude; it is
  // not a vehicle/map position or a new ego-motion observation.
  bool calibratedFixedExtrinsics=false,hasDistortion=false;
  Eigen::Vector3d cameraOriginInReference=Eigen::Vector3d::Zero();
  std::array<double,5> distortion{{0,0,0,0,0}}; // k1,k2,p1,p2,k3.
};
struct Stats {
  int pnpCalls=0,associations=0,rejected=0,updates=0;
  double lastNis=-1,lastRmsPixels=-1;
  int selectedEstimatedBoard=-1;
};
inline thread_local Config config;
inline thread_local Context context;
inline thread_local Stats stats;
inline bool valid_config() { return std::isfinite(config.sigmaPixels)&&config.sigmaPixels>=.05&&config.sigmaPixels<=10.&&
  std::isfinite(config.gateNis)&&config.gateNis>=1.&&config.gateNis<=100.&&
  std::isfinite(config.maxRmsPixels)&&config.maxRmsPixels>=1.&&config.maxRmsPixels<=200.; }
inline void begin_frame(double width,double height,double fx,double fy,double cx,double cy,double yaw,double pitch) {
  context={}; stats={}; context.width=width;context.height=height;context.fx=fx;context.fy=fy;context.cx=cx;context.cy=cy;
  const Eigen::Matrix3d cameraToGimbal=(Eigen::Matrix3d()<<0,0,1,-1,0,0,0,-1,0).finished();
  const Eigen::Matrix3d gimbalToWorld=(Eigen::AngleAxisd(-yaw,Eigen::Vector3d::UnitZ())*
    Eigen::AngleAxisd(-pitch,Eigen::Vector3d::UnitY())).toRotationMatrix();
  context.worldToCamera=cameraToGimbal.transpose()*gimbalToWorld.transpose();
}
inline bool valid_rotation(const Eigen::Matrix3d& rotation) {
  return rotation.allFinite()&&(rotation.transpose()*rotation-Eigen::Matrix3d::Identity()).norm()<1e-6&&
    std::abs(rotation.determinant()-1)<1e-6;
}
inline Context calibrated_context(double width,double height,double fx,double fy,double cx,double cy,
    const Eigen::Matrix3d& cameraToGimbal,const Eigen::Vector3d& fixedCameraOffset,
    const Eigen::Matrix3d& gimbalToReference,double boardPitch,
    const std::array<double,5>& distortion={{0,0,0,0,0}}) {
  if(!valid_rotation(cameraToGimbal)||!valid_rotation(gimbalToReference)||!fixedCameraOffset.allFinite()||
     !std::isfinite(boardPitch)||std::abs(boardPitch)>pi/2||!std::isfinite(width)||!std::isfinite(height)||width<=0||height<=0||
     !std::isfinite(fx)||!std::isfinite(fy)||fx<=0||fy<=0||!std::isfinite(cx)||!std::isfinite(cy))
    throw std::invalid_argument("Invalid public camera calibration");
  Context result;result.width=width;result.height=height;result.fx=fx;result.fy=fy;result.cx=cx;result.cy=cy;
  result.boardPitchRadians=boardPitch;result.worldToCamera=cameraToGimbal.transpose()*gimbalToReference.transpose();
  result.cameraOriginInReference=gimbalToReference*fixedCameraOffset;result.calibratedFixedExtrinsics=true;
  result.distortion=distortion;
  for(double value:distortion){if(!std::isfinite(value))throw std::invalid_argument("Invalid public distortion");result.hasDistortion|=value!=0.;}
  return result;
}
inline Context context_from_capture_attitude(double width,double height,double fx,double fy,double cx,double cy,
    const Eigen::Matrix3d& cameraToGimbal,const Eigen::Vector3d& fixedCameraOffset,
    const Eigen::Matrix3d& gimbalToImuBody,const Eigen::Quaterniond& captureImuBodyToReference,
    double boardPitch,const std::array<double,5>& distortion={{0,0,0,0,0}}) {
  if(!valid_rotation(gimbalToImuBody)||!captureImuBodyToReference.coeffs().allFinite()||
     std::abs(captureImuBodyToReference.norm()-1)>1e-6)
    throw std::invalid_argument("Invalid existing capture attitude");
  // Exactly the original Solver::set_R_gimbal2world convention.
  const Eigen::Matrix3d gimbalToReference=gimbalToImuBody.transpose()*captureImuBodyToReference.toRotationMatrix()*gimbalToImuBody;
  return calibrated_context(width,height,fx,fy,cx,cy,cameraToGimbal,fixedCameraOffset,gimbalToReference,boardPitch,distortion);
}
struct Projection { bool valid=false; Pixels pixels=Pixels::Zero(); Jacobian H=Jacobian::Zero(); };
inline Projection project(const Eigen::VectorXd& x,int id,int count,double width,double height,const Context& c) {
  Projection out;
  if(x.size()!=11||!x.allFinite()||id<0||id>=count||count<1||width<=0||height<=0||c.fx<=0||c.fy<=0)return out;
  const bool alternate=count==4&&(id%2==1);
  const double a=x[6]+id*2*pi/count,co=std::cos(a),si=std::sin(a),r=x[8]+(alternate?x[9]:0.);
  const Eigen::Vector3d centre(x[0]-r*co,x[2]-r*si,x[4]+(alternate?x[10]:0.));
  if(!std::isfinite(c.boardPitchRadians)||std::abs(c.boardPitchRadians)>pi/2)return out;
  const double sp=std::sin(c.boardPitchRadians),cp=std::cos(c.boardPitchRadians);
  // Keep the game's established zero-pitch/zero-offset arithmetic path exactly.
  if(!c.calibratedFixedExtrinsics&&c.boardPitchRadians==0) {
    if(co*centre.x()+si*centre.y()<=0)return out;
  } else {
    const Eigen::Vector3d inward(co*cp,si*cp,-sp);
    if(inward.dot(centre-c.cameraOriginInReference)<=0)return out;
  }
  const int side[4]={1,-1,-1,1},up[4]={1,1,-1,-1};
  for(int i=0;i<4;++i) {
    const double s=side[i]*width/2.,u=up[i]*height/2.;
    const Eigen::Vector3d p=centre+Eigen::Vector3d(-si*s+co*sp*u,co*s+si*sp*u,cp*u);
    const Eigen::Vector3d q=c.calibratedFixedExtrinsics?Eigen::Vector3d(c.worldToCamera*(p-c.cameraOriginInReference)):Eigen::Vector3d(c.worldToCamera*p);
    if(!q.allFinite()||q.z()<=.035)return out;
    if(!c.hasDistortion) {
      out.pixels[2*i]=c.cx+c.fx*q.x()/q.z();out.pixels[2*i+1]=c.cy+c.fy*q.y()/q.z();
    } else {
      const double nx=q.x()/q.z(),ny=q.y()/q.z(),r2=nx*nx+ny*ny;
      const auto& d=c.distortion;const double radial=1+d[0]*r2+d[1]*r2*r2+d[4]*r2*r2*r2;
      out.pixels[2*i]=c.cx+c.fx*(nx*radial+2*d[2]*nx*ny+d[3]*(r2+2*nx*nx));
      out.pixels[2*i+1]=c.cy+c.fy*(ny*radial+d[2]*(r2+2*ny*ny)+2*d[3]*nx*ny);
    }
    Eigen::Matrix<double,3,11> J=Eigen::Matrix<double,3,11>::Zero();
    J(0,0)=1;J(1,2)=1;J(2,4)=1;
    J(0,6)=r*si-co*s-si*sp*u;J(1,6)=-r*co-si*s+co*sp*u;
    J(0,8)=-co;J(1,8)=-si;
    if(alternate){J(0,9)=-co;J(1,9)=-si;J(2,10)=1;}
    Eigen::Matrix<double,2,3> D;
    if(!c.hasDistortion) {
      D<<c.fx/q.z(),0,-c.fx*q.x()/(q.z()*q.z()),0,c.fy/q.z(),-c.fy*q.y()/(q.z()*q.z());
    } else {
      const double nx=q.x()/q.z(),ny=q.y()/q.z(),r2=nx*nx+ny*ny;
      const auto& d=c.distortion;const double radial=1+d[0]*r2+d[1]*r2*r2+d[4]*r2*r2*r2;
      const double dr=2*(d[0]+2*d[1]*r2+3*d[4]*r2*r2),dx=nx*dr,dy=ny*dr;
      Eigen::Matrix2d distortionJacobian;
      distortionJacobian<<radial+nx*dx+2*d[2]*ny+6*d[3]*nx,nx*dy+2*d[2]*nx+2*d[3]*ny,
        ny*dx+2*d[2]*nx+2*d[3]*ny,radial+ny*dy+6*d[2]*ny+2*d[3]*nx;
      Eigen::Matrix<double,2,3> normalized;
      normalized<<1/q.z(),0,-q.x()/(q.z()*q.z()),0,1/q.z(),-q.y()/(q.z()*q.z());
      D=Eigen::Vector2d(c.fx,c.fy).asDiagonal()*distortionJacobian*normalized;
    }
    out.H.template block<2,11>(2*i,0)=D*c.worldToCamera*J;
  }
  out.valid=out.pixels.allFinite()&&out.H.allFinite();return out;
}
struct Innovation { bool valid=false; double nis=0,rmsPixels=0; Pixels residual=Pixels::Zero(); Eigen::Matrix<double,8,8> S; };
inline Innovation innovation(const Pixels& z,const Projection& h,const Eigen::MatrixXd& P,double sigma) {
  Innovation out;
  if(!h.valid||P.rows()!=11||P.cols()!=11||!P.allFinite()||!z.allFinite()||!std::isfinite(sigma)||sigma<=0)return out;
  out.residual=z-h.pixels;out.rmsPixels=out.residual.norm()/std::sqrt(8.);
  out.S=h.H*P*h.H.transpose()+Eigen::Matrix<double,8,8>::Identity()*(sigma*sigma);
  const auto ldlt=out.S.ldlt();
  if(ldlt.info()!=Eigen::Success||!ldlt.isPositive())return out;
  out.nis=out.residual.dot(ldlt.solve(out.residual));out.valid=std::isfinite(out.nis)&&out.nis>=0;return out;
}
struct Update { bool valid=false; Eigen::VectorXd x;Eigen::MatrixXd P; };
inline Update correct(const Eigen::VectorXd& x,const Eigen::MatrixXd& P,const Projection& h,const Innovation& v,double sigma) {
  Update out;
  if(!v.valid)return out;
  const Eigen::Matrix<double,11,8> K=P*h.H.transpose()*v.S.ldlt().solve(Eigen::Matrix<double,8,8>::Identity());
  out.x=x+K*v.residual;out.x[6]=std::atan2(std::sin(out.x[6]),std::cos(out.x[6]));
  const Eigen::Matrix<double,11,11> A=Eigen::Matrix<double,11,11>::Identity()-K*h.H;
  out.P=A*P*A.transpose()+K*(sigma*sigma)*K.transpose();out.P=(out.P+out.P.transpose()).eval()/2.;
  out.valid=out.x.allFinite()&&out.P.allFinite()&&(out.P.diagonal().array()>=-1e-10).all();return out;
}
}
