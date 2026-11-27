#pragma once
#include "app/match_values.h"

namespace RoboGo::app {
// RMUC 2027 protocol §2.2.4. R and B refer to the original sites throughout
// the match. The same field numbers have different meanings in the 2026 game.
struct CupZone {
    std::optional<bool> blue;
    bool temporary = false;
};

struct CupZones {
    // R outpost, B outpost, R base, B base.
    std::array<CupZone,4> site{};
    bool stale = false;

    std::optional<bool> PairOwner(size_t first) const {
        const auto a = site[first].blue, b = site[first+1].blue;
        return !stale && a && b && a == b ? a : std::nullopt;
    }
};

inline CupZones ReadCupZones(const State& state, std::optional<bool> seat_blue,
                             std::chrono::steady_clock::time_point now) {
    CupZones zones;
    if (state.competition != Competition::Uc2027 || !seat_blue || !state.global_unit_status) return zones;
    const auto& units = *state.global_unit_status;
    zones.stale = state.units_received_at == std::chrono::steady_clock::time_point{} ||
                  now < state.units_received_at || now-state.units_received_at >= kMatchClockTimeout;
    if (zones.stale) return zones;
    const auto outpost = [&](uint32_t value) -> CupZone {
        if (value < 1 || value > 4) return {};
        return {value <= 2 ? *seat_blue : !*seat_blue, value == 2 || value == 3};
    };
    if (units.has_outpost_status()) zones.site[0] = outpost(units.outpost_status());
    if (units.has_enemy_outpost_status()) zones.site[1] = outpost(units.enemy_outpost_status());
    const auto base = [](bool home_blue, uint32_t value) -> CupZone {
        if (value != 1 && value != 2) return {};
        return {value == 1 ? home_blue : !home_blue, value == 2};
    };
    if (units.has_base_shield()) zones.site[2+int(*seat_blue)] = base(*seat_blue, units.base_shield());
    if (units.has_enemy_base_shield()) zones.site[2+int(!*seat_blue)] = base(!*seat_blue, units.enemy_base_shield());
    return zones;
}

inline CupZones ReadCupZones(const State& state) {
    return ReadCupZones(state, BlueIdentity2027(state.robot_static_status), std::chrono::steady_clock::now());
}
} // namespace RoboGo::app
