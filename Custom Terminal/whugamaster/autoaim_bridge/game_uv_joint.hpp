#pragma once
// Research-only: one-to-one pixel association, one stacked correction per frame,
// and optional Schmidt preservation of locally unobservable geometry states.
#include "game_uv_research.hpp"
#include <array>
#include <vector>
#include <optional>
#include <Eigen/QR>
#include <Eigen/SVD>
#include <Eigen/Eigenvalues>

namespace whuga::uvjoint {
struct Config {
  bool joint=false, schmidt=false;
  // Shared errors are optional declared sensor assumptions, not estimated truth.
  // Zero preserves the existing ideal calibration/orientation input assumption.
  double sharedPoseRadians=0, sharedFocalRelative=0, sharedPrincipalPixels=0;
  double weakRelativeThreshold=1e-6;
};
inline thread_local Config config;
struct Stats {
  int inputObservations=0,duplicates=0,ambiguousDuplicates=0,hypotheses=0,rejected=0;
  int assignedBoards=0,usedBoards=0,uniquePixels=0,jointUpdates=0,schmidtUpdates=0;
  int independentGeometryRank=-1,dimensions=0;
  double nis=-1,rmsPixels=-1;
};
inline thread_local Stats stats;
inline void begin_frame(){stats={};}
inline bool valid_config(const Config& c=config){
  return std::isfinite(c.sharedPoseRadians)&&c.sharedPoseRadians>=0&&c.sharedPoseRadians<=.05&&
    std::isfinite(c.sharedFocalRelative)&&c.sharedFocalRelative>=0&&c.sharedFocalRelative<=.05&&
    std::isfinite(c.sharedPrincipalPixels)&&c.sharedPrincipalPixels>=0&&c.sharedPrincipalPixels<=5&&
    std::isfinite(c.weakRelativeThreshold)&&c.weakRelativeThreshold>=1e-10&&c.weakRelativeThreshold<=.01;
}
struct Observation { whuga::uv::Pixels pixels; double width=0,height=0; };
struct Match { Observation observation; int id=-1; whuga::uv::Projection projection; double cost=0; };
struct Result {
  bool valid=false,schmidtApplied=false;
  whuga::uv::Update update;
  std::vector<Match> matches;
  Eigen::MatrixXd H,R,S;
  Eigen::VectorXd residual;
  Stats diagnostic;
};
// Columns: camera-frame small rotation xyz, relative fx/fy error, principal xy.
// For q' = Exp(dtheta) q, these derivatives depend only on predicted pixels.
inline Eigen::Matrix<double,2,7> shared_jacobian(double px,double py,const whuga::uv::Context& c){
  Eigen::Matrix<double,2,7> G=Eigen::Matrix<double,2,7>::Zero();
  const double u=(px-c.cx)/c.fx,v=(py-c.cy)/c.fy;
  G(0,0)=-c.fx*u*v;G(0,1)=c.fx*(1+u*u);G(0,2)=-c.fx*v;
  G(1,0)=-c.fy*(1+v*v);G(1,1)=c.fy*u*v;G(1,2)=c.fy*u;
  G(0,3)=px-c.cx;G(1,4)=py-c.cy;G(0,5)=1;G(1,6)=1;
  return G;
}
inline Eigen::MatrixXd covariance(const Eigen::MatrixXd& G,double sigma,const Config& c){
  Eigen::Matrix<double,7,1> variance;
  variance<<c.sharedPoseRadians*c.sharedPoseRadians,c.sharedPoseRadians*c.sharedPoseRadians,
    c.sharedPoseRadians*c.sharedPoseRadians,c.sharedFocalRelative*c.sharedFocalRelative,
    c.sharedFocalRelative*c.sharedFocalRelative,c.sharedPrincipalPixels*c.sharedPrincipalPixels,
    c.sharedPrincipalPixels*c.sharedPrincipalPixels;
  return Eigen::MatrixXd::Identity(G.rows(),G.rows())*(sigma*sigma)+G*variance.asDiagonal()*G.transpose();
}
inline bool pixel_less(const Observation& a,const Observation& b){
  for(int i=0;i<8;i++){if(a.pixels[i]<b.pixels[i])return true;if(a.pixels[i]>b.pixels[i])return false;}
  if(a.width!=b.width)return a.width<b.width;return a.height<b.height;
}
inline bool usable(const Observation& z){
  if(!z.pixels.allFinite()||!std::isfinite(z.width)||!std::isfinite(z.height)||z.width<=0||z.height<=0)return false;
  for(int i=0;i<4;i++)for(int j=0;j<i;j++)if((z.pixels.segment<2>(i*2)-z.pixels.segment<2>(j*2)).norm()<1e-9)return false;
  return true;
}
inline int bits(int mask){int n=0;while(mask){n+=mask&1;mask>>=1;}return n;}
// Global one-to-one assignment, at most four model IDs. Complexity O(N*2^4*4),
// without fixed engine identity, factorial search, or an object-order tie break.
inline std::vector<Match> associate(const Eigen::VectorXd& x,const Eigen::MatrixXd& P,
    std::vector<Observation> input,int count,const whuga::uv::Context& camera,double sigma,
    double gate,double maxRms,const Config& c,Stats& diagnostic){
  diagnostic.inputObservations=static_cast<int>(input.size());
  input.erase(std::remove_if(input.begin(),input.end(),[](const auto& z){return !usable(z);}),input.end());
  std::sort(input.begin(),input.end(),pixel_less);
  std::vector<Observation> observations;
  for(std::size_t i=0;i<input.size();){
    std::size_t j=i+1;bool conflicting=false;
    while(j<input.size()&&(input[j].pixels-input[i].pixels).cwiseAbs().maxCoeff()<1e-9){
      conflicting|=std::abs(input[j].width-input[i].width)>1e-9||std::abs(input[j].height-input[i].height)>1e-9;j++;
    }
    diagnostic.duplicates+=static_cast<int>(j-i-1);
    // Two size hypotheses on identical measurements are not two observations.
    // This first candidate declines the ambiguous duplicate rather than silently
    // choosing a true size or counting the same pixels twice.
    if(conflicting)diagnostic.ambiguousDuplicates+=static_cast<int>(j-i);
    else observations.push_back(input[i]);
    i=j;
  }
  struct Cell {bool valid=false;double cost=0;std::vector<Match> matches;};
  std::array<Cell,16> dp;dp[0].valid=true;std::optional<Match> singleBest;
  for(const auto& z:observations){
    std::array<Match,4> edges;std::array<bool,4> allowed{};
    for(int id=0;id<count;id++){
      diagnostic.hypotheses++;
      const auto h=whuga::uv::project(x,id,count,z.width,z.height,camera);
      if(!h.valid){diagnostic.rejected++;continue;}
      Eigen::MatrixXd G(8,7);for(int k=0;k<4;k++)G.block<2,7>(2*k,0)=shared_jacobian(h.pixels[2*k],h.pixels[2*k+1],camera);
      const auto R=covariance(G,sigma,c);const Eigen::VectorXd residual=z.pixels-h.pixels;
      const Eigen::MatrixXd S=h.H*P*h.H.transpose()+R;const auto ldlt=S.ldlt();
      if(ldlt.info()!=Eigen::Success||!ldlt.isPositive()){diagnostic.rejected++;continue;}
      const double nis=residual.dot(ldlt.solve(residual)),rms=residual.norm()/std::sqrt(8.);
      if(!std::isfinite(nis)||nis<0||nis>gate||rms>maxRms){diagnostic.rejected++;continue;}
      allowed[id]=true;edges[id]={z,id,h,nis};
      if(!singleBest||nis<singleBest->cost)singleBest=edges[id];
    }
    auto next=dp;
    for(int mask=0;mask<(1<<count);mask++)if(dp[mask].valid)for(int id=0;id<count;id++)if(!(mask&(1<<id))&&allowed[id]){
      const int newMask=mask|(1<<id);const double cost=dp[mask].cost+edges[id].cost;
      if(!next[newMask].valid||cost<next[newMask].cost-1e-12){
        next[newMask]=dp[mask];next[newMask].valid=true;next[newMask].cost=cost;next[newMask].matches.push_back(edges[id]);
      }
    }
    dp=std::move(next);
  }
  int best=0;
  for(int mask=1;mask<(1<<count);mask++)if(dp[mask].valid&&
      (bits(mask)>bits(best)||(bits(mask)==bits(best)&&dp[mask].cost<dp[best].cost-1e-12)))best=mask;
  auto selected=dp[best].matches;
  std::sort(selected.begin(),selected.end(),[](const auto& a,const auto& b){return a.id<b.id;});
  diagnostic.assignedBoards=static_cast<int>(selected.size());
  // C6 alone retains the UV baseline's minimum-cost single measurement. The
  // assignment cardinality only tells whether the frame also supports another
  // independent estimated plate, so joint association is not a hidden C6 change.
  if(!c.joint&&singleBest)return {*singleBest};
  return selected;
}
inline int independent_geometry_rank(const Eigen::MatrixXd& H,const Eigen::MatrixXd& R,double tolerance){
  // Remove instantaneous centre/phase directions. A single plate's radius and
  // height displacements lie in this span; temporal observability is different.
  const auto llt=R.llt();if(llt.info()!=Eigen::Success)return -1;
  Eigen::MatrixXd A(H.rows(),4),B(H.rows(),3);
  const int a[4]={0,2,4,6};for(int i=0;i<4;i++)A.col(i)=H.col(a[i]);
  B=H.block(0,8,H.rows(),3);
  A=llt.matrixL().solve(A).eval();B=llt.matrixL().solve(B).eval();
  const Eigen::MatrixXd projected=(B-A*A.completeOrthogonalDecomposition().solve(B)).eval();
  const Eigen::JacobiSVD<Eigen::MatrixXd> raw(B),rest(projected);
  const double scale=std::max(1e-12,raw.singularValues().size()?raw.singularValues()[0]:0.);
  int rank=0;for(int i=0;i<rest.singularValues().size();i++)if(rest.singularValues()[i]>tolerance*scale)rank++;
  return rank;
}
inline Result observe(const Eigen::VectorXd& x,const Eigen::MatrixXd& P,const std::vector<Observation>& observations,
    int boardCount,const whuga::uv::Context& camera,double sigma,double gate,double maxRms,const Config& c){
  Result out;
  if(!valid_config(c)||boardCount<1||boardCount>4||x.size()!=11||P.rows()!=11||P.cols()!=11||
      !x.allFinite()||!P.allFinite()||!std::isfinite(sigma)||sigma<=0||
      !std::isfinite(gate)||gate<=0||!std::isfinite(maxRms)||maxRms<=0)return out;
  // The analytic optical-ray rotation G is a pinhole derivative. The base
  // projection may support distortion, but that does not validate this nuisance
  // derivative. Decline this unsupported combination instead of wrong R.
  if(camera.hasDistortion&&c.sharedPoseRadians>0)return out;
  auto assigned=associate(x,P,observations,boardCount,camera,sigma,gate,maxRms,c,out.diagnostic);
  if(assigned.empty())return out;
  if(!c.joint){
    const auto best=std::min_element(assigned.begin(),assigned.end(),[](const auto& a,const auto& b){return a.cost<b.cost;});
    out.matches.push_back(*best);
  } else out.matches=std::move(assigned);
  std::vector<Eigen::Vector2d> usedPixels;
  std::vector<Eigen::Matrix<double,2,11>> Hs;
  std::vector<Eigen::Matrix<double,2,7>> Gs;
  std::vector<Eigen::Vector2d> residuals;
  for(const auto& m:out.matches){
    int accepted=0;
    for(int k=0;k<4;k++){
      const Eigen::Vector2d pixel=m.observation.pixels.segment<2>(2*k);
      if(std::any_of(usedPixels.begin(),usedPixels.end(),[&](const auto& q){return (pixel-q).norm()<1e-9;}))continue;
      usedPixels.push_back(pixel);Hs.push_back(m.projection.H.block<2,11>(2*k,0));
      Gs.push_back(shared_jacobian(m.projection.pixels[2*k],m.projection.pixels[2*k+1],camera));
      residuals.push_back(pixel-m.projection.pixels.segment<2>(2*k));accepted++;
    }
    if(accepted)out.diagnostic.usedBoards++;
  }
  const int dimension=static_cast<int>(usedPixels.size())*2;
  if(dimension<2)return out;
  out.H.resize(dimension,11);out.residual.resize(dimension);Eigen::MatrixXd G(dimension,7);
  for(int i=0;i<dimension/2;i++){out.H.block<2,11>(2*i,0)=Hs[i];G.block<2,7>(2*i,0)=Gs[i];out.residual.segment<2>(2*i)=residuals[i];}
  out.R=covariance(G,sigma,c);out.S=out.H*P*out.H.transpose()+out.R;
  const auto ldlt=out.S.ldlt();if(ldlt.info()!=Eigen::Success||!ldlt.isPositive())return out;
  out.diagnostic.nis=out.residual.dot(ldlt.solve(out.residual));out.diagnostic.rmsPixels=out.residual.norm()/std::sqrt(double(dimension));
  // Preserve the single-plate gate per residual dimension. This is a declared
  // conservative engineering gate, not a calibrated joint chi-square probability.
  if(!std::isfinite(out.diagnostic.nis)||out.diagnostic.nis<0||out.diagnostic.nis>gate*dimension/8.)return out;
  Eigen::MatrixXd K=ldlt.solve((P*out.H.transpose()).transpose()).transpose();
  if(c.schmidt&&out.diagnostic.assignedBoards==1){
    out.diagnostic.independentGeometryRank=independent_geometry_rank(out.H,out.R,c.weakRelativeThreshold);
    if(out.diagnostic.independentGeometryRank>=0&&out.diagnostic.independentGeometryRank<3){K.block(8,0,3,dimension).setZero();out.schmidtApplied=true;}
  }
  out.update.x=x+K*out.residual;out.update.x[6]=std::atan2(std::sin(out.update.x[6]),std::cos(out.update.x[6]));
  const Eigen::MatrixXd A=Eigen::MatrixXd::Identity(11,11)-K*out.H;
  out.update.P=A*P*A.transpose()+K*out.R*K.transpose();out.update.P=(out.update.P+out.update.P.transpose()).eval()/2.;
  if(!out.update.x.allFinite()||!out.update.P.allFinite())return out;
  const Eigen::SelfAdjointEigenSolver<Eigen::MatrixXd> psd(out.update.P);
  out.valid=psd.info()==Eigen::Success&&psd.eigenvalues().minCoeff()>=-1e-9;out.update.valid=out.valid;
  if(out.valid){out.diagnostic.uniquePixels=dimension/2;out.diagnostic.dimensions=dimension;out.diagnostic.jointUpdates=c.joint?1:0;out.diagnostic.schmidtUpdates=out.schmidtApplied?1:0;}
  return out;
}
} // namespace whuga::uvjoint
