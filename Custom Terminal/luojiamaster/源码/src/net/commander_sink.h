#pragma once

#include "net/teammate_link.h"

namespace RoboGo::net {
// This extra output never creates a third operator video slot. The operator
// publishes the existing compressed feed, without a second encode or decoder.
class CommanderSink {
public:
    void Start(app::Competition competition, int seat, bool loopback, bool inverted) {
        Stop();
        auto config = OfficialSeatLinkConfig(competition, seat, seat > 100 ? 109 : 9, loopback);
        if (!config.seats || !config.peer.port || config.listen_port) return;
        auto next = std::make_unique<TeammateLink>(std::move(config), TeammateLink::FrameHandler{});
        next->set_local_inverted(inverted);
        const std::lock_guard lock(mutex_);
        link_.swap(next);
    }

    void Stop() {
        std::unique_ptr<TeammateLink> previous;
        {
            const std::lock_guard lock(mutex_);
            previous.swap(link_);
        }
        // Joining a network worker must never hold the publisher lock.
    }

    void Publish(const std::vector<std::uint8_t> &frame) {
        const std::lock_guard lock(mutex_);
        if (link_) link_->push_frame(frame);
    }

    void SetInverted(bool enabled) {
        const std::lock_guard lock(mutex_);
        if (link_) link_->set_local_inverted(enabled);
    }

    [[nodiscard]] TeammateLinkStats Stats() const {
        const std::lock_guard lock(mutex_);
        return link_ ? link_->stats() : TeammateLinkStats{};
    }

private:
    mutable std::mutex mutex_;
    std::unique_ptr<TeammateLink> link_;
};
} // namespace RoboGo::net
