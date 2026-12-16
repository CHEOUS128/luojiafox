#include "robot_status_panel.h"
#include "app/cup_role_status.h"
#include "app/match_values.h"
#include "hud_text.h"

namespace {
template<class Message>
std::optional<uint32_t> Received(const std::optional<Message> &message,
                                 bool (Message::*present)() const, uint32_t (Message::*value)() const) {
    if (message && ((*message).*present)()) return ((*message).*value)();
    return std::nullopt;
}

std::string NumberOrWait(std::optional<uint32_t> value) {
    return value ? std::to_string(*value) : "等待";
}

void StatusMeter(const char *label, std::optional<uint32_t> current,
                 std::optional<uint32_t> limit, const ImVec4 &color, const State *body = nullptr) {
    const auto p = ImGui::GetCursorScreenPos();
    const float h = ImGui::GetFontSize();
    const float w = std::max(1.f, ImGui::GetContentRegionAvail().x);
    auto *draw = ImGui::GetWindowDrawList();
    const ImU32 tint = ImGui::GetColorU32(color);
    const auto value = NumberOrWait(current) + " / " + NumberOrWait(limit);
    const float labels = ImGui::CalcTextSize(label).x;
    const float numbers = ImGui::CalcTextSize(value.c_str()).x;
    const float fit = std::min(1.f, w / (labels + h*.4f + numbers));
    const float y = p.y + h * (1.f-fit)*.5f;
    hud::Outline(draw, {p.x,y}, tint, label, h*fit);
    hud::Outline(draw, {p.x+w-numbers*fit,y}, current ? hud::white : hud::muted, value.c_str(), h*fit);
    ImGui::Dummy({w,h});
    const auto track = ImGui::GetCursorScreenPos();
    const float height = std::max(3.f, h*.18f);
    // Keep the text below fixed during a telemetry gap. No ratio without the maximum.
    ImGui::Dummy({w,height});
    if (!current || !limit || !*limit) return;
    const float fill = w * static_cast<float>(std::min(*current, *limit)) / *limit;
    draw->AddRectFilled({track.x,track.y-1.f}, {track.x+w,track.y+height+1.f}, IM_COL32(6,17,28,173));
    if (fill > 0.f) draw->AddRectFilled(track, {track.x+fill,track.y+height}, tint);
    if (body && hud::score_trail) {
        const auto now = std::chrono::steady_clock::now();
        const auto &drop = body->hud_changes.own_health;
        const float strength = drop.Strength(now);
        if (strength > 0.f && drop.current == current && RoboGo::app::CanShowScoreChange(*body, now)) {
            const float previous = w * static_cast<float>(std::min(drop.before, *limit)) / *limit;
            if (previous > fill)
                draw->AddRectFilled({track.x+fill,track.y}, {track.x+previous,track.y+height},
                                    IM_COL32(255,235,191,static_cast<int>(230.f*strength)));
        }
    }
}

void SectionTag(const char *title, ImU32 tint) {
    const auto p = ImGui::GetCursorScreenPos();
    const auto h = ImGui::GetFontSize();
    auto *d = ImGui::GetWindowDrawList();
    const float w = ImGui::CalcTextSize(title).x + 1.45f*h;
    d->AddRectFilledMultiColor(p, {p.x+w+2*h,p.y+h*1.12f}, IM_COL32(9,22,32,148), 0, 0, IM_COL32(9,22,32,148));
    d->AddRectFilled(p, {p.x+.16f*h,p.y+h*1.12f}, tint);
    hud::Outline(d, {p.x+.5f*h,p.y}, hud::white, title);
    ImGui::Dummy({w,h*1.12f});
}

void Show2027Status(const State &state, bool compact) {
    const auto &s = state.robot_static_status;
    const auto &d = state.robot_dynamic_status;
    SectionTag("本车状态", IM_COL32(245,154,69,255));
    StatusMeter("血量", Received(d, &RobotDynamicStatus::has_current_health, &RobotDynamicStatus::current_health),
                  Received(s, &RobotStaticStatus::has_max_health, &RobotStaticStatus::max_health),
                  {1.f,.68f,.64f,1.f}, &state);
    if (state.competition == RoboGo::app::Competition::Uc2027 && s && s->has_robot_id()) {
        switch (s->robot_id()) {
            case 1: case 101: {
                const auto tech = Received(state.global_logistics_status, &GlobalLogisticsStatus::has_tech_level,
                                           &GlobalLogisticsStatus::tech_level);
                if (!compact) hud::Text(hud::white, "己方科技等级  %s", NumberOrWait(tech).c_str());
                const auto result = state.cup_last_assembly_result;
                const auto text = result ? RoboGo::app::CupAssemblyResultName(*result) : "等待";
                hud::Text(hud::white, "最近装配通报  %s", text.c_str());
                break;
            }
            case 3: case 4: case 103: case 104: {
                const auto chassis = s->has_performance_system_chassis()
                    ? RoboGo::app::CupChassisName(s->performance_system_chassis()) : "等待";
                hud::Text(hud::white, "本车底盘  %s", chassis.c_str());
                break;
            }
        }
    }
    StatusMeter("缓冲能量", Received(d, &RobotDynamicStatus::has_current_buffer_energy, &RobotDynamicStatus::current_buffer_energy),
                  Received(s, &RobotStaticStatus::has_max_buffer_energy, &RobotStaticStatus::max_buffer_energy),
                  {.6f,.85f,1.f,1.f});
    const auto level = Received(s, &RobotStaticStatus::has_level, &RobotStaticStatus::level);
    const auto exp = Received(d, &RobotDynamicStatus::has_current_experience, &RobotDynamicStatus::current_experience);
    const auto to_upgrade = Received(d, &RobotDynamicStatus::has_experience_for_upgrade, &RobotDynamicStatus::experience_for_upgrade);
    if (!compact) {
        hud::Text(hud::white, "等级 %s   经验 %s", NumberOrWait(level).c_str(), NumberOrWait(exp).c_str());
        if (to_upgrade) hud::Text(hud::white, "升级还需 %u", *to_upgrade);
    }
    const auto ammo = Received(d, &RobotDynamicStatus::has_remaining_ammo, &RobotDynamicStatus::remaining_ammo);
    hud::Text(hud::white, "允许发弹量  %s", NumberOrWait(ammo).c_str());
    if (d && d->has_current_heat() && std::isfinite(d->current_heat()) && d->current_heat() >= 0) {
        const auto cap = Received(s, &RobotStaticStatus::has_max_heat, &RobotStaticStatus::max_heat);
        hud::Text(hud::white, "热量  %.1f / %s", d->current_heat(), NumberOrWait(cap).c_str());
    } else hud::Label("热量  等待", hud::muted);
    if (!compact) SectionTag("设备状态", IM_COL32(93,207,228,255));
    const auto &module = state.robot_module_status;
    using M = RobotModuleStatus;
    struct Module {
        const char *name;
        bool (M::*present)() const;
        uint32_t (M::*value)() const;
    };
    constexpr Module modules[]{
        {"主控", &M::has_main_controller, &M::main_controller}, {"电源", &M::has_power_manager, &M::power_manager},
        {"图传", &M::has_video_transmission, &M::video_transmission}, {"RFID", &M::has_rfid, &M::rfid},
        {"定位", &M::has_uwb, &M::uwb}, {"装甲板", &M::has_armor, &M::armor},
        {"17毫米", &M::has_small_shooter, &M::small_shooter}, {"42毫米", &M::has_big_shooter, &M::big_shooter},
        {"超级电容", &M::has_capacitor, &M::capacitor}, {"灯条", &M::has_light_strip, &M::light_strip},
    };
    int received = 0, online = 0;
    ImGuiTextBuffer offline;
    for (const auto &m : modules) {
        auto value = Received(module, m.present, m.value);
        if (!value) continue;
        ++received;
        if (*value == 1) ++online;
        else offline.appendf("%s%s", offline.empty() ? "" : "、", m.name);
    }
    if (received == 0) hud::Label("等待设备上报", hud::muted);
    else {
        if (!compact) hud::Text(hud::white, "已上报 %d 项 · 在线 %d 项", received, online);
        if (!offline.empty()) hud::Label((std::string("离线：") + offline.c_str()).c_str(), IM_COL32(255,205,136,255), true);
    }
}
}

