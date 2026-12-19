#include <fstream>
#include <iostream>
#include <set>
#include <map>
#include <thread>
#include "io/video_sender/video_sender.hpp"
#include "tools/crc.hpp"
#include "tools/logger.hpp"
namespace tools {std::shared_ptr<spdlog::logger> logger(){return spdlog::default_logger();}}
int main(int argc,char** argv){
  try{
    io::VideoSenderConfig c;c.typed_payload=true;c.width=160;c.height=128;c.fps=10;
    c.large_frame=true;c.gop=5;c.max_frame_packets=8;c.bitrate_kbps=0;c.sharpen=0;
    c.x264_preset="ultrafast";c.send_rate_hz=40;
    io::VideoSender sender(c);
    std::ofstream output(argc>1?argv[1]:"typed-encoder-packets.bin",std::ios::binary);
    auto begin=std::chrono::steady_clock::now(),last=begin;bool any=false;
    int packet_count=0;double min_gap=1000;std::set<std::uint64_t> frames;
    std::map<std::uint64_t,std::uint64_t> captures;
    for(int tick=0;tick<500;++tick){
      const auto capture=std::chrono::steady_clock::now();
      io::aim_wire::Header h;h.session=20271219;h.frame_id=tick+1;
      h.capture_ns=std::chrono::duration_cast<std::chrono::nanoseconds>(capture.time_since_epoch()).count();
      h.basis_ns=h.capture_ns;h.flags=15;h.reason=0;h.score01=.73f;h.generation=1;
      captures[h.frame_id]=h.capture_ns;
      cv::Mat image(128,160,CV_8UC3,cv::Scalar(20,50,80));
      cv::circle(image,cv::Point(30+tick%100,64),12,cv::Scalar(0,180,255),-1);
      for(auto& p:sender.feed(image,h.capture_ns,h)){
        if(p.size()!=309||!tools::check_crc8(p.data(),5)||!tools::check_crc16(p.data(),309))throw std::runtime_error("outer CRC mismatch");
        const auto meta=io::aim_wire::unpack(p.data()+7,300);
        if(!meta||meta->session!=h.session||meta->frame_id>h.frame_id||meta->score01!=.73f)throw std::runtime_error("source frame metadata mismatch");
        if(!captures.count(meta->frame_id)||captures.at(meta->frame_id)!=meta->capture_ns)throw std::runtime_error("PTS capture stamp mismatch");
        const auto now=std::chrono::steady_clock::now();
        if(any)min_gap=std::min(min_gap,std::chrono::duration<double,std::milli>(now-last).count());
        last=now;any=true;frames.insert(meta->frame_id);++packet_count;
        output.write(reinterpret_cast<const char*>(p.data()),p.size());
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if(packet_count==0||min_gap<19)throw std::runtime_error("no paced encoder output");
    output.close();
    int stale_packets=0;
    for(int tick=0;tick<180;++tick){
      const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
      io::aim_wire::Header h;h.session=20271219;h.frame_id=10000+tick;h.capture_ns=ns-250000000;
      h.basis_ns=ns;h.flags=15;h.reason=0;h.score01=.73f;
      cv::Mat image(128,160,CV_8UC3,cv::Scalar(20,50,80));
      for(auto& p:sender.feed(image,h.capture_ns,h)){
        const auto meta=io::aim_wire::unpack(p.data()+7,300);
        if(meta&&meta->frame_id>=10000){
          if((meta->flags&1)||meta->source_age_us<250000||meta->reason!=io::aim_wire::stale)throw std::runtime_error("stale encoded frame retained valid score");
          ++stale_packets;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if(!stale_packets)throw std::runtime_error("no actual stale encoder output");
    auto recovery_config=c;recovery_config.width=320;recovery_config.height=256;
    recovery_config.gop=100;recovery_config.max_frame_packets=2;recovery_config.fps=20;
    io::VideoSender recovery(recovery_config);
    bool recovered_idr=false,requested_idr=false;
    std::map<std::uint64_t,std::vector<std::uint8_t>> recovery_aus;
    for(int tick=0;tick<300;++tick){
      const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
      io::aim_wire::Header h;h.session=20271220;h.frame_id=20000+tick;h.capture_ns=h.basis_ns=ns;h.score01=.73f;h.flags=15;h.reason=0;
      cv::Mat image(256,320,CV_8UC3,cv::Scalar(50,50,50));
      if(tick<100)cv::randu(image,0,255); // explicit oversize fixture, never production input
      if(tick==100)recovery.request_keyframe(); // emulate rejected downstream fragment
      for(auto& p:recovery.feed(image,h.capture_ns,h)){
        const auto meta=io::aim_wire::unpack(p.data()+7,300);
        if(meta){
          auto& au=recovery_aus[meta->frame_id];
          if(meta->fragment_index==0)au.clear();
          au.insert(au.end(),p.begin()+7+64,p.begin()+7+64+meta->payload_bytes);
          if(meta->fragment_index+1==meta->fragment_count&&(meta->flags&io::aim_wire::keyframe)){
            bool nal5=false;
            for(std::size_t j=0;j+3<au.size();++j)
              if(au[j]==0&&au[j+1]==0&&au[j+2]==1&&(au[j+3]&31)==5)nal5=true;
            if(nal5&&recovery.typed_stats().oversize>0)recovered_idr=true;
            if(nal5&&meta->frame_id>=20100)requested_idr=true;
          }
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const auto stats=recovery.typed_stats();
    if(!stats.oversize||!recovered_idr||!requested_idr)throw std::runtime_error("oversize/request did not recover with a complete IDR NAL5");
    std::cout<<"{\"packets\":"<<packet_count<<",\"sourceFrames\":"<<frames.size()<<",\"minGapMs\":"<<min_gap<<",\"stalePacketsCleared\":"<<stale_packets<<",\"oversizeAccessUnits\":"<<stats.oversize<<",\"recoveredIdr\":true,\"score\":0.73,\"actualEncoder\":true}\n";
    return 0;
  }catch(const std::exception& e){std::cerr<<"VIDEO_BLOCKER: "<<e.what()<<"\n";return 2;}
}
