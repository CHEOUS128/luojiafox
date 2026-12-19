#pragma once
#include "aim_video_transport.h"

namespace RoboGo::video {
class AimReferenceDisplay {
public:
    void Clear() { value_.reset(); session_ = 0; generation_ = 0; }
    std::optional<float> Update(const AimVideoReference &reference, std::uint64_t epoch,
                               bool allowed, std::chrono::steady_clock::time_point now) {
        if (!allowed || !ReferenceLocallyFresh(reference, epoch, now)) { Clear(); return {}; }
        const float target = 100.f * reference.score01;
        if (!value_ || session_ != reference.session || generation_ != reference.generation) value_ = target;
        else {
            const double dt = std::max(0., std::chrono::duration<double>(now-last_).count());
            const double tau = target > *value_ ? .200 : .080;
            *value_ += static_cast<float>((target-*value_) * (1.-std::exp(-dt/tau)));
        }
        last_ = now; session_ = reference.session; generation_ = reference.generation;
        return value_;
    }
private:
    std::optional<float> value_;
    std::uint64_t session_ = 0;
    std::uint32_t generation_ = 0;
    std::chrono::steady_clock::time_point last_{};
};
}
