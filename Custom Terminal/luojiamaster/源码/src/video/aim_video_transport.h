#pragma once
#include "aim_video_wire.hpp"
#include <chrono>
#include <span>
#include <deque>

namespace RoboGo::video {
struct AimVideoReference {
    bool valid = false;
    std::uint64_t session = 0, frame_id = 0, epoch = 0;
    std::uint32_t generation = 0, source_age_us = 0;
    float score01 = 0;
    std::chrono::steady_clock::time_point received_at{};
};

// Source processing + receiver residence is a LOWER BOUND on total age.
// The unmeasured one-way link delay is never inferred by subtracting clocks.
inline bool ReferenceLocallyFresh(const AimVideoReference &r, std::uint64_t epoch,
                                  std::chrono::steady_clock::time_point now) {
    if (!r.valid || r.epoch != epoch || !r.session || !r.frame_id ||
        r.source_age_us > 200000 || now < r.received_at ||
        !std::isfinite(r.score01) || r.score01 < 0 || r.score01 > 1) return false;
    return now - r.received_at <= std::chrono::microseconds(200000 - r.source_age_us);
}

class AimVideoAssembler {
public:
    struct Result {
        bool reset = false, complete = false;
        std::vector<std::uint8_t> access_unit;
        AimVideoReference reference;
    };
    void Reset() { active_ = false; bytes_.clear(); }
    Result Push(std::span<const std::uint8_t> packet,
                std::chrono::steady_clock::time_point received) {
        namespace w = ::io::aim_wire;
        Result out;
        const auto parsed = w::unpack(packet.data(), packet.size());
        if (!parsed) { Reset(); out.reset = true; return out; }
        const auto h = *parsed;
        if (h.session != session_) {
            if (std::find(retired_.begin(), retired_.end(), h.session) != retired_.end()) return out;
            // A fragment from an unknown old stream cannot interrupt this one.
            if (h.fragment_index != 0) return out;
            if (session_) retired_.push_back(session_);
            if (retired_.size() > 8) retired_.pop_front();
            session_ = h.session; last_started_ = 0; generation_ = h.generation; out.reset = true;
        } else if (last_started_ && h.generation != generation_ &&
                   std::uint32_t(h.generation - generation_) >= 0x80000000U) return out;
        if (h.type == w::clear) {
            if (h.frame_id < last_started_) return out;
            last_started_ = h.frame_id; generation_ = h.generation;
            Reset(); out.reset = true; return out;
        }
        if (h.fragment_index == 0) {
            // Never let delayed data revive an old session or an earlier frame.
            if (h.session == session_ && h.frame_id <= last_started_) return out;
            // Capture IDs may skip due to camera-rate sampling. Packet sequence
            // gaps, rather than capture-ID gaps, indicate encoded data loss.
            out.reset = out.reset || active_ || (last_started_ && h.sequence != sequence_ + 1) ||
                        (last_started_ && generation_ != h.generation);
            Reset(); active_ = true; head_ = h; next_ = 0;
            generation_ = h.generation; last_started_ = h.frame_id;
            age_anchor_received_ = received;
            age_anchor_us_ = h.source_age_us;
        }
        if (!active_ || h.session != head_.session || h.frame_id != head_.frame_id ||
            h.generation != head_.generation || h.capture_ns != head_.capture_ns ||
            h.basis_ns != head_.basis_ns || h.fragment_count != head_.fragment_count ||
            h.fragment_index != next_ || h.payload_bytes == 0 ||
            h.score01 != head_.score01 || (next_ && h.sequence != sequence_ + 1)) {
            Reset(); out.reset = true; return out;
        }
        sequence_ = h.sequence; ++next_;
        head_.flags &= h.flags;
        if (h.reason != w::ready) head_.flags &= std::uint8_t(~w::valid);
        head_.source_age_us = std::max(head_.source_age_us, h.source_age_us);
        // Keep age and receipt from the SAME packet. Pick the earliest local
        // expiry; adding the last packet's age to the first receipt double-counts
        // the time spent sending fragments.
        const auto expires = received + std::chrono::microseconds(200000LL-h.source_age_us);
        const auto anchor_expires = age_anchor_received_ + std::chrono::microseconds(200000LL-age_anchor_us_);
        if (expires < anchor_expires) { age_anchor_received_=received; age_anchor_us_=h.source_age_us; }
        bytes_.insert(bytes_.end(), packet.begin() + w::header_bytes,
                      packet.begin() + w::header_bytes + h.payload_bytes);
        if (next_ == head_.fragment_count) {
            constexpr unsigned required = w::valid | w::tracking | w::matched | w::control_eligible;
            out.complete = true;
            out.reference = { (head_.flags & required) == required && head_.reason == w::ready,
                              h.session, h.frame_id, 0, h.generation, age_anchor_us_,
                              h.score01, age_anchor_received_ };
            out.access_unit = std::move(bytes_); active_ = false;
        }
        return out;
    }
private:
    bool active_ = false;
    ::io::aim_wire::Header head_{};
    std::uint64_t session_ = 0, last_started_ = 0;
    std::uint32_t generation_ = 0, sequence_ = 0;
    std::uint16_t next_ = 0;
    std::vector<std::uint8_t> bytes_;
    std::deque<std::uint64_t> retired_;
    std::chrono::steady_clock::time_point age_anchor_received_{};
    std::uint32_t age_anchor_us_ = 0;
};
} // namespace RoboGo::video
