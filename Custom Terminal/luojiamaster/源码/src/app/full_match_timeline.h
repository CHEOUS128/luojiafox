#pragma once

#include "app/scene_round_clock.h"
#include <utility>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>

namespace RoboGo::app {

// Offline fixture. Elapsed time always advances; field time stops at the
// five-second referee pause and after the final whistle.
struct FullMatchTimeline : SceneRoundClock<420,120> {
    static constexpr int ramp_second = 12;
    static constexpr int zone_second = 80;
    static constexpr int camera_fps = 20;
    static constexpr std::array seats{1,3,4,7,101,103,104,107};

    static constexpr std::array<std::pair<int,const char*>,6> chapters{{
        {0,"从准备开始"}, {start_second-2,"开赛前"}, {start_second+ramp_second-3,"红 4 过坡前"},
        {start_second+zone_second-3,"阵地变化前"}, {pause_second-3,"暂停前"}, {settlement_second-3,"结算前"}
    }};
    struct LandmarkCue { float u, v; const char* label; };
    struct Point { double x, z; };
    struct SiteChange { int at, event_id; const char* param; const char* label; };

    static std::array<SiteChange,6> SiteChanges(std::int64_t round) {
        return {{{60,7,"2","蓝方临时控制 R 基地阵地"},
                 {zone_second,7,"1","红方完全控制 R 基地阵地"},
                 {95,8,"2","红方临时控制 B 基地阵地"},
                 {180,8,"1","蓝方完全控制 B 基地阵地"},
                 {260,7,"2","蓝方临时控制 R 基地阵地"},
                 {round % 3 == 1 ? 350 : 300,7,"1","红方完全控制 R 基地阵地"}}};
    }

    // Source of both the authored camera poses and the in-client map positions.
    // Coordinates are in metres in the lightweight venue model, X right, Z down on plan.
    static Point Position(int seat, double playing_seconds);
    static std::optional<LandmarkCue> Landmark(Duration elapsed);
};

inline FullMatchTimeline::Point FullMatchTimeline::Position(int seat, double seconds) {
    struct Knot { double t, x, z; };
    static constexpr Knot heavy[]{
        {0,-8.3,2.8},{1,-8.3,2.8},{23,-7.2,2.4},{50,-8.3,1.5},
        {72,-10.15,1.4},{90,-10.15,1.4},{120,-9,2},{121,-9,2},
        {165,-7.75,1.85},{223,-7.4,1.20},{280,-6.7,1.2},{312,-7.1,2.6},
        {365,-8.1,2.7},{411,-8.7,2.2},{420,-8.8,2.2}};
    static constexpr Knot infantry3[]{
        {0,-8.4,.82},{1,-8.4,.82},{8,-6.6,1.55},{12,-6,1.65},
        {22,-5.3,1.48},{50,-5.7,-.3},{78,-6,-1.1},{120,-5.8,-1.4},{121,-5.8,-1.4},
        {168,-5.7,.35},{208,-6.2,1.7},{265,-7.4,1.3},{300,-7.8,.2},
        {342,-6.3,-1.4},{382,-6.05,-1.70},{420,-6.8,-2.1}};
    static constexpr Knot infantry4[]{
        {0,-7.8,-.6},{1,-7.8,-.6},{6,-5.45,.8},{9,-5.1,.8},{12,-4.55,.8},
        {16,-3.9,.8},{27,-3.5,.8},{54,-4.0,1.4},{85,-4.1,2.05},
        {120,-3.63,2.2},{121,-3.63,2.2},{175,-4.2,.9},{212,-5.4,.8},
        {260,-6.35,-.10},{304,-6.75,-1.1},{340,-5.7,0},{378,-4.4,.78},{420,-3.6,.8}};
    static constexpr Knot sentry[]{
        {0,-9.1,-2.0},{1,-9.1,-2.0},{42,-8.75,-1.8},{85,-8.4,-2.1},
        {120,-8.05,-2.4},{121,-8.05,-2.4},{190,-8.3,-2.8},{245,-9.2,-2.6},
        {305,-9.5,-2.2},{360,-9.1,-1.9},{420,-8.9,-2.05}};
    std::span<const Knot> track;
    switch (seat % 100) {
    case 1: track = heavy; break;
    case 3: track = infantry3; break;
    case 4: track = infantry4; break;
    case 7: track = sentry; break;
    default: throw std::invalid_argument("unknown fixture role");
    }
    // Mirror the blue route around the field centre. The two sides have
    // distinct positions, footage and seat IDs, including 3 and 4.
    const double side = seat >= 100 ? -1. : 1.;
    seconds = std::clamp(seconds, 0., static_cast<double>(playing_length));
    const auto hi = std::upper_bound(track.begin(), track.end(), seconds,
        [](double t,const Knot& waypoint) { return t < waypoint.t; });
    if (hi == track.end()) return {side*track.back().x,side*track.back().z};
    const auto& lo = *(hi - 1);
    const double t = (seconds-lo.t)/(hi->t-lo.t);
    const double f = t*t*(3.-2.*t);
    return {side*(lo.x + (hi->x-lo.x)*f),side*(lo.z + (hi->z-lo.z)*f)};
}

inline std::optional<FullMatchTimeline::LandmarkCue> FullMatchTimeline::Landmark(Duration elapsed) {
    const auto time = At(elapsed);
    if (time.stage != 4) return {};
    if (time.playing_seconds >= ramp_second && time.playing_seconds < ramp_second + 5) {
        const auto point = Position(4,ramp_second);
        return LandmarkCue{float(.5+point.x/28.),float(.5+point.z/15.),"红 4 过坡"};
    }
    for (auto change : SiteChanges(time.round_index)) {
        if (time.playing_seconds >= change.at && time.playing_seconds < change.at + 5) {
            const double x = change.event_id == 7 ? -11.55 : 11.55;
            return LandmarkCue{float(.5+x/28.),.5f,change.label};
        }
    }
    return {};
}

} // namespace RoboGo::app
