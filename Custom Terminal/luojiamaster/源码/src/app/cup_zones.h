#pragma once
#include "app/match_values.h"

namespace RoboGo::app {
// RMUC 2027 protocol §2.2.4. R and B refer to the original sites throughout
// the match. The same field numbers have different meanings in the 2026 game.
inline constexpr int kCupActivationSeconds = 5;  // 2027 RMUC table 5-21.
struct CupActivation {
    bool blue;
    int seconds;
};

struct CupZone {
    std::optional<bool> blue;
    bool temporary = false;
    float pulse = 0.f;  // 1 to 0 once per actual change of team, shared by all views.
    std::optional<CupActivation> activation{};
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

// Packet order is fixed R/B for outposts, relative friendly/opposing for bases.
// Keep timestamps in that order so the receiver needs no robot ID (commander).
inline std::array<CupZone,4> DecodeCupSites(const GlobalUnitStatus& units, bool seat_blue) {
    std::array<CupZone,4> sites{};
    const auto outpost = [seat_blue](uint32_t value) -> CupZone {
        if (value < 1 || value > 4) return {};
        return {value <= 2 ? seat_blue : !seat_blue, value == 2 || value == 3};
    };
    if (units.has_outpost_status()) sites[0] = outpost(units.outpost_status());
    if (units.has_enemy_outpost_status()) sites[1] = outpost(units.enemy_outpost_status());
    const auto base = [](bool home_blue, uint32_t value) -> CupZone {
        if (value != 1 && value != 2) return {};
        return {value == 1 ? home_blue : !home_blue, value == 2};
    };
    if (units.has_base_shield()) sites[2] = base(seat_blue, units.base_shield());
    if (units.has_enemy_base_shield()) sites[3] = base(!seat_blue, units.enemy_base_shield());
    return sites;
}

inline void TrackCupOwnership(State& state, const GlobalUnitStatus& next,
                              std::chrono::steady_clock::time_point at) {
    auto& changed = state.cup_owner_changed_at;
    if (state.competition != Competition::Uc2027 || !state.global_unit_status ||
        state.units_received_at == std::chrono::steady_clock::time_point{} ||
        at < state.units_received_at || at-state.units_received_at >= kMatchClockTimeout) {
        changed = {};
        return;
    }
    // Only equality matters here. Use the same side for both packets.
    const auto before = DecodeCupSites(*state.global_unit_status,false);
    const auto after = DecodeCupSites(next,false);
    for (size_t i=0; i<changed.size(); ++i) {
        if (!before[i].blue || !after[i].blue) changed[i] = {};
        else if (before[i].blue != after[i].blue) changed[i] = at;
    }
}

// Protocol §2.2.6. IDs 3..6 always refer to R/B outposts then R/B bases.
// The sign identifies the advancing team relative to the viewer. Never infer
// progress from ownership, elapsed wall time, or a zero/invalid reading.
inline void ReadCupActivation(CupZones& zones, const State& state, bool seat_blue,
                              std::chrono::steady_clock::time_point now) {
    if (!state.global_special_mechanism || state.awaiting_clock_recovery ||
        MatchClockFreshness(state,now) != MatchReception::Current ||
        state.game_status->current_stage() != 4 ||
        state.cup_mechanism_at == std::chrono::steady_clock::time_point{} ||
        now < state.cup_mechanism_at || now-state.cup_mechanism_at >= kMatchClockTimeout) return;
    const auto& data = *state.global_special_mechanism;
    if (data.mechanism_id_size() != data.mechanism_time_sec_size()) return;
    std::array<bool,4> seen{};
    for (int i=0; i<data.mechanism_id_size(); ++i) {
        const auto id = data.mechanism_id(i);
        if (id < 3 || id > 6) continue;
        const size_t site = id-3;
        auto& zone = zones.site[site];
        if (std::exchange(seen[site],true)) {
            zone.activation.reset();  // conflicting entries are ambiguous for this site only
            continue;
        }
        const int seconds = data.mechanism_time_sec(i);
        if (!zone.blue || !seconds || seconds < -kCupActivationSeconds || seconds > kCupActivationSeconds) continue;
        const size_t source = site >= 2 && seat_blue ? 5-site : site;
        if (state.cup_mechanism_at < state.cup_owner_changed_at[source]) continue;
        zone.activation = CupActivation{seconds > 0 ? seat_blue : !seat_blue, std::abs(seconds)};
    }
}

inline CupZones ReadCupZones(const State& state, std::optional<bool> seat_blue,
                             std::chrono::steady_clock::time_point now) {
    CupZones zones;
    if (state.competition != Competition::Uc2027 || !seat_blue) return zones;
    const auto missing = std::chrono::steady_clock::time_point{};
    if (!state.global_unit_status && state.units_received_at == missing) return zones;
    zones.stale = !state.global_unit_status || state.units_received_at == missing ||
                  now < state.units_received_at || now-state.units_received_at >= kMatchClockTimeout;
    if (zones.stale) return zones;
    zones.site = DecodeCupSites(*state.global_unit_status,*seat_blue);
    constexpr auto duration = std::chrono::milliseconds(900);
    for (size_t i=0; i<zones.site.size(); ++i) {
        const auto at = state.cup_owner_changed_at[i];
        if (zones.site[i].blue && at != missing && now >= at && now-at < duration)
            zones.site[i].pulse = 1.f - std::chrono::duration<float>(now-at) / duration;
    }
    if (*seat_blue) std::swap(zones.site[2],zones.site[3]);
    ReadCupActivation(zones,state,*seat_blue,now);
    return zones;
}

inline CupZones ReadCupZones(const State& state) {
    return ReadCupZones(state, BlueIdentity2027(state.robot_static_status), std::chrono::steady_clock::now());
}
} // namespace RoboGo::app
