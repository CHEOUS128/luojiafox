#pragma once

#include "main_window.h"

namespace RoboGo::app {
inline constexpr auto kMatchClockTimeout = std::chrono::seconds(4);
enum class MatchReception { Waiting, Current, Stale };

inline MatchReception MatchClockFreshness(const State &state, std::chrono::steady_clock::time_point now) {
    if (!state.game_status) return MatchReception::Waiting;
    return now - state.cup_clock_received_at >= kMatchClockTimeout ? MatchReception::Stale : MatchReception::Current;
}

inline bool CanShowScoreChange(const State &state, std::chrono::steady_clock::time_point at) {
    return !state.awaiting_clock_recovery && MatchClockFreshness(state, at) == MatchReception::Current &&
           state.game_status->current_stage() == 4 && state.game_status->has_is_paused() && !state.game_status->is_paused();
}

inline void MarkMatchReceptionGap(State &state) {
    if (state.awaiting_clock_recovery) return;
    state.awaiting_clock_recovery = true;
    state.hud_changes = {};
    state.match_notice.reset();
}

// A new subscription or round must not inherit another seat's relative team
// scores, preference receipts, or transient cues. Log sequence IDs stay unique.
inline void ResetMatchSnapshot(State &state, const std::optional<uint32_t> seat, bool keep_video = false) {
    State next{};
    next.competition = state.competition;
    next.test_match_signal_paused = state.test_match_signal_paused;
    next.clean_peer_video = state.clean_peer_video;
    next.round_generation = state.round_generation + 1;
    next.next_log_sequence = state.next_log_sequence;
    if (keep_video) {
        next.official_image_at = state.official_image_at;
        next.industrial_image_at = state.industrial_image_at;
        next.peer_images = std::move(state.peer_images);
    }
    if (seat) next.robot_static_status.emplace().set_robot_id(*seat);
    state = std::move(next);
}

inline void ExpireHudTimers(State &state, std::chrono::steady_clock::time_point now) {
    // Independent publishers can stop even while the clock keeps updating.
    if (state.global_unit_status && state.units_received_at != std::chrono::steady_clock::time_point{} &&
        now - state.units_received_at >= kMatchClockTimeout) {
        state.global_unit_status.reset();
        state.hud_changes.ResetTeamChanges();
        state.hud_changes.history = {};
    }
    if (state.robot_dynamic_status && state.body_received_at != std::chrono::steady_clock::time_point{} &&
        now - state.body_received_at >= kMatchClockTimeout) {
        state.robot_dynamic_status.reset();
        state.hud_changes.own_health = {};
    }
    if (state.match_notice && now >= state.match_notice->until) state.match_notice.reset();
    if (state.robot_module_status && state.modules_received_at != std::chrono::steady_clock::time_point{} &&
        now - state.modules_received_at >= kMatchClockTimeout) state.robot_module_status.reset();
    std::erase_if(state.active_buffs, [now](const BuffWithTimestamp &entry) {
        return now - entry.update_time >= std::chrono::seconds(entry.buff.buff_left_time());
    });
}

inline void ApplyMatchClock(State &state, GameStatus received,
                            std::chrono::steady_clock::time_point at = std::chrono::steady_clock::now()) {
    const bool new_round = received.has_current_round() && state.game_status && state.game_status->has_current_round() &&
                           state.game_status->current_round() != received.current_round();
    if (new_round) {
        std::optional<uint32_t> seat;
        if (state.robot_static_status && state.robot_static_status->has_robot_id()) seat = state.robot_static_status->robot_id();
        ResetMatchSnapshot(state, seat, true);
    } else if (state.awaiting_clock_recovery || MatchClockFreshness(state, at) == MatchReception::Stale) {
        // Periodic topics can arrive before the new clock; those snapshots remain valid.
        state.hud_changes = {};
        state.match_notice.reset();
    }
    state.awaiting_clock_recovery = false;
    state.game_status = std::move(received);
    if (state.game_status->current_stage() != 4 ||
        !state.game_status->has_is_paused() || state.game_status->is_paused()) {
        // A short pause must not resurrect an earlier 520 ms cue on resume.
        state.hud_changes.ResetTeamChanges();
        state.hud_changes.own_health = {};
    }
    if (state.game_status->current_stage() != 4 ||
        !state.game_status->has_stage_countdown_sec() || !state.game_status->has_is_paused())
        state.hud_changes.history = {};
    state.cup_clock_received_at = at;
}

// 2027 protocol §2.2.4: own 1/3/4/7, then opposing 1/3/4/7.
// An incomplete array has no reliable boundary between teams.
inline std::optional<bool> BlueIdentity2027(const std::optional<RobotStaticStatus> &identity) {
    if (!identity || !identity->has_robot_id()) return {};
    const auto id = identity->robot_id();
    if (id >= 1 && id <= 9) return false;
    if (id >= 101 && id <= 109) return true;
    return {};
}

inline std::optional<uint32_t> HealthForTeam2027(std::optional<bool> own_blue,
                                          const std::optional<GlobalUnitStatus> &units,
                                          bool blue, int role) {
    if (!own_blue || !units || units->robot_health_size() != 8) return {};
    constexpr std::array<int, 4> roles{1,3,4,7};
    auto slot = std::find(roles.begin(), roles.end(), role);
    if (slot == roles.end()) return {};
    const int side = *own_blue == blue ? 0 : 4;
    return units->robot_health(side + static_cast<int>(slot - roles.begin()));
}

inline std::optional<uint32_t> Health2027(const std::optional<RobotStaticStatus> &identity,
                                          const std::optional<GlobalUnitStatus> &units, bool blue, int role) {
    return HealthForTeam2027(BlueIdentity2027(identity), units, blue, role);
}

inline constexpr uint32_t kUlStartingControlDegree = 600;

// RMUC 2027 §2.2.4: the base pair is relative to the signed-in team.
inline std::optional<uint32_t> CupBaseHp(const State &state, bool blue) {
    const auto &units = state.global_unit_status;
    const auto own_blue = BlueIdentity2027(state.robot_static_status);
    if (!units || !own_blue) return {};
    if (blue == *own_blue) {
        if (units->has_base_health()) return units->base_health();
    } else if (units->has_enemy_base_health()) {
        return units->enemy_base_health();
    }
    return {};
}

// Wire fields 4 and 9 keep their legacy generated names. In RMUC 2027
// they always refer to the R and B sites, regardless of seat or ownership.
inline std::optional<uint32_t> CupOutpostHp(const State &state, bool b_site) {
    const auto &units = state.global_unit_status;
    if (!units) return {};
    if (b_site) {
        if (units->has_enemy_outpost_health()) return units->enemy_outpost_health();
    } else if (units->has_outpost_health()) {
        return units->outpost_health();
    }
    return {};
}

inline std::optional<uint32_t> ControlForTeam2027(std::optional<bool> own_blue, const State &state, bool blue) {
    const auto &units = state.global_unit_status;
    if (!own_blue || !units) return {};
    if (*own_blue == blue) {
        if (units->has_total_cp_ally()) return units->total_cp_ally();
    } else if (units->has_total_cp_enemy()) {
        return units->total_cp_enemy();
    }
    return {};
}

inline std::optional<uint32_t> ControlDegree2027(const State &state, bool blue) {
    return ControlForTeam2027(BlueIdentity2027(state.robot_static_status), state, blue);
}

inline void ObserveLeagueControl(State &state, std::chrono::steady_clock::time_point at) {
    const auto &game = state.game_status;
    const auto red = ControlDegree2027(state, false), blue = ControlDegree2027(state, true);
    auto &history = state.hud_changes.history;
    if (state.awaiting_clock_recovery || MatchClockFreshness(state, at) != MatchReception::Current ||
        game->current_stage() != 4 || !game->has_stage_countdown_sec() || !game->has_is_paused() ||
        !red || !blue || *red > kUlStartingControlDegree || *blue > kUlStartingControlDegree) {
        history = {};
        return;
    }
    history.Observe(game->stage_countdown_sec(), game->is_paused(), {*red, *blue}, at);
}

// A reading above the *lower rule limit* proves which configuration is active.
// A damaged robot below that limit supplies no new evidence.
inline void ObserveUlHealthCaps(State &state) {
    if (state.competition != Competition::Ul2027) return;
    for (bool blue : {false, true}) {
        const auto heavy = Health2027(state.robot_static_status, state.global_unit_status, blue, 1);
        const auto infantry = Health2027(state.robot_static_status, state.global_unit_status, blue, 3);
        auto &caps = state.ul_roster_caps[blue];
        if (heavy && *heavy > 100 && *heavy <= 450) caps.heavy_at_450 = true;
        if (infantry && *infantry > 300 && *infantry <= 350) caps.infantry_at_350 = true;
    }
}

inline std::optional<uint32_t> HealthCap2027(const State &state, bool blue, int role) {
    const auto &identity = state.robot_static_status;
    if (identity && identity->has_robot_id() &&
        identity->robot_id() == static_cast<uint32_t>(role + (blue ? 100 : 0))) {
        if (identity->has_max_health() && identity->max_health() > 0) return identity->max_health();
        if (role == 3 && identity->has_performance_system_chassis()) {
            if (identity->performance_system_chassis() == 1) return 350;
            if (identity->performance_system_chassis() == 2) return 300;
        }
    }
    const auto &caps = state.ul_roster_caps[blue];
    if (role == 7) return 400;
    if (role == 1 && caps.heavy_at_450) return 450;
    if (role == 1 && state.game_status && state.game_status->has_current_stage() &&
        state.game_status->current_stage() == 3) return 100;
    if (role == 3 && caps.infantry_at_350) return 350;
    return {};
}
} // namespace RoboGo::app
