#pragma once
#include <array>
#include <optional>
#include <cstddef>
#include <utility>

namespace tools {
// Metadata must be submitted only after the matching inference/event submit
// succeeds. A rejected input does not consume a slot or invent a timestamp.
template<class Stamp>
class DetectionSlotMetadata {
 public:
  void submit(std::size_t slot, std::optional<Stamp> stamp) {
    stamps_.at(slot) = std::move(stamp);
  }
  std::optional<Stamp> take(std::size_t slot) {
    auto stamp = std::move(stamps_.at(slot));
    stamps_.at(slot).reset();
    return stamp;
  }
  void reset() { for (auto& stamp : stamps_) stamp.reset(); }
 private:
  std::array<std::optional<Stamp>, 2> stamps_{};
};
}  // namespace tools