void ShowProgressBar(const ImVec4 &bar_color, float ratio, float width, float height) {
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, bar_color);
    ImGui::ProgressBar(ratio, ImVec2(width, height), "");
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

void ShowRobotStatusPanel(const State &state, bool compact) {
    ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::Begin("VehicleStatusPanel", nullptr, window_flags)) {
        ImGui::End();
        return;
    }
    {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 2.f});
        Show2027Status(state,compact);
        ImGui::PopStyleVar();
        ImGui::End();
        return;
    }

    // 获取可用内容区域大小
    ImVec2 content_avail = ImGui::GetContentRegionAvail();
    float progress_bar_height = 4.0f;

    // Panel 标题
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
    ImGui::Text("机器人状态");
    ImGui::PopStyleColor();
    ImGui::Separator();
    ImGui::Spacing();

    // TODO show buffer energy bar
    uint32_t current_health, max_health, current_energy, max_energy, current_experience, experience_for_upgrade, level;
    float health_ratio, energy_ratio, experience_ratio;
    if (state.robot_static_status.has_value() && state.robot_dynamic_status.has_value()) {
        current_health = state.robot_dynamic_status->current_health();
        max_health = state.robot_static_status->max_health();
        health_ratio = static_cast<float>(current_health) / static_cast<float>(max_health);
        current_energy = state.robot_dynamic_status->current_chassis_energy();
        max_energy = state.robot_static_status->max_chassis_energy();
        energy_ratio = static_cast<float>(current_energy) / static_cast<float>(max_energy);
        current_experience = state.robot_dynamic_status->current_experience();
        experience_for_upgrade = state.robot_dynamic_status->experience_for_upgrade();
        level = state.robot_static_status->level();
        experience_ratio = static_cast<float>(current_experience) / static_cast<float>(experience_for_upgrade);
    } else {
        current_health = 0;
        max_health = 0;
        current_energy = 0;
        max_energy = 0;
        current_experience = 0;
        experience_for_upgrade = 0;
        level = 0;
        health_ratio = 0.0f;
        energy_ratio = 0.0f;
        experience_ratio = 0.0f;
    }

    // 血条
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
    ImGui::Text("血量: %d/%d", current_health, max_health);
    ImGui::PopStyleColor();
    ShowProgressBar(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), health_ratio, content_avail.x, progress_bar_height);

    // 能量条
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.3f, 0.7f, 1.0f, 1.0f));
    ImGui::Text("能量: %d/%d", current_energy, max_energy);
    ImGui::PopStyleColor();
    ShowProgressBar(ImVec4(0.3f, 0.7f, 1.0f, 1.0f), energy_ratio, content_avail.x, progress_bar_height);

    // 经验条
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.8f, 0.3f, 1.0f));
    ImGui::Text("经验: %d/%d (等级: %d)", current_experience, experience_for_upgrade, level);
    ImGui::PopStyleColor();
    ShowProgressBar(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), experience_ratio, content_avail.x, progress_bar_height);

    // 允许发弹量
    uint32_t remaining_ammo;
    if (state.robot_dynamic_status.has_value()) {
        remaining_ammo = state.robot_dynamic_status->remaining_ammo();
    } else {
        remaining_ammo = 0;
    }
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.8f, 1.0f, 1.0f));
    ImGui::Text("允许发弹量: %d", remaining_ammo);
    ImGui::PopStyleColor();
    ImGui::Spacing();

    // 指示灯
    bool is_auto_aim = state.auto_aim;
    bool is_gyro = state.gyro;
    bool is_deploy_mode;
    if (state.deploy_mode_status_sync.has_value()) {
        is_deploy_mode = state.deploy_mode_status_sync->status() == 1;
    } else {
        is_deploy_mode = false;
    }

    float text_width1 = ImGui::CalcTextSize("指示灯: ").x;
    float text_width2 = ImGui::CalcTextSize("自瞄").x;
    float text_width3 = ImGui::CalcTextSize("小陀螺").x;
    float text_width4 = ImGui::CalcTextSize("部署模式").x;
    float indicator_spacing = (content_avail.x - text_width1 - text_width2 - text_width3 - text_width4) / 4.0f;
    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "指示灯: ");
    ImGui::SameLine(text_width1 + indicator_spacing);
    ImGui::TextColored(is_auto_aim ? ImVec4(0.2f, 1.0f, 0.4f, 1.0f) : ImVec4(0.5, 0.5, 0.5, 1), "自瞄");
    ImGui::SameLine(text_width1 + text_width2 + indicator_spacing * 2);
    ImGui::TextColored(is_gyro ? ImVec4(0.2f, 1.0f, 0.4f, 1.0f) : ImVec4(0.5, 0.5, 0.5, 1), "小陀螺");
    ImGui::SameLine(text_width1 + text_width2 + text_width3 + indicator_spacing * 3);
    ImGui::TextColored(is_deploy_mode ? ImVec4(0.2f, 1.0f, 0.4f, 1.0f) : ImVec4(0.5, 0.5, 0.5, 1), "部署模式");
    ImGui::Spacing();

    // 设备连接状态
    const char *module_names[] = {
            "主控", "电源管理", "图传", "RFID", "UWB",
            "装甲板", "小弹丸", "大弹丸", "超级电容", "灯条",
            "激光检测"};

    ImGui::SameLine(0, 0);
    ImGui::TextColored(ImVec4(0.8f, 0.4f, 1.0f, 1.0f), "未连接设备: ");

    if (state.robot_module_status.has_value()) {
        uint32_t module_status[] = {
                state.robot_module_status->main_controller(),
                state.robot_module_status->power_manager(),
                state.robot_module_status->video_transmission(),
                state.robot_module_status->rfid(),
                state.robot_module_status->uwb(),
                state.robot_module_status->armor(),
                state.robot_module_status->small_shooter(),
                state.robot_module_status->big_shooter(),
                state.robot_module_status->capacitor(),
                state.robot_module_status->light_strip(),
                state.robot_module_status->laser_detection_module()};
        static_assert(std::size(module_names) == std::size(module_status));

        ImGui::SameLine(0, 0);
        ImGuiTextBuffer buffer;
        for (size_t i = 0; i < std::size(module_names); i++) {
            if (module_status[i] != 1) {
                if (!buffer.empty()) {
                    buffer.append(", ");
                }
                buffer.appendf("%s", module_names[i]);
            }
        }
        if (buffer.empty()) {
            ImGui::TextColored(ImVec4(1.0f, 1.0f, 1.0f, 1.0f), "（无）");
        } else {
            ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "%s", buffer.c_str());
        }
    } else {
        ImGui::SameLine(0, 0);
        ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "未知");
    }

    ImGui::End();
}
