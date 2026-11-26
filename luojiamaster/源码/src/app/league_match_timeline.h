#pragma once
#include "app/scene_round_clock.h"
#include <array>
#include <utility>

namespace RoboGo::app {
// RMUL local recording script. Times below are seconds of active play.
// Each team's occupied zone costs the other team one point per second.
// Blue 3 loses ten team points on elimination, then returns after five seconds.
struct LeagueMatchTimeline : SceneRoundClock<300,120> {
    static constexpr int red_zone_from=30, red_zone_until=60;
    static constexpr int blue_zone_from=90, blue_zone_until=126;
    static constexpr int damage=58, eliminated=180, revived=185;
    // Local referee samples for the two heavy seats, in seconds of active play.
    static constexpr int red_capacity_change=32, blue_capacity_change=60;
    static constexpr int initial_heavy_hp=100, upgraded_heavy_cap=450;
    static constexpr std::array<int,4> camera_seats{1,3,101,103};
    static constexpr std::array<std::pair<int,const char*>,6> chapters{{
        {0,"从准备开始"}, {start_second-2,"开赛前"}, {start_second+red_zone_from-2,"红方占区前"},
        {start_second+damage-2,"蓝方步兵掉血前"}, {pause_second-3,"暂停前"}, {settlement_second-3,"结算前"}
    }};
    static int Control(bool blue, int played) {
        const int from = blue ? red_zone_from : blue_zone_from;
        const int until = blue ? red_zone_until : blue_zone_until;
        return 600 - std::clamp(played-from,0,until-from) - (blue && played>=eliminated ? 10 : 0);
    }
    static int Health(int id, int maximum, int played) {
        // A higher reported limit does not grant the vehicle additional health.
        if (id % 100 == 1) return initial_heavy_hp;
        if (id != 103 || played < damage) return maximum;
        if (played < eliminated) return 150;
        if (played < revived) return 0;
        return maximum / 5;
    }
};
} // namespace RoboGo::app
