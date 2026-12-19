#pragma once
#include "arena/replay_marker.h"
#include "app/full_match_timeline.h"
#include "app/full_match_floor.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <span>
#include <vector>

namespace RoboGo::app {
class MatchSceneRoute {
public:
    using Frame = std::array<arena::ReplayMarker, 8>;
    static constexpr int fps = 20;

    static MatchSceneRoute FullMatch() {
        MatchSceneRoute route;
        route.samples_.resize(FullMatchTimeline::playing_length * fps + 1);
        auto surfaces = full_match_floor::offsets;
        for (std::size_t frame=0; frame<route.samples_.size(); ++frame) {
            for (std::size_t i=0; i<FullMatchTimeline::seats.size(); ++i) {
                const int seat = FullMatchTimeline::seats[i];
                const auto p = FullMatchTimeline::Position(seat,static_cast<double>(frame)/fps);
                int& s = surfaces[i];
                if (s+1 < full_match_floor::offsets[i+1] && full_match_floor::samples[s+1].frame == frame) ++s;
                route.samples_[frame][i] = {seat/100,seat%100,
                    static_cast<float>(.5+p.x/28.),static_cast<float>(.5+p.z/15.),
                    0,full_match_floor::samples[s].mm/1000.f};
            }
        }
        return route;
    }
    const Frame& At(std::chrono::steady_clock::duration elapsed) const {
        return samples_[FullMatchTimeline::MediaTime(elapsed).count() / (1000/fps)];
    }
private:
    std::vector<Frame> samples_;
};
} // namespace RoboGo::app
