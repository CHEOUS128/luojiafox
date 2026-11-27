#include "app/trial_room.h"
#include <boost/asio.hpp>
#include "platform/platform_util.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <stdexcept>
#include <thread>

using namespace luojiamaster::trial_room;
using namespace std::chrono_literals;
using Bytes=std::vector<std::uint8_t>;

namespace {
void Require(bool pass,const char* msg){if(!pass) throw std::runtime_error(msg);}
void Spin(std::chrono::milliseconds duration,const std::function<void()>& update) {
    const auto end=Clock::now()+duration;
    do { update(); std::this_thread::sleep_for(3ms); } while (Clock::now()<end);
}
Bytes Fixture(int clip) {
    namespace fs=RoboGo::platform_util;
    const auto path=fs::PathFromUtf8(__FILE__).parent_path()/"fixtures"/("peer-view-"+std::to_string(clip)+".bin");
    auto input=fs::OpenBinaryInput(fs::PathToUtf8(path));
    std::array<unsigned char,4> header{};
    Require(bool(input.read(reinterpret_cast<char*>(header.data()),4)),"recording header");
    const auto length=(unsigned(header[0])<<24)|(unsigned(header[1])<<16)|(unsigned(header[2])<<8)|header[3];
    Require(length>1400 && length<128*1024,"fixture must exercise multi-shard HEVC");
    Bytes frame(length);
    Require(bool(input.read(reinterpret_cast<char*>(frame.data()),length)),"recording truncated");
    return frame;
}
void Publish(Room& room,const Bytes& frame,int id) {
    for (std::size_t at=0;at<frame.size();at+=1400) {
        const auto part=at/1400;
        Bytes shard{static_cast<std::uint8_t>(id>>8),static_cast<std::uint8_t>(id),
                    static_cast<std::uint8_t>(part>>8),static_cast<std::uint8_t>(part),
                    0,0,static_cast<std::uint8_t>(frame.size()>>8),static_cast<std::uint8_t>(frame.size())};
        shard.insert(shard.end(),frame.begin()+at,frame.begin()+std::min(frame.size(),at+1400));
        room.PublishRecording(shard);
    }
}
// Delay traffic for a single explicit loopback endpoint. Replays only the packets
// produced by the real room in this test, in a deliberately different order.
void RapidSeatSwap() {
    using boost::asio::ip::udp;
    boost::asio::io_context io;
    const auto local=boost::asio::ip::address_v4::loopback();
    const udp::endpoint host_endpoint(local,49374);
    udp::socket delay(io,udp::endpoint(local,49375));
    delay.non_blocking(true);
    Room host({true,false,1,"127.0.0.1",0},49374);
    auto guest=std::make_unique<Room>(Config{false,false,3,"127.0.0.1",0},49374);
    Room observer({false,false,9,"127.0.0.1",0},49375);
    const auto fixture=Fixture(2);
    std::vector<Bytes> delayed_frames;
    Bytes delayed_roster;
    bool hold=false;
    udp::endpoint viewer;
    auto pump=[&] {
        for (int i=0;i<192;++i) {
            std::array<std::uint8_t,1536> packet{};
            udp::endpoint from;
            boost::system::error_code error;
            auto n=delay.receive_from(boost::asio::buffer(packet),from,0,error);
            if (error) break;
            if (n<24) continue;
            if (from!=host_endpoint) {
                viewer=from;
                delay.send_to(boost::asio::buffer(packet.data(),n),host_endpoint);
            } else if (hold && packet[7]==6 && packet[9]==3) {
                delayed_frames.emplace_back(packet.begin(),packet.begin()+n);
            } else {
                if (!hold && packet[7]==2 && (packet[10]&2))
                    delayed_roster.assign(packet.begin(),packet.begin()+n);
                delay.send_to(boost::asio::buffer(packet.data(),n),viewer);
            }
        }
    };
    const auto verify=[&](int id,Bytes&& bytes){ Require(id==3 && bytes==fixture,"incorrect seat payload"); };
    auto tick=[&]{pump(); host.Poll(verify); if(guest) guest->Poll(); observer.Poll(verify);};
    Spin(400ms,tick);
    const auto first=observer.SourceToken(3);
    Require(first && first==host.SourceToken(3) && observer.ReceivedFrames(3)==0,"first roster before media");
    hold=true;
    Publish(*guest,fixture,17);
    Spin(90ms,tick);
    Require(!delayed_frames.empty() && !delayed_roster.empty() && observer.ReceivedFrames(3)==0,"missing delayed bytes");
    guest.reset();
    guest=std::make_unique<Room>(Config{false,false,3,"127.0.0.1",0},49374);
    // The observer handles both changes in one poll, retaining its seat throughout.
    Spin(100ms,[&]{host.Poll(verify);guest->Poll();pump();});
    observer.Poll(verify);
    const auto replacement=observer.SourceToken(3);
    Require(observer.Online(3) && replacement && replacement!=first && replacement==host.SourceToken(3),
            "replacement identity requires no first video or intermediate empty roster");
    delay.send_to(boost::asio::buffer(delayed_roster),viewer);
    for (const auto& old:delayed_frames) delay.send_to(boost::asio::buffer(old),viewer);
    Spin(30ms,tick);
    Require(observer.SourceToken(3)==replacement && observer.ReceivedFrames(3)==0,"stale roster or media admitted");
    hold=false;
    Publish(*guest,fixture,17);
    Spin(90ms,tick);
    Require(observer.ReceivedFrames(3)==1,"same frame number from new occupant must decode");
    std::puts("rapid same-seat swap: roster before media, delayed previous occupant rejected, replacement frame OK");
}

void HostRecovery() {
    constexpr auto ip="127.0.0.1";
    constexpr unsigned short port=49373;
    auto host=std::make_unique<Room>(Config{true,true,1,ip,200},port);
    Room guest({false,true,3,ip,0},port);
    auto loop=[&]{if(host) host->Poll();guest.Poll();};
    Spin(350ms,loop);
    const auto epoch=guest.Epoch();
    Require(guest.State()==Status::Ready,"initial clock");
    Spin(2200ms,[&]{guest.Poll();}); // powered-off / sleeping host, same process
    Require(guest.State()==Status::HostOffline && !guest.Online(1),"stale host");
    Spin(600ms,loop);
    Require(guest.State()==Status::Ready && guest.Epoch()==epoch,"same host resume");
    host.reset();
    host=std::make_unique<Room>(Config{true,true,1,ip,0},port);
    Spin(550ms,loop);
    Require(guest.State()==Status::RoomChanged && !guest.Online(1),"new host must require rejoin");
    Room replacement({false,true,3,ip,0},port);
    Spin(350ms,[&]{host->Poll();replacement.Poll();});
    Require(replacement.State()==Status::Ready,"old room reserved the replacement seat");
    std::puts("host timeout, same-epoch recovery and new-room isolation OK");
}
void Run(bool league, unsigned short port) {
    constexpr auto ip="127.0.0.1";
    Room host({true,league,1,ip,200},port);
    Spin(750ms,[&]{host.Poll();});
    auto guest=std::make_unique<Room>(Config{false,league,3,ip,0},port);
    std::unique_ptr<Room> observer, fourth, other_team;
    if(!league) {
        observer=std::make_unique<Room>(Config{false,false,9,ip,0},port);
        fourth=std::make_unique<Room>(Config{false,false,4,ip,0},port);
        other_team=std::make_unique<Room>(Config{false,false,103,ip,0},port);
    }
    const auto a=Fixture(1),b=Fixture(2),c=Fixture(3);
    const auto verify=[&](int seat,Bytes&& data) {
        Require(data==(seat==1?a:seat==3?b:c),"peer received wrong actual frame bytes");
    };
    const auto loop=[&]{
        host.Poll(verify);
        if(guest) guest->Poll(verify);
        if(observer) observer->Poll(verify);
        if(fourth) fourth->Poll(verify);
        if(other_team) other_team->Poll(verify);
    };
    Spin(550ms,loop);
    Require(guest->State()==Status::Ready && host.Online(3) && guest->Online(1),"late join failed");
    const auto error=std::chrono::duration<double,std::milli>(guest->Epoch()-host.Epoch()).count();
    Require(std::abs(error)<80,"room epoch differs");
    Room wrong_event({false,!league,3,ip,0},port), duplicate({false,league,3,ip,0},port);
    Room different_video({false,league,3,ip,0,false},port);
    Spin(300ms,[&]{loop();duplicate.Poll();wrong_event.Poll();different_video.Poll();});
    Require(different_video.State()==Status::WrongEvent,"source mismatch");
    Require(duplicate.State()==Status::Occupied && wrong_event.State()==Status::WrongEvent,"seat validation");
    Publish(host,a,1); Publish(*guest,b,1); if(fourth) Publish(*fourth,c,1);
    Spin(160ms,loop);
    Require(guest->ReceivedFrames(1)==1 && host.ReceivedFrames(3)==1,"host-guest actual media");
    if(observer) Require(observer->ReceivedFrames(1)==1 && observer->ReceivedFrames(3)==1 &&
        observer->ReceivedFrames(4)==1 && guest->ReceivedFrames(4)==1 && other_team->ReceivedFrames(1)==0 &&
        other_team->ReceivedFrames(3)==0,"commander or same-side routing");
    const auto before=host.ReceivedFrames(3);
    guest.reset();
    Spin(320ms,loop);
    Require(!host.Online(3) && (!observer || !observer->Online(3)),"departure not detected");
    Require(host.ReceivedFrames(3)==before,"ghost frame after departure");
    guest=std::make_unique<Room>(Config{false,league,3,ip,0},port);
    Spin(350ms,loop);
    Require(guest->State()==Status::Ready && host.Online(3),"same seat could not rejoin");
    Publish(*guest,b,1);
    Spin(120ms,loop);
    Require(host.ReceivedFrames(3)==before+1,"video failed after rejoin");
    std::printf("%s seats/duplicate/mismatch/drop/rejoin/actual HEVC bytes OK, late join epoch difference %.1f ms\n",
                league?"3v3":"7v7",error);
}
}
int main() {
    try { Run(true,49371); Run(false,49372); RapidSeatSwap(); HostRecovery(); return 0; }
    catch(const std::exception& e){ std::fprintf(stderr,"%s\n",e.what()); return 1; }
}
