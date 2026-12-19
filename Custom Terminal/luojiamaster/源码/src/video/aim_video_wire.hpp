#pragma once
// CustomByteBlock typed payload v1. All integral/float wire values are big endian.
// Legacy begins with a length <=298; 0xFFFF is therefore unambiguous.
// Capture/basis timestamps belong to the SOURCE monotonic clock; never subtract
// them from a receiver clock. basis_ns is the OLDEST reference observation:
// min(image capture, latest pose receive time), not computation completion time.
// source_age_us is refreshed from that oldest basis at the source dequeue.
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

namespace io::aim_wire {
constexpr std::size_t packet_bytes=300, header_bytes=64, max_payload=236;
enum : std::uint8_t { video=1, clear=2, valid=1, tracking=2, matched=4,
  control_eligible=8, keyframe=16 };
enum Reason : std::uint8_t { ready=0, not_tracking=1, stale=2, invalid_basis=3, no_match=4 };
struct Header {
  std::uint8_t type=video, stream=1, flags=0, reason=not_tracking;
  std::uint64_t session=0, frame_id=0, capture_ns=0, basis_ns=0;
  std::uint32_t generation=0, sequence=0, source_age_us=0;
  std::uint16_t fragment_index=0, fragment_count=1, payload_bytes=0;
  float score01=0;
};
inline void put(std::uint8_t* p,std::uint64_t x,int n) {
  for(int i=n-1;i>=0;--i){p[i]=std::uint8_t(x);x>>=8;}
}
inline std::uint64_t get(const std::uint8_t* p,int n) {
  std::uint64_t x=0;for(int i=0;i<n;++i)x=(x<<8)|p[i];return x;
}
inline std::array<std::uint8_t,packet_bytes> pack(Header h,const std::uint8_t* data=nullptr) {
  std::array<std::uint8_t,packet_bytes> p{};
  p[0]=p[1]=255;p[2]=1;p[3]=h.type;p[4]=h.stream;p[5]=h.flags;
  put(p.data()+6,header_bytes,2);put(p.data()+8,h.session,8);
  put(p.data()+16,h.frame_id,8);put(p.data()+24,h.capture_ns,8);
  put(p.data()+32,h.basis_ns,8);put(p.data()+40,h.generation,4);
  put(p.data()+44,h.sequence,4);put(p.data()+48,h.fragment_index,2);
  put(p.data()+50,h.fragment_count,2);put(p.data()+52,h.payload_bytes,2);
  p[54]=h.reason;p[55]=1;put(p.data()+56,h.source_age_us,4);
  std::uint32_t bits;std::memcpy(&bits,&h.score01,4);put(p.data()+60,bits,4);
  if(data&&h.payload_bytes<=max_payload)std::copy_n(data,h.payload_bytes,p.data()+header_bytes);
  return p;
}
inline std::optional<Header> unpack(const std::uint8_t* p,std::size_t n) {
  if(!p||n!=packet_bytes||p[0]!=255||p[1]!=255||p[2]!=1||
     get(p+6,2)!=header_bytes||p[55]!=1||(p[3]!=video&&p[3]!=clear))return {};
  Header h;h.type=p[3];h.stream=p[4];h.flags=p[5];h.session=get(p+8,8);
  h.frame_id=get(p+16,8);h.capture_ns=get(p+24,8);h.basis_ns=get(p+32,8);
  h.generation=std::uint32_t(get(p+40,4));h.sequence=std::uint32_t(get(p+44,4));
  h.fragment_index=std::uint16_t(get(p+48,2));h.fragment_count=std::uint16_t(get(p+50,2));
  h.payload_bytes=std::uint16_t(get(p+52,2));h.reason=p[54];
  h.source_age_us=std::uint32_t(get(p+56,4));auto bits=std::uint32_t(get(p+60,4));
  std::memcpy(&h.score01,&bits,4);
  if(!h.session||!h.frame_id||h.stream!=1||h.payload_bytes>max_payload||
     !h.fragment_count||h.fragment_count>16||h.fragment_index>=h.fragment_count||
     !std::isfinite(h.score01)||h.score01<0||h.score01>1||
     (h.type==clear&&h.payload_bytes))return {};
  return h;
}
inline void refresh_age(std::uint8_t* p,std::size_t n,std::uint64_t now_ns) {
  auto h=unpack(p,n);if(!h)return;
  const auto origin=h->basis_ns ? std::min(h->capture_ns,h->basis_ns) : h->capture_ns;
  const auto age=now_ns>=origin?(now_ns-origin)/1000:UINT64_MAX;
  put(p+56,std::min<std::uint64_t>(age,UINT32_MAX),4);
  if(age>200000){p[5]&=std::uint8_t(~valid);p[54]=stale;}
}
} // namespace io::aim_wire
