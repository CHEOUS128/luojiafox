#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>

namespace RoboGo::app {

// Only consecutive readings within the same active session can produce a visual cue.
struct ScoreDrop {
    using Time = std::chrono::steady_clock::time_point;
    static constexpr auto duration = std::chrono::milliseconds(520);
    std::optional<std::uint32_t> current;
    std::uint32_t before{};
    Time changed{}, received{};

    void Observe(std::optional<std::uint32_t> next, Time now, bool playing) {
        if (current && now < received) return;
        if (!next || !current || !playing || now - received >= std::chrono::seconds(4)) {
            before = next.value_or(0);
            changed = {};
        } else if (*next < *current) {
            before = Strength(now) > 0 ? std::max(before, *current) : *current;
            changed = now;
        } else if (*next > *current) {
            before = *next;
            changed = {};
        }
        current = next;
        received = now;
    }

    float Strength(Time now) const {
        if (changed == Time{} || now < changed || !current || before <= *current) return 0.f;
        return std::clamp(1.f - std::chrono::duration<float>(now - changed).count() /
            std::chrono::duration<float>(duration).count(), 0.f, 1.f);
    }
};

struct HudChanges {
    ScoreDrop own_health;
    std::array<ScoreDrop,2> control;
};

} // namespace RoboGo::app
