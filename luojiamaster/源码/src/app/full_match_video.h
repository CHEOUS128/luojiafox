#pragma once
#include "app/application_types.h"
#include "app/trial_room.h"
#include "app/full_match_timeline.h"
#include "app/league_match_timeline.h"
#include "app/match_scene_capture.h"
#include "app/match_scene_route.h"
#include <charconv>
#include <condition_variable>
#include <map>
#include <thread>

namespace RoboGo::app {
inline auto FullMatchDirectory(Competition event) {
    const char* folder = event == Competition::Ul2027 ? "2027高校联盟赛" : "2027超级对抗赛";
    return platform_util::ExecutableDirectory() / platform_util::PathFromUtf8("测试素材/场馆仿真")
        / platform_util::PathFromUtf8(folder) / platform_util::PathFromUtf8("完整赛程");
}
inline int SceneMediaDuration(Competition event) {
    return (event == Competition::Ul2027 ? LeagueMatchTimeline::playing_length : FullMatchTimeline::playing_length) + 1;
}

inline std::map<int, std::uint32_t> ReadFullMatchManifest(Competition event, int only_seat = -1) {
    auto input = platform_util::OpenBinaryInput(platform_util::PathToUtf8(FullMatchDirectory(event) / "manifest.txt"));
    std::map<int, std::uint32_t> result;
    int seat;
    std::string crc;
    while ((input >> std::ws).peek() != std::char_traits<char>::eof()) {
        if (!(input >> seat >> crc))
            throw std::runtime_error("完整赛程的 manifest.txt 含有不完整的岗位记录。");
        std::uint32_t value{};
        const auto converted = std::from_chars(crc.data(), crc.data()+crc.size(), value, 16);
        if (crc.size() != 8 || converted.ec != std::errc{} || converted.ptr != crc.data()+crc.size() ||
            !result.emplace(seat, value).second)
            throw std::runtime_error("完整赛程的录像清单有误，请重新复制素材目录。");
    }
    static constexpr std::array cup{1,3,4,101,103,104};
    const std::span<const int> seats = event == Competition::Ul2027 ?
        std::span<const int>(LeagueMatchTimeline::camera_seats) : std::span<const int>(cup);
    if (result.size() != seats.size() || !input.eof())
        throw std::runtime_error("需要完整赛程目录下的 manifest.txt 和对应全部岗位的录像。");
    for (int id : seats) {
        std::error_code error;
        if (!result.contains(id)) throw std::runtime_error("录像清单缺少岗位 " + std::to_string(id));
        if (only_seat >= 0 && id != only_seat) continue;
        if (!std::filesystem::is_regular_file(FullMatchDirectory(event) /
                (std::to_string(id)+".rbn"), error))
            throw std::runtime_error("完整赛程缺少岗位录像：" + std::to_string(id));
    }
    return result;
}

inline std::shared_ptr<const MatchSceneSession> FullMatchSession(Competition event, int start_second,
        std::shared_ptr<luojiamaster::trial_room::Room> room = {}) {
    if (event != Competition::Uc2027 && event != Competition::Ul2027)
        throw std::invalid_argument("场馆仿真需要选择 2027 赛项");
    const auto round = event == Competition::Ul2027 ? LeagueMatchTimeline::round_length : FullMatchTimeline::round_length;
    if (start_second < 0 || start_second >= round)
        throw std::invalid_argument("起点超出该赛事的一局时长");
    // Selection is still on screen here. Validate each fixture independently
    // so a bad copy reports the exact seat without entering the match window.
    const int only_seat = room ? room->Settings().seat : -1;
    const bool no_files = room && (room->Settings().recorded_vehicle || only_seat % 100 == 9);
    const auto manifest = no_files ? std::map<int, std::uint32_t>{} : ReadFullMatchManifest(event, only_seat);
    for (const auto& [seat, expected] : manifest) {
        if (room && seat != only_seat) continue;
        const auto file = std::to_string(seat)+".rbn";
        try {
            std::uint32_t crc{};
            const auto bytes = ReadMatchSceneCaptureBytes(FullMatchDirectory(event)/file, &crc, SceneMediaDuration(event));
            if (crc != expected) throw std::runtime_error("录像与该车号不匹配");
            (void)local_capture::ReadSample(bytes, std::chrono::seconds(SceneMediaDuration(event)));
        } catch (const std::exception& error) {
            throw std::runtime_error("请重新复制完整赛程/" + file + "：" + error.what());
        }
    }
    auto session = std::make_shared<MatchSceneSession>();
    if (event == Competition::Uc2027) session->route = std::make_shared<MatchSceneRoute>(MatchSceneRoute::FullMatch());
    session->start_second = start_second;
    session->room = std::move(room);
    return session;
}

// One compressed recording per vehicle. The player uses only selected lanes,
// and every consumer uses the same steady-clock match epoch.
class FullMatchVideo {
    using Clock = std::chrono::steady_clock;
    using Sink = std::function<void(unsigned, local_capture::Bytes)>;
    MatchSceneSample sample_;
    Sink sink_;
    std::function<void()> reset_;
    unsigned lane_count_;
    Competition event_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    bool paused_ = false;
    unsigned generation_ = 0;
    std::jthread worker_;  // joins before the packet spans and callbacks expire

