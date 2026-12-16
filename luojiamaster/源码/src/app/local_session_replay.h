#pragma once

#include "app/local_session_capture.h"
#include "embedded_ul_capture.h"
#include <condition_variable>
#include <thread>

namespace RoboGo::app {

// Supplies the two recorded wire formats at their recorded times. The caller
// owns the very same receive queues used by the official UDP/MQTT callbacks.
class LocalSessionReplay {
public:
    using PacketSink = std::function<void(unsigned lane, local_capture::Bytes payload)>;
    using MatchTick = std::function<void(int)>;
    using Clock = std::chrono::steady_clock;
    LocalSessionReplay(PacketSink sink, std::function<void(unsigned)> rewind)
        : embedded_sample_(ReadLoop()),
          sink_(std::move(sink)), rewind_(std::move(rewind)) {}

    void Start(Clock::time_point start, MatchTick match_tick) {
        if (worker_.joinable()) return;
        worker_ = std::jthread([this, start, tick = std::move(match_tick)](std::stop_token stop) {
            try {
                Play(stop, start, tick);
            } catch (const std::exception &error) {
                SPDLOG_ERROR("本地双路录流已停止 message={}", error.what());
            }
        });
    }

private:
    static local_capture::Capture ReadLoop() {
        auto sample = local_capture::ReadSample({embedded_ul_capture_data, embedded_ul_capture_data_len});
        // This capture starts mid-GOP on both lanes. In this fixture each HEVC
        // keyframe starts with VPS (UDP shard 0), each H.264 keyframe with SPS
        // (4-byte inner header). Loop between those boundaries without changing
        // packet contents, order, relative timestamps or the original fixture.
        std::uint64_t period = 0;
        for (unsigned lane = 0; lane < sample.lanes.size(); ++lane) {
            auto &packets = sample.lanes[lane];
            size_t first = packets.size(), last = 0;
            for (size_t i = 0; i < packets.size(); ++i) {
                const auto p = packets[i].data;
                if (lane == 0 && (p[2] != 0 || p[3] != 0)) continue;
                const auto nal = p.subspan(lane == 0 ? 8 : 4);
                if (nal.size() < 5 || std::memcmp(nal.data(), "\0\0\0\1", 4) != 0) continue;
                if (lane == 0 ? ((nal[4] >> 1) & 63) != 32 : (nal[4] & 31) != 7) continue;
                // Shard 1 of the first HEVC keyframe actually arrived before shard 0.
                size_t begin = i;
                while (lane == 0 && begin > 0 &&
                       std::memcmp(packets[begin - 1].data.data(), p.data(), 2) == 0) --begin;
                first = std::min(first, begin);
                last = begin;
            }
            if (first >= last) throw std::runtime_error("本地实录缺少可循环的关键帧");
            period = std::max(period, packets[last].at - packets[first].at);
            packets.resize(last);
            packets.erase(packets.begin(), packets.begin() + first);
        }
        // A shared period keeps the views in sync. Their keyframes are ~295 ms
        // apart, so a lane rewinds only when its own next keyframe is due.
        const auto origin = std::min(sample.lanes[0].front().at, sample.lanes[1].front().at);
        for (auto &lane : sample.lanes)
            for (auto &packet : lane) packet.at -= origin;
        sample.period = local_capture::Microseconds(period);
        return sample;
    }

    void Play(std::stop_token stop, Clock::time_point start, const MatchTick &match_tick) {
        std::array<Clock::time_point, 2> epochs{start, start};
        int next_second = 0;
        std::array<size_t, 2> next{};
        const auto &sample = embedded_sample_;
        const auto &lanes = sample.lanes;
        const auto packet_due = [&](unsigned lane) {
            return epochs[lane] + local_capture::Microseconds(lanes[lane][next[lane]].at);
        };
        while (!stop.stop_requested()) {
            const unsigned lane = packet_due(0) <= packet_due(1) ? 0 : 1;
            const auto &packet = lanes[lane][next[lane]];
            const auto video_due = packet_due(lane);
            const auto tick_due = match_tick ? start + std::chrono::seconds(next_second) : Clock::time_point::max();
            const auto due = std::min(tick_due, video_due);
            {
                std::unique_lock lock(wait_mutex_);
                wake_.wait_until(lock, stop, due, [] { return false; });
            }
            if (stop.stop_requested()) return;
            const auto now = Clock::now();
            if (now - due > std::chrono::milliseconds(200)) {
                next = {};
                epochs.fill(now);
                if (match_tick) {
                    const auto current = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(now - start).count());
                    if (current >= next_second) {
                        match_tick(current);
                        next_second = current + 1;
                    }
                }
                continue;
            }
            if (tick_due <= video_due) {
                match_tick(next_second++);
                continue;
            }
            if (next[lane] == 0 && epochs[lane] != start) rewind_(lane);
            const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(now - start).count();
            const bool interrupted = lane == 0 ? seconds >= 16 && seconds < 18
                                               : seconds >= 20 && seconds < 26;
            if (!interrupted) sink_(lane, packet.wire);
            if (++next[lane] == lanes[lane].size()) {
                next[lane] = 0;
                epochs[lane] += sample.period;
            }
        }
    }

    local_capture::Capture embedded_sample_;
    PacketSink sink_;
    std::function<void(unsigned)> rewind_;
    std::mutex wait_mutex_;
    std::condition_variable_any wake_;
    // Last member: stop and join before callbacks or fixture metadata are destroyed.
    std::jthread worker_;
};

} // namespace RoboGo::app
