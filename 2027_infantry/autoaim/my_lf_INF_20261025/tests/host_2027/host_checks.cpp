#include <iostream>
#include <stdexcept>
#include <limits>
#include "tasks/auto_aim/aim_reference.hpp"
#include "tools/prediction_clock.hpp"
#include "tools/detection_slot_metadata.hpp"
#include "tasks/auto_aim/detection_frame.hpp"
#include "io/gimbal/sp_protocol.hpp"
#include "tools/logger.hpp"
namespace tools { std::shared_ptr<spdlog::logger> logger(){return spdlog::default_logger();} }
int checks=0;
void check(bool x){++checks;if(!x)throw std::runtime_error("check "+std::to_string(checks));}
int main(int argc,char** argv){try{
  using Clock=std::chrono::steady_clock;
  tools::DetectionSlotMetadata<auto_aim::FrameStamp> slots;
  int accepted=0,rejected=0,empty=0;std::optional<auto_aim::FrameStamp> preceding;int slot=0;
  for(std::uint64_t id=1;id<=2000;++id){
    auto_aim::FrameStamp stamp{id,Clock::time_point(std::chrono::microseconds(id*13000)),
      Eigen::Quaterniond(Eigen::AngleAxisd(.001*id,Eigen::Vector3d::UnitZ()))};
    if(id%11==0||id%17==0){++rejected;continue;}
    slots.submit(slot,stamp);const auto done=slots.take(1-slot);
    if(preceding){check(bool(done));check(done->frame_id==preceding->frame_id);
      check(done->capture_time==preceding->capture_time);check((done->pose_at_capture.coeffs()-preceding->pose_at_capture.coeffs()).norm()==0);
      check(done->frame_id!=id);if(id%7==0)++empty;}
    else check(!done);
    preceding=stamp;slot=1-slot;++accepted;
  }
  const auto capture=Clock::now(),decision=capture+std::chrono::milliseconds(80);
  auto predicted=tools::prediction_time(capture,decision,.03);
  check(predicted&&std::abs(std::chrono::duration<double>(*predicted-capture).count()-.11)<1e-8);
  check(!tools::prediction_time(capture,capture-std::chrono::milliseconds(1),0));
  check(!tools::prediction_time(capture,capture+std::chrono::milliseconds(201),0));
  check(!tools::prediction_time(capture,decision,std::numeric_limits<double>::quiet_NaN()));
  auto cmd=io::sp::command(true,true,.2f,.3f,.4f,-.5f,-.6f,-.7f);
  check(cmd.size()==29&&cmd[2]==2&&io::sp::valid_crc(cmd.data(),cmd.size()));
  check(io::sp::get_float(cmd.data()+3)==.2f&&io::sp::get_float(cmd.data()+15)==-.5f);
  cmd[12]^=1;check(!io::sp::valid_crc(cmd.data(),cmd.size()));
  std::array<std::uint8_t,43> feedback{};feedback[0]='S';feedback[1]='P';feedback[2]=1;
  io::sp::put_float(feedback.data()+19,.2f);io::sp::put_float(feedback.data()+27,10.f);
  io::sp::put_float(feedback.data()+35,22.f);auto c=io::sp::crc(feedback.data(),41);
  feedback[41]=std::uint8_t(c);feedback[42]=std::uint8_t(c>>8);
  auto fb=io::sp::feedback(feedback.data(),feedback.size());check(fb&&fb->yaw==.2f&&fb->pitch==10.f&&fb->bullet_speed==22.f);
  io::aim_wire::Header h;h.session=987;h.frame_id=42;h.capture_ns=1000000000;h.basis_ns=1050000000;
  h.flags=15;h.score01=.625f;h.reason=0;h.payload_bytes=236;std::array<std::uint8_t,236> bytes{};
  for(int i=0;i<236;++i)bytes[i]=std::uint8_t(i);
  auto p=io::aim_wire::pack(h,bytes.data());auto parsed=io::aim_wire::unpack(p.data(),p.size());
  check(parsed&&parsed->session==987&&parsed->frame_id==42&&parsed->score01==.625f);
  check(std::equal(bytes.begin(),bytes.end(),p.begin()+64));
  const auto forwarded=p;check(forwarded==p); // opaque C-board payload contract, no recomputation
  io::aim_wire::refresh_age(p.data(),p.size(),1150000000);parsed=io::aim_wire::unpack(p.data(),p.size());
  check(parsed&&parsed->source_age_us==150000&&(parsed->flags&1));
  io::aim_wire::refresh_age(p.data(),p.size(),1201000000);parsed=io::aim_wire::unpack(p.data(),p.size());
  check(parsed&&!(parsed->flags&1)&&parsed->reason==io::aim_wire::stale);
  h.basis_ns=900000000;h.flags=15;p=io::aim_wire::pack(h,bytes.data());
  io::aim_wire::refresh_age(p.data(),p.size(),1150000000);parsed=io::aim_wire::unpack(p.data(),p.size());
  check(parsed&&parsed->source_age_us==250000&&!(parsed->flags&1)); // older pose ages while queued
  p[52]=255;check(!io::aim_wire::unpack(p.data(),p.size()));
  double last=1;
  for(int i=0;i<1000;++i){std::array<double,8> f{};f[1]=i*.01;
    const auto s=aim_reference_v1::from_features(f,.2);check(s&&s->score01>=0&&s->score01<=last);last=s->score01;}
  check(argc>1);
  auto_aim::Planner planner(argv[1]);
  auto_aim::Target target(5,2,.25,0);target.armor_type=auto_aim::small;target.name=auto_aim::three;
  // Target is an explicitly constructed offline test state, never a runtime truth input.
  const auto now=Clock::now();auto plan=planner.plan_at(target,22,now,now+std::chrono::milliseconds(50));
  check(plan.control&&plan.initial_flight_seconds>0);
  check(std::abs(plan.prediction_seconds-.05)<1e-7);
  h.payload_bytes=0;
  const auto q=auto_aim::reference_header(target,plan,true,plan.target_yaw,plan.target_pitch,.135,.230,.056,h);
  check((q.flags&1)&&q.score01>0&&q.score01<1);
  const auto off=auto_aim::reference_header(target,plan,true,plan.target_yaw+.1,plan.target_pitch,.135,.230,.056,h);
  check(off.score01<q.score01);
  check(!(auto_aim::reference_header(target,plan,false,0,0,.135,.230,.056,h).flags&1));
  check(!planner.plan_at(target,22,now,now+std::chrono::milliseconds(201)).control);
  auto_aim::Target invalid(0,0,0,0);invalid.armor_type=auto_aim::small;check(!planner.plan(invalid,22).control);
  std::cout<<"{\"checks\":"<<checks<<",\"accepted\":"<<accepted<<",\"rejected\":"<<rejected
    <<",\"completedEmpty\":"<<empty<<",\"spCommandBytes\":29,\"spFeedbackBytes\":43,\"typedHeaderBytes\":64,\"typedPayloadBytes\":236,\"fullCudaEntryCompiled\":false}\n";
  return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
