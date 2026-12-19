#pragma once

#include "app/match_values.h"
#include "app/match_access.h"
#include "net/team_session.h"
#include "panel/ping_ui.h"
#include "panel/display_seats.h"
#include "luojiamaster_version.h"
#ifdef __linux__
#include "platform/linux_power.h"
#endif

namespace luojiamaster {

// The UI thread publishes one snapshot per frame. Video readiness is independent of team messages.
inline bool hold_map = false;
struct TeamOverview {
    bool loopback = false;
    int expected = 0, reported = 0;
    Gate gate = Gate::Offline;
    bool disabled = false, duplicate = false, error = false;
    std::vector<field_ping::TeamSession::PeerInfo> roster;
};
inline TeamOverview links;
inline void ShowTeamOverview(bool trial) {
    const auto n = std::ranges::count_if(links.roster, [](const auto& p){ return p.Connected(); });
    const std::string heading = std::string("队内通信  ·  ") +
        (links.disabled ? "未启用" : links.duplicate ? "岗位重复" : links.error ? "连接失败" :
        !trial && links.gate!=Gate::Ready ? GateLabel(links.gate) :
        std::to_string(n) + " / " + std::to_string(links.roster.size()) + " 在线") + "###team-overview";
    if (!ImGui::CollapsingHeader(heading.c_str())) return;
    ImGui::TextDisabled("%s · 视频接收请看赛前检查", trial ? "本机实录" :
                        links.loopback ? "正式入口接本机服务" : "队内有线网络");
    if (!trial) {
        ImGui::Text("登录 ID %d  ·  %s",links.expected,GateLabel(links.gate));
        if (links.reported) ImGui::Text("本席回传 ID %d",links.reported);
    }
    if (links.duplicate) ImGui::TextWrapped("另一台终端也选了这个岗位，请核对两台电脑的登录选择。");
    if (links.error) ImGui::TextWrapped("未能打开队内频道，请检查本机地址和端口。");
    for (const auto& p: links.roster) {
        const char* label=p.duplicate ? "岗位重复" : p.wrong_round ? "局次待同步" :
            p.online ? "在线" : p.ever_online ? "已断开" : "等待加入";
        ImGui::TextColored(p.online ? ImVec4(.45f,.92f,.77f,1) : ImVec4(1,.8f,.48f,1),
            "%s   %s",ping_ui::SeatName(p.seat).c_str(),label);
        if (p.reconnects) { ImGui::SameLine(); ImGui::TextDisabled("已重连 %u 次",p.reconnects); }
    }
}

inline void MatchCheck(const State &state, bool local_trial, bool commander, DisplaySeats *displays,
                       std::string_view selected = {}) {
    using Clock = std::chrono::steady_clock;
    using namespace RoboGo::app;
    const auto now = Clock::now();
    const bool current = !state.awaiting_clock_recovery && MatchClockFreshness(state, now) == MatchReception::Current;
    const bool identity = commander ? local_trial || links.gate==Gate::Ready || links.gate==Gate::NoRound : state.seat_confirmed && BlueIdentity2027(state.robot_static_status).has_value();
    const int expected = commander ? 3 : state.competition == Competition::Ul2027 ? 1 : 2;
    int missing = 0;
    ImGuiTextBuffer issues, normal;
    const auto check = [&](bool ok, const char *name, const char *what) {
        if (!ok) ++missing;
        (ok ? normal : issues).appendf("%s  ·  %s\n", name, what);
    };
    std::string seat = "等待本席身份";
    if (identity) {
        seat = local_trial ? "本地测试 · " : "已同步 · ";
        if (commander) seat += "指挥手";
        else {
            const auto id = state.robot_static_status->robot_id();
            seat += std::string(id >= 100 ? "蓝方" : "红方") + (id % 100 == 1 ? "重装 " : "步兵 ") +
                    std::to_string(id % 100) + " 号";
        }
    }
    const bool mismatch = identity && !commander && !selected.empty() &&
        selected != std::to_string(state.robot_static_status->robot_id());
    if (mismatch) seat += " · 与登录选择不符";
    check(identity && !mismatch, "身份", seat.c_str());
    check(current, "比赛时钟", current ? "已同步" : state.game_status ? "赛况中断" : "等待赛况");
    const auto &units = state.global_unit_status;
    const bool score_ready = units && units->has_total_cp_ally() && units->has_total_cp_enemy();
    check(score_ready, "公共赛况", score_ready ? "已收到双方控制度" : "等待双方控制度");
    const auto image = [&](const char *name, Clock::time_point at, auto limit) {
        if (at == Clock::time_point{} || at == Clock::time_point::min()) {
            check(false, name, "等待第一帧");
            return;
        }
        const auto age = now - at;
        char text[80];
        ImFormatString(text, IM_ARRAYSIZE(text), "%s  %.2f 秒前", age >= limit ? "画面停在" : "更新于",
                       std::max(0., std::chrono::duration<double>(age).count()));
        check(age < limit, name, text);
    };
    if (!commander) {
        image("官方图传", state.official_image_at, kUdpVideoFallbackTimeout);
        image("工业相机", state.industrial_image_at, kCustomVideoLiveTimeout);
    }
    for (int i = 0; i < expected; ++i) {
        const auto &peer = state.peer_images[i];
        if (peer.name.empty()) check(false, "队友", "等待岗位配对");
        else if (!peer.connected) check(false, peer.name.c_str(), peer.seen ? "连接断开" : "等待队友连接");
        else image(peer.name.c_str(), peer.image_at, kTeammateVideoLiveTimeout);
    }
    if (displays) {
        const auto aux = displays->platform.GetAuxDisplayStatus();
        check(true, "显示方式", !aux.open ? "单屏" : aux.preview ? "单屏预览双窗口" : "扩展双屏");
    }
#ifdef _WIN32
    static Clock::time_point refresh{};
    static SYSTEM_POWER_STATUS power{};
    static bool known = false;
    if (now >= refresh) {
        known = GetSystemPowerStatus(&power) && power.BatteryFlag != 255 && !(power.BatteryFlag & 128)
                && power.BatteryLifePercent <= 100;
        refresh = now + std::chrono::seconds(5);
    }
    if (known) {
        const auto battery = std::to_string(power.BatteryLifePercent) + "%" +
            (power.ACLineStatus == 1 ? " · 已接电源" : power.ACLineStatus == 0 ? " · 使用电池" : "");
        check(power.ACLineStatus != 0 || power.BatteryLifePercent > 20, "电脑电量", battery.c_str());
    }
#elif defined(__linux__)
    static Clock::time_point refresh{};
    static std::vector<RoboGo::platform::SystemBattery> batteries;
    if (now >= refresh) {
        batteries = RoboGo::platform::SystemBatteries();
        refresh = now + std::chrono::seconds(5);
    }
    for (const auto& power : batteries) {
        const auto battery = std::to_string(power.percent) + "%" +
            (power.discharging ? " · 使用电池" : power.charging ? " · 充电中" : "");
        check(!power.discharging || power.percent > 20, "电脑电量", battery.c_str());
    }
#endif
    const std::string title = "赛前检查  ·  v" LUOJIAMASTER_VERSION_STRING "  /  " +
        (missing ? std::to_string(missing) + " 项待确认" : std::string("显示正常")) + "###match-check";
    if (ImGui::CollapsingHeader(title.c_str())) {
        if (missing) ImGui::TextColored({1,.76f,.41f,1}, "%s", issues.c_str());
        ImGui::TextUnformatted(normal.c_str());
        if (local_trial) ImGui::TextDisabled("本地实录与样例数据，未检查外部连接");
    }
    ShowTeamOverview(local_trial);
    const auto &logs = state.system_logs;
    const auto recent = "最近消息  ·  " + std::to_string(logs.size()) + "###recent-events";
    if (ImGui::CollapsingHeader(recent.c_str())) {
        if (logs.empty()) ImGui::TextDisabled("本局暂无消息");
        for (auto it = logs.rbegin(); it != logs.rend(); ++it) {
            const auto count = it->repeats > 1 ? "  (" + std::to_string(it->repeats) + " 次)" : "";
            ImGui::TextWrapped("%s  %s%s", it->time, it->text.c_str(), count.c_str());
        }
    }
}

} // namespace luojiamaster
