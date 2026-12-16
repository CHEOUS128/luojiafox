#pragma once

#include "app/match_values.h"
#include "arena/replay_marker.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <vector>

namespace RoboGo::app {
using PositionTime = std::chrono::steady_clock::time_point;

// Display policies use the arrival clock, independently of video or game pauses.
inline bool MatchDisplayBlocked(const State& state, PositionTime now) {
    return state.mismatched_seat != 0 || now < state.display_blocked_until;
}

inline std::string MatchDisplayBlockLabel(const State& state, PositionTime now) {
    if (state.mismatched_seat)
        return "身份不符  ·  登录 ID " + std::to_string(state.requested_seat) +
               "  /  收到 ID " + std::to_string(state.mismatched_seat) + "  ·  等待本席数据";
    const auto remaining = std::chrono::ceil<std::chrono::seconds>(state.display_blocked_until-now);
    return "黄牌遮挡  ·  " + std::to_string(remaining.count()) + " 秒后恢复";
}

inline bool CurrentMatchSeat(const State& state, PositionTime now) {
    return state.seat_confirmed && state.robot_static_status && state.robot_static_status->has_robot_id() &&
           now >= state.cup_clock_received_at &&
           !state.awaiting_clock_recovery && MatchClockFreshness(state, now) == MatchReception::Current &&
           state.game_status->current_stage() == 4 && state.game_status->current_round() > 0;
}

// PenaltyInfo is seat-relative. Do not infer blackout from the event log,
// a teammate's penalty, or a mechanism event without a duration for this seat.
inline void ApplySeatPenalty(State& state, const PenaltyInfo& info, PositionTime at) {
    if (!CurrentMatchSeat(state, at) || !info.penalty_effect_sec() ||
        (info.penalty_type() != 1 && info.penalty_type() != 2)) return;
    switch (state.robot_static_status->robot_id()) {
    case 1: case 3: case 101: case 103: break;
    case 4: case 104: if (state.competition != Competition::Uc2027) return; break;
    default: return;
    }
    // New cards stack. Repeated delivery of a numbered card must not extend it.
    if (info.total_penalty_num()) {
        if (info.total_penalty_num() <= state.display_penalty_count) return;
        state.display_penalty_count = info.total_penalty_num();
    }
    state.display_blocked_until = std::max(at, state.display_blocked_until) +
                                  std::chrono::seconds(info.penalty_effect_sec());
    state.radar_info_to_client.reset();
}

inline bool ReceiveCupPositions(const State& state, PositionTime now) {
    if (state.competition != Competition::Uc2027 || !CurrentMatchSeat(state, now) ||
        MatchDisplayBlocked(state, now)) return false;
    switch (state.robot_static_status->robot_id()) {
    // Internal commander IDs 9/109 must never authorize a spectator feed.
    case 1: case 3: case 4: case 6:
    case 101: case 103: case 104: case 106: return true;
    default: return false;
    }
}

// A report is one complete snapshot. Never compact missing slots before
// assigning team/number, or carry a missing car over from an earlier report.
inline void ApplyOfficialPositions(State& state, RadarInfoToClient report, PositionTime at) {
    if (at < state.radar_received_at) return;
    state.radar_received_at = at;
    state.radar_info_to_client.reset();
    if (report.robots_info_size() != 8 || !ReceiveCupPositions(state, at)) return;
    state.radar_info_to_client = std::move(report);
}

inline std::vector<arena::ReplayMarker> OfficialMarkers(const State& state, int team, PositionTime now) {
    std::vector<arena::ReplayMarker> out;
    if (!ReceiveCupPositions(state, now) || !state.radar_info_to_client ||
        state.radar_info_to_client->robots_info_size() != 8 ||
        (state.robot_static_status->robot_id() >= 100 ? 1 : 0) != team ||
        now < state.radar_received_at || now - state.radar_received_at >= std::chrono::seconds(3)) return out;

    // 2027 §2.2.19: opposing 1/3/4/7 FIRST (unlike GlobalUnitStatus), then own side.
    // Centimetres. The 28 x 15 m viewer assumes red at left and Y up from the
    // bottom left. Verify the origin against the official client before field use.
    constexpr std::array<int, 4> numbers{1,3,4,7};
    constexpr unsigned field_cm_x = 2800, field_cm_y = 1500;
    const int age = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(now-state.radar_received_at).count());
    out.reserve(8);
    for (int i = 0; i < 8; ++i) {
        const auto& p = state.radar_info_to_client->robots_info(i);
        if (!p.has_target_pos_x() || !p.has_target_pos_y() || p.is_high_light() > 2) continue;
        const auto x = p.target_pos_x(), y = p.target_pos_y();
        if ((!x && !y) || x > field_cm_x || y > field_cm_y) continue;
        out.push_back({i < 4 ? 1-team : team, numbers[i % 4],
                       static_cast<float>(x)/field_cm_x, 1.f-static_cast<float>(y)/field_cm_y,
                       age, 0.f, p.is_high_light()});
    }
    return out;
}
} // namespace RoboGo::app
