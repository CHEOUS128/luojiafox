#pragma once

#include "app/application_types.h"
#include "app/cup_role_status.h"
#include "app/full_match_timeline.h"
#include "app/league_match_timeline.h"

namespace RoboGo::app {

using TrialMessageSink = std::function<void(const std::string &, const std::string &)>;

inline int DefaultUlChassis(int id) { return id == 103 ? 1 : 2; }

// Local referee records the chosen infantry chassis during the countdown.
// Later clicks receive the already locked setting, as in the 3V3 rules.
struct UlTrialLoadout {
    int robot = 0, round = -1, chassis = 0;
    bool locked = true;

    void SetPhase(int id, int next_round, bool after_selection, int preset) {
        if (id != robot || next_round != round) {
            robot = id;
            round = next_round;
            chassis = preset;
        }
        locked = after_selection;
    }

    void Advance(int id, int second) {
        SetPhase(id, second / kTrialRoundSeconds, second % kTrialRoundSeconds >= 3, DefaultUlChassis(id));
    }

    void AdvanceFull(int id, int second) {
        const auto time = LeagueMatchTimeline::At(std::chrono::seconds(second));
        SetPhase(id, static_cast<int>(time.round_index), time.stage >= 4, 1);
    }

    std::optional<std::string> Reply(const std::string &topic, const std::string &payload) {
        if ((robot != 3 && robot != 103) || topic != "RobotPerformanceSelectionCommand") return {};
        RobotPerformanceSelectionCommand request;
        if (!request.ParseFromString(payload) || !request.has_chassis() ||
            (request.chassis() != 1 && request.chassis() != 2)) return {};
        if (!locked) chassis = static_cast<int>(request.chassis());
        RobotPerformanceSelectionSync ack;
        ack.set_chassis(chassis);
        return ack.SerializeAsString();
    }
};

inline int TrialHealth(int id, int tick) {
    if (id == 103 && tick >= 7) return 0;
    return (id < 100 ? 100 : 200) + id % 100;
}

// Both operator and commander see the same clock. The local excerpt starts
// with three seconds of countdown and pauses with 19 seconds remaining.
inline GameStatus TrialClock(Competition competition, int elapsed_seconds) {
    GameStatus clock;
    if (elapsed_seconds < 0) return clock;
    const int tick = elapsed_seconds % kTrialRoundSeconds;
    const bool paused = tick >= 9 && tick < 14;
    const bool settled = tick >= 33;
    clock.set_current_stage(tick < 3 ? 3 : settled ? 5 : 4);
    clock.set_is_paused(paused);
    const int seconds_left = tick < 3 ? 3 - tick : tick < 9 ? 28 - tick :
                             paused ? 19 : std::max(0, 33 - tick);
    clock.set_stage_countdown_sec(seconds_left);
    if (competition == Competition::Uc2027) {
        const int round = elapsed_seconds / kTrialRoundSeconds % 2 + 1;
        clock.set_current_round(round);
        clock.set_total_rounds(3);
        clock.set_red_score(round - 1 + (settled ? 1 : 0));
        clock.set_blue_score(0);
        clock.set_game_result(settled ? 1 : 255);
        clock.set_end_reason(settled ? 2 : 255);
    } else {
        const bool ul = competition == Competition::Ul2027;
        clock.set_current_round(elapsed_seconds / kTrialRoundSeconds + 1);
        clock.set_game_result(settled ? (ul ? 1 : 0) : 255);
        if (ul && settled) clock.set_end_reason(2);
    }
    return clock;
}

// Each interactive UC round has time to open the menu before the 39-second
// match excerpt. The operator and commander share this clock.
inline int CupTrialExcerptSecond(int second) {
    return second / kCupTrialPeriod * kTrialRoundSeconds +
           std::max(0, second % kCupTrialPeriod - kCupTrialPreparationSeconds);
}

inline GameStatus CupTrialClock(int second) {
    if (second < 0) return {};
    GameStatus clock = TrialClock(Competition::Uc2027, CupTrialExcerptSecond(second));
    const int phase_second = second % kCupTrialPeriod;
    if (phase_second < kCupTrialPreparationSeconds) {
        constexpr int self_check_start = kCupTrialPreparationSeconds - 3;
        const bool preparing = phase_second < self_check_start;
        clock.set_current_stage(preparing ? 1 : 2);
        clock.set_stage_countdown_sec((preparing ? self_check_start : kCupTrialPreparationSeconds) - phase_second);
    }
    return clock;
}

inline void FillCupTrialScore(GlobalUnitStatus &units, bool blue, int tick) {
    // Commander and operators get the same roster, ordered relative to the viewer.
    for (const bool side : {blue, !blue})
        for (const int role : {1, 3, 4, 7}) units.add_robot_health(TrialHealth((side ? 100 : 0) + role, tick));
    const int red_base = tick < 7 ? 10000 : 9800;
    const int blue_base = tick < 7 ? 10000 : 9250;
    units.set_base_health(blue ? blue_base : red_base);
    units.set_enemy_base_health(blue ? red_base : blue_base);
    // Field 4 is always site R and field 9 is always site B in 2027.
    units.set_outpost_health(tick < 7 ? 1000 : 870);
    units.set_enemy_outpost_health(tick < 16 ? 1000 : 640);
    // These wire values match the events below. Outpost R/B are fixed sites;
    // their ownership values are relative to the receiver.
    units.set_outpost_status(tick < 6 ? (blue ? 4 : 1) : (blue ? 3 : 2));
    units.set_enemy_outpost_status(tick < 16 ? (blue ? 1 : 4) : (blue ? 4 : 1));
    const unsigned r_base = tick < 23 ? 1u : 2u;
    const unsigned b_base = tick >= 15 && tick < 28 ? 2u : 1u;
    units.set_base_shield(blue ? b_base : r_base);
    units.set_enemy_base_shield(blue ? r_base : b_base);
    // Each span begins after the pause. Rates are the scripted source's rules;
    // the display always reads the independent transmitted total.
    const int red_points = 3*std::clamp(tick-15,0,8) + std::clamp(tick-16,0,17);
    const int blue_points = 3*std::clamp(tick-28,0,5);
    units.set_total_cp_ally(blue ? blue_points : red_points);
    units.set_total_cp_enemy(blue ? red_points : blue_points);
}

// The same signed §2.2.6 payload reaches the operator and commander views.
// B base pauses at four seconds until play resumes. Each completed change
// clears its timer explicitly so the preceding progress arc does not linger.
inline void EmitCupTrialActivation(bool blue, int tick, const TrialMessageSink& emit) {
    GlobalSpecialMechanism activation;
    const auto advance = [&](unsigned site, bool by_blue, int seconds) {
        activation.add_mechanism_id(site);
        activation.add_mechanism_time_sec(blue == by_blue ? seconds : -seconds);
    };
    if (tick >= 6 && tick < 15) advance(6,false,std::min(tick-5,4));
    else if (tick >= 19 && tick < 23) advance(5,true,tick-18);
    else if (tick >= 24 && tick < 28) advance(6,true,tick-23);
    else if (tick != 15 && tick != 23 && tick != 28) return;
    emit("GlobalSpecialMechanism",activation.SerializeAsString());
}

inline void EmitCupTrialEvent(int tick, const TrialMessageSink &emit) {
    Event notice;
    switch (tick) {
        case 6:  notice.set_event_id(5); notice.set_param("1"); break;
        case 8:  notice.set_event_id(15); notice.set_param("2"); break;
        case 15: notice.set_event_id(8); notice.set_param("2"); break;
        case 16: notice.set_event_id(6); notice.set_param("2"); break;
        case 19: notice.set_event_id(15); notice.set_param("0"); break;
        case 23: notice.set_event_id(7); notice.set_param("2"); break;
        case 28: notice.set_event_id(8); notice.set_param("1"); break;
        default: return;
    }
    emit("Event", notice.SerializeAsString());
}

inline int UlTrialMaxHealth(int id, int seat, int chassis, int tick) {
    switch (id % 100) {
        case 1: return tick < (id == 1 ? 15 : 18) ? LeagueMatchTimeline::initial_heavy_hp
                                                   : LeagueMatchTimeline::upgraded_heavy_cap;
        case 3: return (id == seat ? chassis : DefaultUlChassis(id)) == 1 ? 350 : 300;
        case 7: return 400;
        default: return 0;   // Protocol slot 4 is unused in 3V3.
    }
}

inline int UlTrialHealth(int id, int tick, int seat, int chassis) {
    if (id % 100 == 1) return LeagueMatchTimeline::initial_heavy_hp;
    if (id == 103 && tick >= 19) return 0;
    if (id % 100 == 3 && tick >= 8) return 135;
    if (id % 100 == 3 && tick >= 6) return 150;
    return UlTrialMaxHealth(id, seat, chassis, tick);
}

inline int UlTrialBlueControl(int tick) {
    // Red takes one zone at 8s. The clock pauses at 9s and resumes at 14s.
    // Five running seconds in control cost blue five points; the zone then lapses.
    const int zone_loss = (tick >= 9 ? 1 : 0) + std::clamp(tick - 14, 0, 4);
    return 600 - zone_loss - (tick >= 19 ? 10 : 0);
}

inline void EmitLeagueModules(bool rfid_connected, const TrialMessageSink &emit) {
    RobotModuleStatus modules;
    modules.set_power_manager(1);
    modules.set_rfid(rfid_connected ? 1 : 0);
    modules.set_light_strip(1);
    modules.set_uwb(1);
    modules.set_armor(1);
    modules.set_video_transmission(1);
    modules.set_capacitor(1);
    modules.set_main_controller(1);
    emit("RobotModuleStatus", modules.SerializeAsString());
}

// Passive fixtures for the UL desk. The 2027 protocol reserves dynamic field 4
// and reuses module field 11. Neither legacy field is supplied here.
inline void EmitUlHudSample(int id, int tick, int chassis, const TrialMessageSink &emit) {
    const int active_seconds = std::max(0, std::min(tick, 9) - 3)
                             + std::clamp(tick - 14, 0, 19);
    RobotDynamicStatus body;
    body.set_current_health(UlTrialHealth(id, tick, id, chassis));
    body.set_current_buffer_energy(60 + active_seconds);
    body.set_current_experience(20 + active_seconds);
    body.set_experience_for_upgrade(80 - active_seconds);
    body.set_current_heat(static_cast<float>((active_seconds % 8) * 9));
    body.set_remaining_ammo(100);
    emit("RobotDynamicStatus", body.SerializeAsString());

    EmitLeagueModules(!(tick >= 14 && tick < 18), emit);

    if (tick == 19) {
        Event notice;
        notice.set_event_id(1);
        notice.set_param("103,3");
        emit("Event", notice.SerializeAsString());
    }
    const int buff_end = 9;
    if (tick >= 4 && tick < buff_end) {
        Buff buff;
        buff.set_robot_id(id);
        buff.set_buff_type(2);
        buff.set_buff_level(10);
        buff.set_buff_max_time(buff_end - 4);
        buff.set_buff_left_time(buff_end - tick);
        emit("Buff", buff.SerializeAsString());
    }
}

// A short, repeatable end-of-round excerpt. Video uses its own recorded timestamps.
inline void EmitTrialMatch(Competition competition, int robot_id, int elapsed_seconds,
                           const TrialMessageSink &emit, int chassis = 0,
                           const GameStatus *session_clock = nullptr) {
    if (elapsed_seconds < 0 || robot_id <= 0) return;
    const int tick = elapsed_seconds % kTrialRoundSeconds;
    const bool ul = competition == Competition::Ul2027;
    const bool cup = competition == Competition::Uc2027;
    if (ul && chassis == 0) chassis = DefaultUlChassis(robot_id);
    const GameStatus clock = session_clock ? *session_clock : TrialClock(competition, elapsed_seconds);
    emit("GameStatus", clock.SerializeAsString());

    RobotStaticStatus identity;
    identity.set_robot_id(robot_id);
    if (ul) {
        identity.set_connection_state(1);
        identity.set_field_state(0);
        identity.set_alive_state(UlTrialHealth(robot_id, tick, robot_id, chassis) == 0 ? 2 : 1);
        identity.set_level(1);
        identity.set_max_health(UlTrialMaxHealth(robot_id, robot_id, chassis, tick));
        if (robot_id % 100 == 3) identity.set_performance_system_chassis(chassis);
        identity.set_max_heat(100);
        identity.set_max_buffer_energy(100);
    } else if (cup && (tick >= 3 || chassis != 0)) {
        const int role = robot_id % 100;
        if (tick >= 3) {
            identity.set_alive_state(TrialHealth(robot_id, tick) ? 1 : 2);
            identity.set_max_heat(100); // UI sample, independent of game profile
            if (role == 3 || role == 4) identity.set_level(1);
        }
        if (role == 3 || role == 4) {
            // The old recorded example has a preset for each seat. The
            // interactive mock referee supplies its own actual selection.
            identity.set_performance_system_chassis(chassis ? chassis : (role == 3 ? 2 : 1));
        }
    }
    emit("RobotStaticStatus", identity.SerializeAsString());
    if (!ul && tick < 3) return;

    GlobalUnitStatus units;
    if (ul) {
        for (const bool side : {robot_id >= 100, robot_id < 100})
            for (const int role : {1, 3, 4, 7})
                units.add_robot_health(UlTrialHealth((side ? 100 : 0) + role, tick, robot_id, chassis));
        units.set_total_cp_ally(robot_id >= 100 ? UlTrialBlueControl(tick) : 600);
        units.set_total_cp_enemy(robot_id >= 100 ? 600 : UlTrialBlueControl(tick));
    } else if (cup) {
        FillCupTrialScore(units, robot_id >= 100, tick);
    }
    emit("GlobalUnitStatus", units.SerializeAsString());
    if (ul && tick >= 3) EmitUlHudSample(robot_id, tick, chassis, emit);
    if (cup) {
        GlobalLogisticsStatus logistics;
        // Only the separate logistics message says which team's level has changed.
        logistics.set_tech_level(robot_id < 100 && tick >= 19 ? 1 : 0);
        logistics.set_remaining_economy(1000);
        emit("GlobalLogisticsStatus", logistics.SerializeAsString());
        RobotDynamicStatus body;
        body.set_current_health(TrialHealth(robot_id, tick));
        body.set_current_heat(static_cast<float>(((std::max(0, std::min(tick,9)-3) +
                                               std::clamp(tick-14,0,19)) % 8) * 9));
        body.set_can_remote_heal(body.current_health() > 0 && tick >= 16 && tick < 33);
        emit("RobotDynamicStatus", body.SerializeAsString());
        RobotRespawnStatus revival;
        const bool waiting = body.current_health() == 0;
        revival.set_is_pending_respawn(waiting);
        revival.set_can_free_respawn(false);  // This last-minute excerpt ends before Blue 3 earns a free return.
        revival.set_can_pay_for_respawn(waiting);
        if (waiting) revival.set_gold_cost_for_respawn(580); // Last minute, level 1, table 5-7.
        emit("RobotRespawnStatus", revival.SerializeAsString());
        EmitCupTrialActivation(robot_id >= 100,tick,emit);
        EmitCupTrialEvent(tick, emit);
    }
}

// A 3V3 group-stage fixture. Absolute playing time is also used by the four
// camera recordings, so joining at a chapter gives the same public readings.
inline void EmitLeagueMatchSeat(int seat, int second, int chassis, const TrialMessageSink &emit) {
    using Story = LeagueMatchTimeline;
    const auto time = Story::At(std::chrono::seconds(second));
    const int played = static_cast<int>(time.playing_seconds);
    const bool blue = seat >= 100;
    const int round = static_cast<int>(time.round_index % 2) + 1;
    const bool settled = time.stage == 5;
    const int red_control = Story::Control(false, played);
    const int blue_control = Story::Control(true, played);
    const auto max_hp = [seat,chassis,played](int id) {
        switch (id % 100) {
            case 1: return played < (id == 1 ? Story::red_capacity_change : Story::blue_capacity_change)
                           ? Story::initial_heavy_hp : Story::upgraded_heavy_cap;
            case 3: return id == seat && chassis == 2 ? 300 : 350;
            case 7: return 400;
            default: return 0;  // Unused fourth operator's slot in the protocol.
        }
    };
    const auto hp = [&](int id) { return Story::Health(id, max_hp(id), played); };
    const auto result = [](int red, int blue) { return red > blue ? 1 : red < blue ? 2 : 0; };
    const int last_result = result(Story::Control(false, Story::playing_length), Story::Control(true, Story::playing_length));
    const int current_result = result(red_control, blue_control);
    GameStatus clock;
    clock.set_current_round(round);
    clock.set_total_rounds(2);
    clock.set_current_stage(time.stage);
    clock.set_stage_countdown_sec(time.countdown);
    clock.set_is_paused(time.paused);
    clock.set_red_score((round - 1) * (last_result == 1) + (settled && current_result == 1));
    clock.set_blue_score((round - 1) * (last_result == 2) + (settled && current_result == 2));
    clock.set_game_result(settled ? current_result : 255);
    clock.set_end_reason(settled ? 2 : 255);
    emit("GameStatus", clock.SerializeAsString());

    RobotStaticStatus identity;
    identity.set_robot_id(seat);
    identity.set_connection_state(1);
    identity.set_field_state(0);
    identity.set_alive_state(hp(seat) ? 1 : 2);
    identity.set_level(1);
    identity.set_max_health(max_hp(seat));
    if (seat % 100 == 3) identity.set_performance_system_chassis(chassis);
    emit("RobotStaticStatus", identity.SerializeAsString());

    GlobalUnitStatus units;
    for (bool team : {blue, !blue}) {
        for (int role : {1, 3, 4, 7}) units.add_robot_health(hp((team ? 100 : 0) + role));
    }
    units.set_total_cp_ally(blue ? blue_control : red_control);
    units.set_total_cp_enemy(blue ? red_control : blue_control);
    emit("GlobalUnitStatus", units.SerializeAsString());
    RobotDynamicStatus body;
    body.set_current_health(hp(seat));
    emit("RobotDynamicStatus", body.SerializeAsString());
    EmitLeagueModules(true, emit);
    if (time.stage == 4 && !time.paused && played == Story::eliminated) {
        Event notice;
        notice.set_event_id(1);
        notice.set_param("103,3");
        emit("Event", notice.SerializeAsString());
    }
}

// This authored, local scoreboard covers one best-of-three series. Each
// sample is reconstructed from match time, including when joining mid-round.
inline GameStatus CupFullMatchClock(int second) {
    if (second < 0) return {};
    const auto t = FullMatchTimeline::At(std::chrono::seconds(second));
    const int round = static_cast<int>(t.round_index % 3) + 1;
    const bool finished = t.stage == 5;
    const bool red_wins = round != 2;
    GameStatus clock;
    clock.set_current_round(round);
    clock.set_total_rounds(3);
    clock.set_red_score((round > 1) + (finished && red_wins));
    clock.set_blue_score((round > 2) + (finished && !red_wins));
    clock.set_current_stage(t.stage);
    clock.set_stage_countdown_sec(t.countdown);
    clock.set_is_paused(t.paused);
    clock.set_game_result(finished ? (red_wins ? 1 : 2) : 255);
    clock.set_end_reason(finished ? 2 : 255);
    return clock;
}

inline void EmitFullMatchPublic(int second, const TrialMessageSink &emit) {
    if (second < 0) return;
    emit("GameStatus", CupFullMatchClock(second).SerializeAsString());
    const auto t = FullMatchTimeline::At(std::chrono::seconds(second));
    if (t.stage != 4 || t.paused) return;
    for (auto change : FullMatchTimeline::SiteChanges(t.round_index)) {
        if (change.at != static_cast<int>(t.playing_seconds)) continue;
        Event message;
        message.set_event_id(change.event_id);
        message.set_param(change.param);
        emit("Event",message.SerializeAsString());
    }
}

inline void FillFullPublicScore(GlobalUnitStatus& units, bool blue, FullMatchTimeline::RoundTime t) {
    const int played = static_cast<int>(t.playing_seconds);
    units.set_base_health(10000);
    units.set_enemy_base_health(10000);
    units.set_outpost_health(1000);
    units.set_enemy_outpost_health(1000);
    // Each side holds its home base site until the scripted changes. Having
    // both base sites earns 3 points per running second.
    std::array<int,2> points{};
    bool red_r = true, red_b = false;
    int previous = 0;
    const auto accrue = [&](int end) {
        if (red_r == red_b) points[red_r ? 0 : 1] += (end-previous)*3;
        previous = end;
    };
    for (auto change : FullMatchTimeline::SiteChanges(t.round_index)) {
        if (change.at > played) break;
        accrue(change.at);
        const bool first = change.param[0] == '1';
        if (change.event_id == 7) red_r = first;
        else red_b = !first;
    }
    accrue(played);
    units.set_outpost_status(blue ? 4 : 1);
    units.set_enemy_outpost_status(blue ? 1 : 4);
    const unsigned r_base = red_r ? 1u : 2u;
    const unsigned b_base = red_b ? 2u : 1u;
    units.set_base_shield(blue ? b_base : r_base);
    units.set_enemy_base_shield(blue ? r_base : b_base);
    units.set_total_cp_ally(points[blue]);
    units.set_total_cp_enemy(points[!blue]);
}

inline void EmitFullMatchSeat(int seat, int second, int chassis, const TrialMessageSink &emit) {
    const auto t = FullMatchTimeline::At(std::chrono::seconds(second));
    const int played = static_cast<int>(t.playing_seconds);
    const bool blue = seat >= 100;
    EmitFullMatchPublic(second,emit);
    const auto health = [played](int id) {
        if (id == 3 && played >= 55 && played < 340) return 73;
        if (id == 104 && played >= 230) return 96;
        return id % 100 == 1 ? 100 : id % 100 == 7 ? 300 : 200;
    };
    RobotStaticStatus identity;
    identity.set_robot_id(seat);
    identity.set_alive_state(1);
    identity.set_level(1);
    if (chassis && (seat % 100 == 3 || seat % 100 == 4)) identity.set_performance_system_chassis(chassis);
    emit("RobotStaticStatus",identity.SerializeAsString());

    GlobalUnitStatus units;
    for (int side : {int(blue),int(!blue)}) {
        for (int role : {1,3,4,7}) units.add_robot_health(health(side*100 + role));
    }
    FillFullPublicScore(units, blue, t);
    emit("GlobalUnitStatus",units.SerializeAsString());
    RobotDynamicStatus body;
    body.set_current_health(health(seat));
    const bool damaged = (seat == 3 && played >= 55 && played < 340) || (seat == 104 && played >= 230);
    body.set_is_out_of_combat(damaged && t.stage == 4 && !t.paused);
    body.set_can_remote_heal(body.is_out_of_combat());
    emit("RobotDynamicStatus",body.SerializeAsString());
    GlobalLogisticsStatus logistics;
    // This fixture schedules one public red team upgrade and no purchase.
    // A menu click continues to be recorded independently of these samples.
    logistics.set_tech_level(!blue && played >= 150 ? 1 : 0);
    logistics.set_remaining_economy(1000);
    emit("GlobalLogisticsStatus",logistics.SerializeAsString());
    RobotRespawnStatus revival;
    revival.set_is_pending_respawn(false);
    revival.set_can_free_respawn(false);
    revival.set_can_pay_for_respawn(false);
    emit("RobotRespawnStatus",revival.SerializeAsString());
}

// A commander has a chosen team, not an operator identity. Emit only the
// public fixture topics, with relative score fields encoded for that team.
inline void EmitCommanderScore(bool blue, int second, bool full_match, const TrialMessageSink& emit) {
    if (second < 0) return;
    GlobalUnitStatus units;
    if (full_match) {
        EmitFullMatchPublic(second, emit);
        FillFullPublicScore(units,blue,FullMatchTimeline::At(std::chrono::seconds(second)));
    } else {
        emit("GameStatus",CupTrialClock(second).SerializeAsString());
        const int tick = CupTrialExcerptSecond(second) % kTrialRoundSeconds;
        if (tick < 3) return;
        FillCupTrialScore(units,blue,tick);
        EmitCupTrialActivation(blue,tick,emit);
        EmitCupTrialEvent(tick,emit);
    }
    emit("GlobalUnitStatus",units.SerializeAsString());
}

class CupTrialSeat {
public:
    bool Receive(const std::string &topic, const std::string &payload) {
        if (topic == "AssemblyCommand") return QueueAssembly(payload);
        if (topic != "RobotPerformanceSelectionCommand" || !can_change_) return false;
        RobotPerformanceSelectionCommand request;
        if (!request.ParseFromString(payload) || !request.has_chassis() ||
            (request.chassis() != 1 && request.chassis() != 2)) return false;
        pending_chassis_ = static_cast<int>(request.chassis());
        return true;
    }

