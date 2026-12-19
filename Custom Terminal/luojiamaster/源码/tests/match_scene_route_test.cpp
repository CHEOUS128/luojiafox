#include "app/match_scene_route.h"
#include <chrono>
#include <iostream>
#include <cmath>

using RoboGo::app::MatchSceneRoute;
using namespace std::chrono_literals;

int main() {
    using Full = RoboGo::app::FullMatchTimeline;
    const auto full = MatchSceneRoute::FullMatch();
    for (int frame=0; frame<Full::round_length*Full::camera_fps; ++frame) {
        const auto t = frame * 50ms;
        const auto clock = Full::At(t);
        const auto& set = full.At(t);
        if (&set != &full.At(t+630s) || clock.round_index != 0 ||
            Full::At(t+630s).round_index != 1 || clock.countdown < 0) return 7;
        for (std::size_t i=0; i<set.size(); ++i) {
            const auto expected = Full::Position(Full::seats[i],clock.playing_seconds);
            if (set[i].team*100 + set[i].number != Full::seats[i] ||
                std::abs((set[i].u-.5)*28.-expected.x) > 1e-5 ||
                std::abs((set[i].v-.5)*15.-expected.z) > 1e-5) return 8;
        }
    }
    if (Full::At(179950ms).countdown != 1 || Full::At(180s).countdown != 15 ||
        Full::At(195s).countdown != 5 || Full::At(200s).countdown != 420 ||
        !Full::At(320s).paused || Full::At(325s).paused || Full::At(325s).countdown != 300 ||
        Full::MediaTime(211750ms) != 11750ms || &full.At(320s) != &full.At(324950ms) ||
        Full::At(625s).stage != 5 || Full::At(630s).stage != 1 || &full.At(-5s)!=&full.At(0s)) return 9;
    const auto ramp = Full::Landmark(212s), zone = Full::Landmark(280s);
    const auto& red4 = full.At(212s)[2];
    if (!ramp || !zone || ramp->u!=red4.u || ramp->v!=red4.v ||
        !(full.At(209s)[2].floor_y < red4.floor_y && red4.floor_y < full.At(216s)[2].floor_y) ||
        Full::Landmark(217s) || Full::Landmark(285s)) return 10;
    std::cout << "PASS full round: 12600 timestamps, 8 local vehicles, pause, wrap, ramp height and map events\n";
}
