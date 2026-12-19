#pragma once
#include <chrono>
#include <string_view>

namespace luojiamaster {
// Local team identifiers 9 and 109 never appear in an MQTT login.
constexpr int SourceSeat(int seat) {
    return seat == 9 || seat == 109 ? seat - 3 : seat;
}
constexpr bool LocalEndpoint(std::string_view host) {
    return host == "localhost" || host == "::1" || host == "[::1]" ||
           host.starts_with("127.") || host.starts_with("::ffff:127.");
}
enum class Gate { Offline, NoIdentity, Mismatch, NoRound, Ready };
constexpr Gate SeatGate(bool connected, int seat, int reported, bool has_round) {
    if (!connected || !seat) return Gate::Offline;
    if (!reported) return Gate::NoIdentity;
    if (reported != SourceSeat(seat)) return Gate::Mismatch;
    return has_round ? Gate::Ready : Gate::NoRound;
}
constexpr const char* GateLabel(Gate gate) {
    switch (gate) {
        case Gate::Ready: return "本席已确认";
        case Gate::NoIdentity: return "等待身份";
        case Gate::Mismatch: return "身份不符";
        case Gate::NoRound: return "等待本局赛况";
        default: return "等待连接";
    }
}
struct PointerPulse {
    using Clock = std::chrono::steady_clock;
    int last = 0;
    Clock::time_point since{};
    // The first observation, a focus loss, or closing the desk must not flash either window.
    float Update(int target, Clock::time_point now) {
        if (last != target) {
            since = last && target ? now : Clock::time_point{};
            last = target;
        }
        if (!target || since==Clock::time_point{} || now<since ||
            now-since>=std::chrono::milliseconds(420)) return 0.f;
        return 1.f - std::chrono::duration<float>(now-since).count() / .42f;
    }
};

struct MapPeek {
    using Clock = std::chrono::steady_clock;
    Clock::time_point start{};
    bool tracking = false;
    bool Release(bool pressed, bool released, bool open, bool cancel, Clock::time_point now) {
        if (cancel) { tracking=false; return false; }
        if (pressed) { tracking=!open; start=now; }
        if (!released || !tracking) return false;
        tracking=false;
        return open && now-start >= std::chrono::milliseconds(300);
    }
};
} // namespace luojiamaster