    void Tick(int seat, int second, const TrialMessageSink &emit, bool full_match = false) {
        if (second < 0 || seat <= 0) {
            *this = {};
            return;
        }
        const int round = second / (full_match ? FullMatchTimeline::round_length : kCupTrialPeriod);
        if (seat_ != seat || round_ != round) {
            *this = {};
            seat_ = seat;
            round_ = round;
        }
        const GameStatus clock = full_match ? CupFullMatchClock(second) : CupTrialClock(second);
        const auto stage = clock.current_stage();
        const bool infantry = seat == 3 || seat == 4 || seat == 103 || seat == 104;
        can_change_ = infantry && !clock.is_paused() && CupChassisStage(stage);
        if (pending_chassis_) chassis_ = *pending_chassis_;
        if (infantry && !chassis_ && stage >= 4) chassis_ = 1;
        if (full_match) EmitFullMatchSeat(seat,second,chassis_,emit);
        else EmitTrialMatch(Competition::Uc2027, seat, CupTrialExcerptSecond(second), emit, chassis_, &clock);
        const bool heavy = seat == 1 || seat == 101;
        assembly_open_ = heavy && stage == 4 && !clock.is_paused();
        if (heavy && stage == 4) {
            if (pending_assembly_) {
                if (*pending_assembly_ == 0) {
                    basic_state_ = 2;
                    started_with_remaining_ = clock.stage_countdown_sec();
                } else {
                    basic_state_ = 1;
                }
                pending_assembly_.reset();
            }
            if (basic_state_ == 2 && started_with_remaining_ - clock.stage_countdown_sec() >= 2) basic_state_ = 3;
            TechCoreMotionStateSync core;
            core.set_maximum_difficulty_level(1);
            core.set_basic_state(basic_state_);
            core.set_putin_state(basic_state_ == 3 ? 1 : 0);
            core.set_move_state(0);
            core.set_rotate_state(0);
            emit("TechCoreMotionStateSync", core.SerializeAsString());
        }
        if (pending_chassis_) {
            RobotPerformanceSelectionSync sync;
            sync.set_chassis(*pending_chassis_);
            emit("RobotPerformanceSelectionSync", sync.SerializeAsString());
            pending_chassis_.reset();
        }
    }

private:
    bool QueueAssembly(const std::string &payload) {
        if (!assembly_open_ || pending_assembly_) return false;
        AssemblyCommand request;
        if (!request.ParseFromString(payload) || !request.has_operation()) return false;
        const auto action = request.operation();
        const bool start = action == 0 && basic_state_ == 1 &&
                           request.has_difficulty() && request.difficulty() == 1;
        const bool confirm = action == 1 && basic_state_ == 3;
        const bool cancel = action == 2 && basic_state_ != 1;
        if (!start && !confirm && !cancel) return false;
        pending_assembly_ = action;
        return true;
    }

    int seat_ = 0;
    int round_ = -1;
    int chassis_ = 0;
    bool can_change_ = false;
    std::optional<int> pending_chassis_;
    bool assembly_open_ = false;
    uint32_t basic_state_ = 1;
    int started_with_remaining_ = 0;
    std::optional<uint32_t> pending_assembly_;
};
// Both the local arena and the loopback test publisher call this dispatch.
inline void EmitSceneTick(Competition event, int seat, int second, UlTrialLoadout &league,
                          CupTrialSeat &cup, const TrialMessageSink &emit) {
    if (event == Competition::Ul2027) {
        league.AdvanceFull(seat, second);
        EmitLeagueMatchSeat(seat, second, league.chassis, emit);
    } else if (seat == 0) {
        EmitCommanderScore(false,second,true,emit);
    } else {
        cup.Tick(seat, second, emit, true);
    }
}
} // namespace RoboGo::app
