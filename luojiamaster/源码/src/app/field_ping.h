#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

namespace luojiamaster::field_ping {
using Clock = std::chrono::steady_clock;
enum class Kind : std::uint8_t { Mark, Gather, Attack, Retreat };
inline constexpr auto Lifetime = std::chrono::seconds(12);
inline constexpr std::array Seats{1, 3, 4, 9, 101, 103, 104, 109};

inline int SeatIndex(int seat) {
    const auto it = std::find(Seats.begin(), Seats.end(), seat);
    return it == Seats.end() ? -1 : static_cast<int>(it - Seats.begin());
}
inline bool Valid(Kind kind, float u, float v, float height) {
    return kind <= Kind::Retreat && u >= 0 && u <= 1 && v >= 0 && v <= 1 &&
           height >= -8.f && height <= 16.f;
}
struct Ping {
    int sender = 0;
    std::uint32_t id = 0;
    Kind kind = Kind::Mark;
    float u = 0, v = 0, height = 0;
    Clock::time_point created{};
    std::uint8_t acknowledgements = 0;
    std::uint8_t displayed = 0;
    bool sent = false;
    bool sample = false;

    bool DisplayedBy(int seat) const {
        const auto i = SeatIndex(seat);
        return i >= 0 && (displayed & (1u << i));
    }

    bool SeenBy(int seat) const {
        const auto i = SeatIndex(seat);
        return i >= 0 && (acknowledgements & (1u << i));
    }
};

class Board {
    std::array<std::optional<Ping>, Seats.size()> marks_{};
    std::uint32_t sequence_ = 0;
public:
    Ping* Current(int sender, Clock::time_point now) {
        const int i = SeatIndex(sender);
        if (i < 0 || !marks_[i] || now - marks_[i]->created >= Lifetime) return nullptr;
        return &*marks_[i];
    }
    bool Display(int actor, int sender, std::uint32_t id, Clock::time_point now = Clock::now()) {
        auto* mark = Current(sender, now);
        const int i = SeatIndex(actor);
        if (!mark || mark->id != id || i < 0 || sender == actor || actor / 100 != sender / 100 ||
            mark->DisplayedBy(actor)) return false;
        mark->displayed |= static_cast<std::uint8_t>(1u << i);
        return true;
    }
    std::vector<Ping> Active(Clock::time_point now = Clock::now()) const {
        std::vector<Ping> result;
        for (const auto& mark : marks_)
            if (mark && now - mark->created < Lifetime) result.push_back(*mark);
        return result;
    }
    bool Place(int sender, Kind kind, float u, float v, float height = 0,
               Clock::time_point now = Clock::now()) {
        const int i = SeatIndex(sender);
        if (i < 0 || !Valid(kind, u, v, height)) return false;
        if (++sequence_ == 0) ++sequence_;
        marks_[i] = Ping{sender,sequence_,kind,u,v,height,now,0};
        return true;
    }
    bool Confirm(int actor, int sender, std::uint32_t id, Clock::time_point now = Clock::now()) {
        const int i = SeatIndex(sender), a = SeatIndex(actor);
        if (a < 0 || i < 0 || actor == sender || actor / 100 != sender / 100) return false;
        auto& mark = marks_[i];
        if (!mark || mark->id != id || now - mark->created >= Lifetime || mark->SeenBy(actor)) return false;
        mark->acknowledgements |= static_cast<std::uint8_t>(1u << a);
        return true;
    }
    bool Withdraw(int actor, std::uint32_t id, Clock::time_point now = Clock::now()) {
        const auto i = SeatIndex(actor);
        if (i < 0 || !marks_[i] || marks_[i]->id != id || now - marks_[i]->created >= Lifetime) return false;
        marks_[i].reset();
        return true;
    }
    void ForgetSeat(int seat) {
        const auto i = SeatIndex(seat);
        if (i < 0) return;
        marks_[i].reset();
        for (auto& mark : marks_)
            if (mark) {
                mark->acknowledgements &= static_cast<std::uint8_t>(~(1u << i));
                mark->displayed &= static_cast<std::uint8_t>(~(1u << i));
            }
    }
    void Clear() { marks_ = {}; }
};
}