    std::uint64_t MediaUs(Clock::duration elapsed) const {
        using namespace std::chrono;
        const auto ms = std::max(milliseconds(0), duration_cast<milliseconds>(elapsed));
        const bool league = event_ == Competition::Ul2027;
        const auto pos = league ? LeagueMatchTimeline::MediaTime(ms) : FullMatchTimeline::MediaTime(ms);
        // A held pose has one second of identical camera exposures. Keep both
        // decoders receiving live frames during preparation, pauses and results.
        const auto moving = [](auto time){ return time.stage == 4 && !time.paused; };
        const bool held = !(league ? moving(LeagueMatchTimeline::At(ms)) : moving(FullMatchTimeline::At(ms)));
        return static_cast<std::uint64_t>((pos.count() + (held ? ms.count() % 1000 : 0)) * 1000);
    }

    void Play(std::stop_token stop, Clock::time_point epoch) {
        using namespace std::chrono;
        std::array<std::size_t,2> next{};
        unsigned seen = 0;
        Clock::time_point last_wake{};
        std::optional<std::uint64_t> previous;
        std::unique_lock lock(mutex_);
        while (!stop.stop_requested()) {
            wake_.wait(lock, stop, [&] { return !paused_; });
            if (stop.stop_requested()) return;
            const auto now = Clock::now();
            const auto target = MediaUs(now - epoch);
            const bool recovering = previous && (seen != generation_ || now-last_wake > milliseconds(200));
            if (!previous || recovering || target < *previous) {
                // A restored lane waits for the next keyframe at the common
                // clock time, never queuing an old GOP to catch up.
                const auto key = (target / 1'000'000 + (recovering && target % 1'000'000 != 0)) * 1'000'000;
                for (unsigned lane=0; lane<lane_count_; ++lane) {
                    const auto& packets = sample_.capture.lanes[lane];
                    next[lane] = static_cast<size_t>(std::lower_bound(packets.begin(), packets.end(), key,
                        [](const auto& p, auto t){ return p.at < t; }) - packets.begin());
                }
                reset_();
                seen = generation_;
            }
            for (unsigned lane=0; lane<lane_count_; ++lane) {
                const auto& packets = sample_.capture.lanes[lane];
                while (next[lane] < packets.size() && packets[next[lane]].at <= target)
                    sink_(lane, packets[next[lane]++].wire);
            }
            previous = target;
            last_wake = now;
            wake_.wait_until(lock, stop, now + milliseconds(10), [&]{ return seen != generation_; });
        }
    }
public:
    FullMatchVideo(Competition event, int seat, std::uint32_t expected, bool two_lanes, Sink sink, std::function<void()> reset)
        : sink_(std::move(sink)), reset_(std::move(reset)), lane_count_(two_lanes ? 2u : 1u), event_(event) {
        const auto path = FullMatchDirectory(event) / (std::to_string(seat)+".rbn");
        sample_.bytes = ReadMatchSceneCaptureBytes(path, &sample_.crc, SceneMediaDuration(event));
        if (sample_.crc != expected) throw std::runtime_error("岗位和录像清单不匹配：" + std::to_string(seat));
        sample_.capture = local_capture::ReadSample(sample_.bytes, std::chrono::seconds(SceneMediaDuration(event)));
    }
    void Start(Clock::time_point epoch) {
        worker_ = std::jthread([this,epoch](std::stop_token stop){ Play(stop,epoch); });
    }
    void SetPaused(bool paused) {
        { std::lock_guard lock(mutex_); paused_ = paused; ++generation_; }
        wake_.notify_all();
    }
};
} // namespace RoboGo::app
