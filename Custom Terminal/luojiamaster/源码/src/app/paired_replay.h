#pragma once

#include "app/local_peer_replay.h"
#include "net/teammate_link.h"

namespace RoboGo::app {

// Only used for independent local trial windows. A driver reads its own
// recording once. Every other seat has to receive it over the loopback link.
class PairedReplay {
    using Bytes = std::vector<std::uint8_t>;
    using Sink = std::function<void(int, Bytes &&)>;
    using Revisions = std::array<unsigned, 3>;

public:
    PairedReplay(Competition competition, int seat, Sink sink)
        : seat_(seat), sink_(std::move(sink)) {
        for (const int role : {1, 3, 4, 9}) {
            const int remote = role + (seat > 100 ? 100 : 0);
            auto config = net::TeamSeatLinkConfig(competition, seat, remote, true);
            if (config.seats) routes_.push_back(std::move(config));
        }
        if (routes_.empty()) return;
        worker_ = std::jthread([this](std::stop_token stop) {
            try { Run(stop); }
            catch (const std::exception &error) {
                SPDLOG_ERROR("同机队友视频停止 seat={} error={}", seat_, error.what());
            }
        });
    }

    // Called by the UI. Odd revisions are online. A quick leave + return
    // must still replace that socket, even if both occur during one wait.
    void SetOnline(const std::vector<int> &peers) {
        bool changed = false;
        {
            const std::lock_guard lock(mutex_);
            for (std::size_t i = 0; i < routes_.size(); ++i) {
                const int remote = routes_[i].seats->remote_robot_id;
                const bool online = std::find(peers.begin(), peers.end(), remote) != peers.end();
                if (online == (desired_[i] % 2 != 0)) continue;
                ++desired_[i];
                changed = true;
            }
        }
        if (changed) wake_.notify_one();
    }

    // Each GOP in the three embedded HEVC clips begins with a VPS.
    static bool StartsGroup(std::span<const std::uint8_t> frame) {
        return frame.size() >= 5 && std::memcmp(frame.data(), "\0\0\0\1", 4) == 0 &&
               ((frame[4] >> 1) & 63) == 32;
    }

private:
    void Run(std::stop_token stop) {
        Revisions current{};
        std::array<std::unique_ptr<net::TeammateLink>, 3> links;
        std::array<bool, 3> streaming{};
        std::optional<LocalPeerReplay> source;
        bool opening = false;
        for (;;) {
            Revisions target;
            Bytes frame;
            {
                std::unique_lock lock(mutex_);
                const auto ready = [&] { return desired_ != current || !pending_.empty(); };
                if (opening) wake_.wait_for(lock, stop, std::chrono::milliseconds(25), ready);
                else wake_.wait(lock, stop, ready);
                if (stop.stop_requested()) return;
                target = desired_;
                frame.swap(pending_);
            }
            bool publishing = false, connected = false;
            for (std::size_t i = 0; i < routes_.size(); ++i) {
                const auto &route = routes_[i];
                if (target[i] != current[i]) {
                    // Closing a TCP socket may wait for its thread. Neither the
                    // display nor the other incoming streams wait on this join.
                    links[i].reset();
                    streaming[i] = false;
                    if (target[i] % 2) {
                        links[i] = std::make_unique<net::TeammateLink>(route,
                            [this, i, revision = target[i]](Bytes &&bytes) {
                                {
                                    const std::lock_guard lock(mutex_);
                                    if (desired_[i] != revision) return;
                                }
                                if (sink_) sink_(routes_[i].seats->remote_robot_id, std::move(bytes));
                            });
                    }
                }
                if (!links[i] || !route.peer.port) continue;
                publishing = true;
                if (!links[i]->stats().peer_connected) {
                    streaming[i] = false;
                    continue;
                }
                connected = true;
                if (frame.empty()) continue;
                // A late join waits for the next one without rewinding others.
                if (!streaming[i] && !StartsGroup(frame)) continue;
                streaming[i] = true;
                links[i]->push_frame(frame);
            }
            current = target;
            // Hold the first keyframe until at least one peer has answered.
            // Once playing, never reset other viewers when a late seat joins.
            opening = publishing && !connected && !source;
            if (!publishing) source.reset();
            else if (connected && !source) {
                source.emplace(std::span<const int>(&seat_, 1), [this](std::size_t, Bytes &&bytes) {
                    {
                        const std::lock_guard lock(mutex_);
                        pending_ = std::move(bytes);
                    }
                    wake_.notify_one();
                });
            }
        }
    }

    const int seat_;
    const Sink sink_;
    std::vector<net::TeammateLinkConfig> routes_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    Revisions desired_{};
    Bytes pending_;
    // Destruction joins the worker, source and all network callbacks first.
    std::jthread worker_;
};

} // namespace RoboGo::app
