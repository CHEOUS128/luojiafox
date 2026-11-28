#pragma once
#include "app/field_ping.h"
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace luojiamaster::trial_room {
using Clock = std::chrono::steady_clock;
inline constexpr unsigned short Port = 47267;
enum class Status { Waiting, Ready, Occupied, WrongEvent, HostOffline, RoomChanged };
const char* Describe(Status status);

struct Config {
    bool host = false;
    bool league = false;
    int seat = 0; // Red 1/3/4/9 (commander), or the same number plus 100 for blue.
    std::string address;
    int start_second = 0;
    bool recorded_vehicle = true;
};

class Room {
public:
    using Receive = std::function<void(int seat, std::vector<std::uint8_t>&& frame)>;
    explicit Room(Config config, unsigned short port = Port);
    ~Room();
    Room(const Room&) = delete;
    Room& operator=(const Room&) = delete;

    const Config& Settings() const;
    Status State() const;
    Clock::time_point Epoch() const;
    bool Online(int seat) const;
    std::uint64_t ReceivedFrames(int seat) const;
    // Host roster identity. Available before video arrives; zero when the seat is empty.
    std::uint32_t SourceToken(int seat) const;
    std::uint64_t SentVideoDatagrams() const;
    // UI thread only. The host publishes the same snapshot to seats of one team.
    std::vector<field_ping::Ping> Pings() const;
    bool PlacePing(field_ping::Kind kind, float u, float v, float height = 0);
    bool ConfirmPing(int sender, std::uint32_t id);
    bool WithdrawPing(std::uint32_t id);
    // Called by the local file reader. Only recorded HEVC shards are supported.
    void PublishRecording(std::span<const std::uint8_t> shard);
    // Called by the UI thread; receive callbacks run on that same thread.
    void Poll(const Receive& receive = {});
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
