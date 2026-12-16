#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>

namespace RoboGo::app {

// Only consecutive readings within the same active session can produce a visual cue.
template<bool increasing>
struct ScoreChange {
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
        } else if (increasing ? *next > *current : *next < *current) {
            before = Strength(now) > 0 ? (increasing ? std::min(before, *current) : std::max(before, *current))
                                       : *current;
            changed = now;
        } else if (*next != *current) {
            before = *next;
            changed = {};
        }
        current = next;
        received = now;
    }

    float Strength(Time now) const {
        if (changed == Time{} || now < changed || !current ||
            (increasing ? before >= *current : before <= *current)) return 0.f;
        return std::clamp(1.f - std::chrono::duration<float>(now - changed).count() /
            std::chrono::duration<float>(duration).count(), 0.f, 1.f);
    }
};
using ScoreDrop = ScoreChange<false>;
using ScoreGain = ScoreChange<true>;

// The scoreboard is sampled by game second. Multiple packets for one second
// (including a referee pause) update that slot, never advance the history.
struct ControlHistory {
    using Time = ScoreDrop::Time;
    using Pair = std::array<std::uint32_t, 2>; // red, blue
    std::array<Pair, 11> readings{};
    std::size_t count{};
    int last_second{};
    Time last_packet{};

    void Observe(int remaining, bool paused, Pair points, Time now) {
        if (count && now < last_packet) return;
        if (remaining < 0) { count = 0; return; }
        if (count && (now - last_packet >= std::chrono::seconds(4) ||
                      (last_second != remaining && last_second - remaining != 1))) count = 0;
        // Take the final sample at the boundary, then freeze through the pause.
        if (!count || last_second != remaining) {
            if (count == readings.size()) {
                std::move(readings.begin() + 1, readings.end(), readings.begin());
                --count;
            }
            readings[count++] = points;
        } else if (!paused) readings[count-1] = points;
        last_packet = now;
        last_second = remaining;
    }

    std::optional<int> Delta(bool blue, int remaining) const {
        if (count != readings.size() || last_second != remaining) return {};
        return static_cast<int>(readings.back()[blue]) - static_cast<int>(readings.front()[blue]);
    }
};

struct HudChanges {
    ScoreDrop own_health;
    std::array<ScoreDrop,2> control;
    std::array<ScoreDrop,2> cup_base;   // absolute red/blue
    std::array<ScoreGain,2> cup_points; // ally/opponent: commander has no RobotStaticStatus in local tests
    ControlHistory history;

    void ResetTeamChanges() {
        control = {};
        cup_base = {};
        cup_points = {};
    }
};

} // namespace RoboGo::app
