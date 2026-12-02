#include "game_plate_choice.hpp"
#include <iostream>
#include <stdexcept>
std::vector<Eigen::Vector4d> boards(double a){
  std::vector<Eigen::Vector4d> b;
  for(int i=0;i<4;++i){const double angle=a+i*3.14159265358979323846/2.,r=i%2?.4:.12;b.push_back({5-r*std::cos(angle),-r*std::sin(angle),-.18,angle});}
  return b;
}
int main(){int checks=0;auto require=[&](bool v){++checks;if(!v)throw std::runtime_error("plate choice model assertion failed");};
  const auto example=boards(-.6);
  whuga::plate::mode=whuga::plate::Mode::nearest;auto nearest=whuga::plate::choose(example,0,0);require(nearest.board==1);
  whuga::plate::mode=whuga::plate::Mode::face_on;auto face=whuga::plate::choose(example,0,0);require(face.board==0&&face.facing>nearest.facing);
  whuga::plate::mode=whuga::plate::Mode::observed_visible;auto held=whuga::plate::choose(example,0,0);require(held.board==0&&held.anchorUsed);
  for(int n=0;n<720;++n){const double angle=n*3.14159265358979323846/360.;const auto b=boards(angle);
    for(const auto mode:{whuga::plate::Mode::face_on,whuga::plate::Mode::observed_visible}){
      whuga::plate::mode=mode;const auto c=whuga::plate::choose(b,0,0);
      require(c.board>=0&&c.board<4&&c.facing>0);
      if(mode==whuga::plate::Mode::observed_visible){const bool visible=whuga::plate::facing(b[0],0)>1e-6;require(c.anchorUsed==visible);if(visible)require(c.board==0);else require(c.board!=0);}
    }
  }
  whuga::plate::begin_plan(true);require(whuga::plate::trace.previousReferenceBoard==-1);
  for(int i=0;i<100;++i)whuga::plate::record_sample(i,held);
  require(whuga::plate::trace.referenceBoard==0&&whuga::plate::trace.sampleCount==100);
  whuga::plate::complete_plan();whuga::plate::begin_plan(false);require(whuga::plate::trace.previousReferenceBoard==0);
  whuga::plate::begin_plan(true);require(whuga::plate::trace.previousReferenceBoard==-1);
  std::cout<<"{\"test\":\"estimated-plate-selection\",\"passed\":true,\"checks\":"<<checks<<",\"hiddenIdentityInput\":false,\"observedAnchorReleasesWhenBackFacing\":true}\n";
}
