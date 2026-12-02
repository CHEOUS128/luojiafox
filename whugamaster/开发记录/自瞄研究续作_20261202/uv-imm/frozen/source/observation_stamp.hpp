#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <utility>

namespace whuga {
struct CaptureStamp {
  std::uint64_t frame_id;
  double capture_seconds;
  std::array<double,4> pose_at_capture; // quaternion, transport convention defined by caller
};
template<class T> struct StampedObservation { CaptureStamp stamp; T value; };

// A result slot owns the capture metadata of THAT slot. A delayed detector must
// retrieve this whole object, never combine its value with the caller's newest stamp.
template<class T> class ObservationSlots {
  std::array<std::optional<StampedObservation<T>>,2> slots_;
public:
  void store(unsigned slot,CaptureStamp stamp,T value) {
    if(slot>=slots_.size())throw std::out_of_range("observation slot");
    slots_[slot]=StampedObservation<T>{stamp,std::move(value)};
  }
  const std::optional<StampedObservation<T>>& result(unsigned slot)const {
    if(slot>=slots_.size())throw std::out_of_range("observation slot");
    return slots_[slot];
  }
};
}
