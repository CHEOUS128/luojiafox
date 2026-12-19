#pragma once
// 04balance_firmware_review self_aim.h protocol. IEEE754 LE floats, radians
// for commands; feedback yaw is radians, pitch is degrees in current upstream.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
namespace io::sp {
constexpr std::size_t command_bytes=29, feedback_bytes=43;
inline std::uint16_t crc(const std::uint8_t* p,std::size_t n) {
  std::uint16_t c=0xffff;
  for(std::size_t i=0;i<n;++i){c^=p[i];for(int b=0;b<8;++b)c=(c&1)?(c>>1)^0x8408:c>>1;}
  return c;
}
inline void put_float(std::uint8_t* p,float x){std::uint32_t b;std::memcpy(&b,&x,4);for(int i=0;i<4;++i)p[i]=std::uint8_t(b>>(8*i));}
inline float get_float(const std::uint8_t* p){std::uint32_t b=0;for(int i=0;i<4;++i)b|=std::uint32_t(p[i])<<(8*i);float x;std::memcpy(&x,&b,4);return x;}
inline bool valid_crc(const std::uint8_t* p,std::size_t n){return n>=4&&p[0]=='S'&&p[1]=='P'&&crc(p,n-2)==std::uint16_t(p[n-2]|(p[n-1]<<8));}
inline std::array<std::uint8_t,command_bytes> command(bool control,bool fire,
    float yaw,float yaw_vel,float yaw_acc,float pitch,float pitch_vel,float pitch_acc) {
  std::array<std::uint8_t,command_bytes> p{};p[0]='S';p[1]='P';p[2]=control?(fire?2:1):0;
  const float f[]={yaw,yaw_vel,yaw_acc,pitch,pitch_vel,pitch_acc};
  for(int i=0;i<6;++i)put_float(p.data()+3+i*4,control?f[i]:0.f);
  const auto c=crc(p.data(),p.size()-2);p[27]=std::uint8_t(c);p[28]=std::uint8_t(c>>8);return p;
}
struct Feedback { std::uint8_t mode;std::array<float,4> q;float yaw,pitch,yaw_vel,pitch_vel,bullet_speed;std::uint16_t bullet_count; };
inline std::optional<Feedback> feedback(const std::uint8_t* p,std::size_t n){
  if(n!=feedback_bytes||!valid_crc(p,n))return {};
  Feedback f{};f.mode=p[2];for(int i=0;i<4;++i)f.q[i]=get_float(p+3+4*i);
  f.yaw=get_float(p+19);f.yaw_vel=get_float(p+23);f.pitch=get_float(p+27);
  f.pitch_vel=get_float(p+31);f.bullet_speed=get_float(p+35);f.bullet_count=std::uint16_t(p[39]|(p[40]<<8));
  for(float x:{f.yaw,f.yaw_vel,f.pitch,f.pitch_vel,f.bullet_speed})if(!std::isfinite(x))return {};
  return f;
}
} // namespace io::sp
