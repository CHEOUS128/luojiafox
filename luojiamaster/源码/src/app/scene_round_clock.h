#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>

namespace RoboGo::app {
// Short recorded fixtures; the scene timelines below cover full rounds.
inline constexpr int kTrialRoundSeconds = 39;
inline constexpr int kCupTrialPreparationSeconds = 25;
inline constexpr int kCupTrialPeriod = kCupTrialPreparationSeconds + kTrialRoundSeconds;
// Local scenario time only. Playback continues through a scripted hold, while
// the scoreboard clock and the camera position stay at the same match instant.
template<int PlayingSeconds, int PauseAt>
struct SceneRoundClock {
    using Duration = std::chrono::steady_clock::duration;
    static constexpr int start_second = 200;
    static constexpr int pause_second = start_second + PauseAt;
    static constexpr int pause_length = 5;
    static constexpr int playing_length = PlayingSeconds;
    static constexpr int settlement_second = start_second + playing_length + pause_length;
    static constexpr int round_length = settlement_second + 5;
    struct RoundTime {
        std::int64_t round_index;
        int second;
        double playing_seconds;
        int stage, countdown;
        bool paused;
    };
    static std::int64_t Milliseconds(Duration elapsed) {
        return std::max<std::int64_t>(0, std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
    }
    static std::chrono::milliseconds MediaTime(Duration elapsed) {
        const auto wall = Milliseconds(elapsed) % (round_length * 1000);
        const auto stopped = std::clamp<std::int64_t>(wall - pause_second * 1000, 0, pause_length * 1000);
        return std::chrono::milliseconds(std::clamp<std::int64_t>(
            wall - start_second * 1000 - stopped, 0, playing_length * 1000));
    }
    static RoundTime At(Duration elapsed) {
        const auto total = Milliseconds(elapsed) / 1000;
        const int second = static_cast<int>(total % round_length);
        const auto active = MediaTime(elapsed);
        const int stage = second < 180 ? 1 : second < 195 ? 2 : second < start_second ? 3 :
                          second < settlement_second ? 4 : 5;
        const int left = stage == 1 ? 180 - second : stage == 2 ? 195 - second :
                         stage == 3 ? start_second - second : stage == 4 ?
                         playing_length - static_cast<int>(active.count() / 1000) : 0;
        return {total / round_length, second, active.count()/1000., stage, left,
                second >= pause_second && second < pause_second + pause_length};
    }

};
} // namespace RoboGo::app
