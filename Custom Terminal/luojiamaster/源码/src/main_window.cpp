#include "main_window.h"
#include "panel/cup_map_panel.h"
#include "app/match_values.h"
#include "app/official_positions.h"
#include "app/cup_zones.h"
#include "app/ul_drawing.h"
#include "app/cup_role_status.h"
#include "keyboard_mouse_state_manager.h"
#include "logging/logging.h"
#include "panel/bottom_panel.h"
#include "panel/buff_panel.h"
#include "panel/crosshair.h"
#include "panel/custom_video_panel.h"
#include "panel/header_panel.h"
#include "panel/log_panel.h"
#include "panel/mini_map.h"
#include "panel/display_seats.h"
#include "panel/robot_status_panel.h"
#include "panel/start_panel.h"
#include "panel/teammate_panel.h"

namespace {

    std::optional<std::pair<std::string, std::string>> SplitByComma(const std::string &param) {
        size_t comma_pos = param.find(',');
        if (comma_pos != std::string::npos) {
            return std::make_pair(param.substr(0, comma_pos), param.substr(comma_pos + 1));
        }
        return std::nullopt;
    }

    std::optional<uint8_t> ParseByteParam(const std::string &param) {
        try {
            size_t parsed_size = 0;
            const unsigned long value = std::stoul(param, &parsed_size, 10);
            if (parsed_size == param.size() && value <= std::numeric_limits<uint8_t>::max()) {
                return static_cast<uint8_t>(value);
            }
        } catch (const std::exception &) {
        }
        return std::nullopt;
    }

    std::string MatchEvent2027(const Event &event, bool cup) {
        const auto &param = event.param();
        if (event.event_id() == 1) {
            // The defeated robot is first on the wire.
            if (auto robots = SplitByComma(param)) {
                const auto name = [](const std::string &id) {
                    if (id == "1" || id == "101") return std::string(id == "1" ? "红方重装" : "蓝方重装");
                    return GetRobotName(id);
                };
                return name(robots->second) + " 击败了 " + name(robots->first);
            }
        } else if (cup) {
            // These event parameters name absolute sides in protocol §2.2.7.
            // Unlike the GlobalUnitStatus control-state enums, they do not depend on the login.
            switch (event.event_id()) {
                case 2:
                    if (param == "11") return "R 前哨站已被摧毁";
                    if (param == "111") return "B 前哨站已被摧毁";
                    break;
                case 5:
                case 6: {
                    const std::string site = event.event_id() == 5 ? "R 前哨阵地" : "B 前哨阵地";
                    if (param == "1") return "红方临时控制" + site;
                    if (param == "2") return "红方完全控制" + site;
                    if (param == "3") return "蓝方临时控制" + site;
                    if (param == "4") return "蓝方完全控制" + site;
                    break;
                }
                case 7:
                    if (param == "1") return "红方完全控制 R 基地阵地";
                    if (param == "2") return "蓝方临时控制 R 基地阵地";
                    break;
                case 8:
                    if (param == "1") return "蓝方完全控制 B 基地阵地";
                    if (param == "2") return "红方临时控制 B 基地阵地";
                    break;
            }
        }
        auto text = "比赛事件 " + std::to_string(event.event_id());
        if (!param.empty()) text += " · " + param;
        return text;
    }

    void AppendLogBuffer(State &state, std::vector<LogEntry> &buffer, int type, const std::string &text) {
        const auto at = std::chrono::steady_clock::now();
        for (auto it = buffer.rbegin(); it != buffer.rend() && at - it->recorded < std::chrono::seconds(3); ++it) {
            if (it->text == text && it->type == type) {
                ++it->repeats;
                return;
            }
        }
        LogEntry log_entry;
        log_entry.recorded = at;
        time_t now = time(nullptr);
        tm *timeinfo = localtime(&now);
        strftime(log_entry.time, sizeof(log_entry.time), "%H:%M:%S", timeinfo);
        log_entry.type = type;
        log_entry.text = text;
        log_entry.sequence = state.next_log_sequence++;
        buffer.push_back(log_entry);
        if (buffer.size() > 50) {
            buffer.erase(buffer.begin());
        }
    }

    void EmitUiLog(int type, const char *scope, const std::string &text) {
        switch (type) {
            case 0:
                SPDLOG_INFO("{}{}", scope, text);
                break;
            case 1:
                SPDLOG_WARN("{}{}", scope, text);
                break;
            case 2:
                SPDLOG_ERROR("{}{}", scope, text);
                break;
            default:
                SPDLOG_INFO("{}{}", scope, text);
                break;
        }
    }

    ImVec2 FitImageSize(const ImVec2 &available_size, const ImVec2 &texture_size) {
        if (available_size.x <= 0.0f || available_size.y <= 0.0f || texture_size.x <= 0.0f || texture_size.y <= 0.0f) {
            return ImVec2(0.0f, 0.0f);
        }

        const float image_aspect = texture_size.x / texture_size.y;
        const float available_aspect = available_size.x / available_size.y;
        if (image_aspect > available_aspect) {
            return ImVec2(available_size.x, available_size.x / image_aspect);
        }
        return ImVec2(available_size.y * image_aspect, available_size.y);
    }

    MenuAction DrawCenteredMenu(const State &state, RoboGo::io::MqttClient &client, bool local_trial, bool waiting,
                                bool over_alliance_hud = false, luojiamaster::DisplaySeats *displays = nullptr) {
        PositionMatchMenu();
        return StartPanel(state, client, local_trial, over_alliance_hud, waiting, displays);
    }

    void DrawMatchNotice(const TimedMatchNotice &notice, const ImGuiViewport &view) {
        if (notice.text.empty() || std::chrono::steady_clock::now() >= notice.until) return;
        // One line below the scoreboard. The event log keeps the full message.
        auto *font = ImGui::GetFont();
        const float size = 2.f * std::round(std::clamp(std::min(view.Size.y / 42.f, view.Size.x / 62.f), 16.f, 40.f) / 2.f);
        const float max_width = std::max(1.f, view.Size.x * .50f - size);
        const char *start = notice.text.c_str();
        const char *end = start + std::min(notice.text.size(), notice.text.find_first_of("\r\n"));
        const char *visible_end = start;
        float width = font->CalcTextSizeA(size, max_width, 0.f, start, end, &visible_end).x;
        const bool shortened = visible_end != start + notice.text.size();
        float suffix_width = 0.f;
        if (shortened) {
            suffix_width = font->CalcTextSizeA(size, FLT_MAX, 0.f, "…").x;
            width = font->CalcTextSizeA(size, std::max(1.f, max_width - suffix_width), 0.f,
                                        start, end, &visible_end).x;
        }
        const float x = view.Pos.x + (view.Size.x - width - suffix_width) * .5f;
        const float y = view.Pos.y + view.Size.y * .21f;
        auto *draw = ImGui::GetForegroundDrawList();
        draw->AddRectFilled({x - .58f * size, y - .23f * size},
                            {x + width + suffix_width + .58f * size, y + 1.23f * size},
                            IM_COL32(12, 19, 24, 207), .27f * size);
        constexpr auto color = IM_COL32(255, 227, 159, 255);
        draw->AddText(font, size, {x, y}, color, start, visible_end);
        if (shortened) draw->AddText(font, size, {x + width, y}, color, "…");
    }

    void DrawDamageEdges(const ImGuiViewport &vp, float strength) {
        if (strength <= 0.f) return;
        auto *d = ImGui::GetForegroundDrawList();
        const auto a = vp.Pos, b = ImVec2(a.x + vp.Size.x, a.y + vp.Size.y);
        const float w = std::min(vp.Size.x, vp.Size.y) * .035f;
        const auto red = IM_COL32(170, 26, 28, static_cast<int>(105.f * strength));
        const auto clear = IM_COL32(170, 26, 28, 0);
        d->AddRectFilledMultiColor(a, {b.x, a.y+w}, red, red, clear, clear);
        d->AddRectFilledMultiColor({a.x, b.y-w}, b, clear, clear, red, red);
        d->AddRectFilledMultiColor({a.x, a.y+w}, {a.x+w, b.y-w}, red, clear, clear, red);
        d->AddRectFilledMultiColor({b.x-w, a.y+w}, {b.x, b.y-w}, clear, red, red, clear);
    }

    constexpr float kHeroRulerSpacingPx = 200.0f;
    constexpr ImU32 kRulerLineColor = IM_COL32(180, 80, 255, 120);
    constexpr ImU32 kRulerLabelColor = IM_COL32(255, 255, 255, 180);

    void DrawHeroRulerLines(ImDrawList *draw_list,
                            const ImVec2 &image_min,
                            const ImVec2 &image_max,
                            const ImVec2 &video_size,
                            float spacing_px) {
        if (video_size.y <= 0.0f) return;
        const float scale_y = (image_max.y - image_min.y) / video_size.y;
        for (int i = 1;; ++i) {
            const float screen_y = image_min.y + i * spacing_px * scale_y;
            if (screen_y >= image_max.y) break;
            draw_list->AddLine(ImVec2(image_min.x, screen_y), ImVec2(image_max.x, screen_y),
                               kRulerLineColor, 1.0f);
            const std::string label = std::to_string(static_cast<int>(i * spacing_px));
            draw_list->AddText(ImVec2(image_min.x + 4.0f, screen_y + 2.0f), kRulerLabelColor, label.c_str());
        }
    }

}// namespace

void AppendVehicleLog(State &state, int type, const std::string &text) {
    AppendLogBuffer(state, state.vehicle_logs, type, text);
    EmitUiLog(type, "本车日志: ", text);
}

void AppendSystemLog(State &state, int type, const std::string &text) {
    AppendLogBuffer(state, state.system_logs, type, text);
    EmitUiLog(type, "系统日志: ", text);
}

State CreateInitialState() {
    State state;
    for (size_t i = 0; i < std::size(state.red_robots); i++) {
        RobotStatus robot;
        robot.health = 0;
        robot.bullets = 0;
        state.red_robots[i] = robot;
        state.blue_robots[i] = robot;
    }
    return state;
}

MainWindowActions ShowMainWindow(const State &state,
                                 RoboGo::io::MqttClient &mqtt_client,
                                 ImTextureRef video_texture_ref,
                                 const ImVec2 &video_size,
                                 ImTextureRef custom_video_texture_ref,
                                 const ImVec2 &custom_video_size,
                                 const bool using_custom_video_as_main,
                                 const bool prefer_custom_video_as_main,
                                 const bool udp_video_display_ready,
                                 const bool custom_video_display_ready,
                                 const bool custom_video_hold_as_main,
                                 const bool udp_video_inverted,
                                 const ImTextureRef mini_map_texture_ref,
                                 const ImVec2 &mini_map_texture_size,
                                 const TeammateViewState &teammate_view, bool local_trial, bool alliance_menu_open,
                                 bool map_open, CupMapReplay* cup_map, luojiamaster::DisplaySeats *displays,
                                 luojiamaster::PingUi* pings) {
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGuiStyle &style = ImGui::GetStyle();
    float font_size = ImGui::GetFontSize();

    const bool alliance = state.competition == RoboGo::app::Competition::Ul2027;
    const bool cup_2027 = state.competition == RoboGo::app::Competition::Uc2027;
    if (!cup_2027 && !alliance) pings = nullptr;
    const bool menu_open = alliance ? alliance_menu_open : !is_in_game_mode();
    const auto display_now = std::chrono::steady_clock::now();
    if (RoboGo::app::MatchDisplayBlocked(state, display_now)) {
        // Skip all match windows, including full-map, menu and teammate views.
        ImGui::GetBackgroundDrawList()->AddRectFilled(viewport->Pos,
            {viewport->Pos.x+viewport->Size.x,viewport->Pos.y+viewport->Size.y},IM_COL32(12,17,23,255));
        ImGui::SetNextWindowPos(viewport->GetCenter(),ImGuiCond_Always,{.5f,.5f});
        ImGui::Begin("###SeatDisplayBlocked",nullptr,ImGuiWindowFlags_NoDecoration |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove);
        ImGui::TextColored({1.f,.81f,.39f,1.f},"%s",RoboGo::app::MatchDisplayBlockLabel(state,display_now).c_str());
        const bool leave = menu_open && ImGui::Button("返回赛事选择",{-1.f,0.f});
        ImGui::End();
        return {.return_to_events = leave};
    }
    const bool waiting_for_video = !udp_video_display_ready && !custom_video_display_ready;

    const bool heavy_front = displays && displays->platform.GetAuxDisplayStatus().open;
    const bool compact = heavy_front && displays->layout.compact;
    const bool expanded_map = map_open;
    if (!menu_open && (alliance || cup_2027) && mqtt_client.get_connection_state() == RoboGo::io::MqttClient::ConnectionState::Connected)
        DrawDamageEdges(*viewport, state.hud_changes.own_health.Strength(std::chrono::steady_clock::now()));
    if (!menu_open && (alliance || cup_2027) &&
        RoboGo::app::MatchClockFreshness(state, std::chrono::steady_clock::now()) == RoboGo::app::MatchReception::Stale &&
        mqtt_client.get_connection_state() == RoboGo::io::MqttClient::ConnectionState::Connected) {
        DrawMatchNotice({"赛况中断 · 等待更新", std::chrono::steady_clock::time_point::max()}, *viewport);
    } else if (state.match_notice && !menu_open &&
        mqtt_client.get_connection_state() == RoboGo::io::MqttClient::ConnectionState::Connected) {
        DrawMatchNotice(*state.match_notice, *viewport);
    } else if (!menu_open && state.video_source_notice &&
               std::chrono::steady_clock::now() < state.video_source_notice->until) {
        DrawMatchNotice(*state.video_source_notice, *viewport);
    }
    // The cup map covers the viewport. Video decoding/presentation is advanced
    // in the application loop, so the hidden full-size picture need not be drawn.
    const auto id = mqtt_client.get_client_id();
    const bool blue = id.size() == 3 && id.front() == '1';
    if (expanded_map && !alliance)
        return ShowCupExpandedMap(state,mini_map_texture_ref,mini_map_texture_size,cup_2027,blue,
                                  cup_map,&teammate_view,pings);
    if (!expanded_map && teammate_view.count > 0 && teammate_view.take_main_screen &&
        mqtt_client.get_connection_state() == RoboGo::io::MqttClient::ConnectionState::Connected) {
        unsigned drawn_mask = 0;
        const int clicked = ShowTeammateOverview(teammate_view, menu_open, local_trial, drawn_mask);
        const auto action = menu_open ? DrawCenteredMenu(state, mqtt_client, local_trial, waiting_for_video, alliance, displays)
                                      : MenuAction::None;
        return {.return_to_events = action == MenuAction::ReturnToEvents,
                .close_menu = action == MenuAction::Resume,
                .teammate_slot_clicked = clicked, .map_drawn_mask = drawn_mask,
                .toggle_match_signal = action == MenuAction::ToggleMatchSignal,
                .toggle_peer_style = action == MenuAction::TogglePeerStyle};
    }

    const ImTextureRef background_video_texture_ref = using_custom_video_as_main
                                                              ? custom_video_texture_ref
                                                              : video_texture_ref;
    const ImVec2 background_video_size = using_custom_video_as_main
                                                 ? custom_video_size
                                                 : video_size;
    ImVec2 main_image_min(0.0f, 0.0f);
    ImVec2 main_image_max = viewport->Size;
    // 主画面用「粗」超时：自定义流断包时继续显示最后一帧（最多 kCustomVideoFallbackTimeout），
    // 而不是留一片黑。所以按 H 之后切到自定义流，断包时画面只会冻住、不会消失。
    const bool main_image_available = using_custom_video_as_main
                                              ? ((alliance || heavy_front) ? custom_video_display_ready : custom_video_hold_as_main)
                                              : udp_video_display_ready;
    if (!menu_open && !main_image_available) {
        // Background layer: never intercept input or cover the existing login/menu.
        const char *label = using_custom_video_as_main ? "等待工业相机图传" : "等待官方图传";
        const auto size = ImGui::CalcTextSize(label);
        const auto p = ImVec2(viewport->Pos.x + (viewport->Size.x - size.x) * 0.5f,
                              viewport->Pos.y + viewport->Size.y * ((alliance || heavy_front) ? 0.5f : 0.15f) + style.ItemSpacing.y);
        ImGui::GetBackgroundDrawList()->AddText(p, IM_COL32(201, 210, 215, 255), label);
    }
    if (main_image_available && background_video_texture_ref.GetTexID() != ImTextureID_Invalid) {
        ImDrawList *draw_list = ImGui::GetBackgroundDrawList();
        // 180° 旋转放在 GPU 做（UV 翻转），避免 CPU 逐像素交换整帧 1080p 数据。
        // 这一步原来在解码管线里用 CPU 做，是画面卡顿/操作延迟的主要来源之一。
        const bool main_video_inverted = using_custom_video_as_main ? false : udp_video_inverted;
        const ImVec2 uv0 = main_video_inverted ? ImVec2(1.0f, 1.0f) : ImVec2(0.0f, 0.0f);
        const ImVec2 uv1 = main_video_inverted ? ImVec2(0.0f, 0.0f) : ImVec2(1.0f, 1.0f);
        if (background_video_size.x > 0.0f && background_video_size.y > 0.0f && (alliance || using_custom_video_as_main)) {
            const ImVec2 fitted_size = FitImageSize(viewport->Size, background_video_size);
            main_image_min = ImVec2((viewport->Size.x - fitted_size.x) * 0.5f,
                                    (viewport->Size.y - fitted_size.y) * 0.5f);
            main_image_max = ImVec2(main_image_min.x + fitted_size.x, main_image_min.y + fitted_size.y);
            draw_list->AddImage(background_video_texture_ref, main_image_min, main_image_max, uv0, uv1);
        } else {
            draw_list->AddImage(background_video_texture_ref, ImVec2(0, 0), viewport->Size, uv0, uv1);
        }
    }
    {
        const uint32_t robot_id = state.robot_static_status.has_value()
                                          ? state.robot_static_status->robot_id() : 0;
        const bool is_hero = (robot_id == 1 || robot_id == 101);
        const bool is_deploy_mode = state.deploy_mode_status_sync.has_value()
                                    && state.deploy_mode_status_sync->status() == 1;
        if (!alliance && is_hero && is_deploy_mode && main_image_available) {
            DrawHeroRulerLines(ImGui::GetBackgroundDrawList(),
                               main_image_min, main_image_max,
                               background_video_size, kHeroRulerSpacingPx);
        }
    }

    if (alliance &&
        mqtt_client.get_connection_state() != RoboGo::io::MqttClient::ConnectionState::Connected) {
        const auto action = DrawCenteredMenu(state, mqtt_client, local_trial, waiting_for_video);
        return {.return_to_events = action == MenuAction::ReturnToEvents};
    }
    if (expanded_map) {
        ShowAllianceExpandedMap(mini_map_texture_ref, mini_map_texture_size, blue, local_trial,pings,state.loopback_source);
        return {};
    }
    // The first click after opening the menu must not hit an underlying HUD widget.
    ImGui::PushItemFlag(ImGuiItemFlags_Disabled, menu_open && MatchMenuBounds().Contains(ImGui::GetMousePos()));
    // Let a match-sized viewport enlarge readouts without making the video insets larger.
    // Discrete pixel sizes keep dragging the window from creating a new font for every pixel.
    const float usable_text = std::min(viewport->Size.y / 58.f, viewport->Size.x / 90.f);
    const float match_font = std::clamp(2.f * std::floor(usable_text / 2.f), font_size, std::max(font_size, 38.f));
    const float large_view = alliance ? std::clamp(4.f * (match_font / font_size - 1.f), 0.f, 1.f) : 0.f;
    if (large_view > 0.f) {
        ImGui::PushFont(nullptr, style.FontSizeBase * match_font / font_size);
        font_size = ImGui::GetFontSize();
    }
    const float left_panel_top = alliance ? std::max(viewport->Size.y * (.09f + .01f * large_view), 4.f * ImGui::GetTextLineHeightWithSpacing() + 4.f)
                                          : viewport->Size.y * .15f;
    // Wider monitors leave more space for video once the side readouts reach a comfortable width.
    const float left_panel_width = alliance ? std::min(viewport->Size.x * .30f, std::clamp(viewport->Size.x * (.20f - .02f * large_view), 14.f * font_size, 28.f * font_size))
                                            : viewport->Size.x * .20f;
    const bool heavy = id == "1" || id == "101";
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, left_panel_top));
    bool open_menu = false;
    if (alliance) {
        open_menu = ShowAllianceHeader(state, local_trial, blue, heavy);
    } else ShowHeaderPanel(state, local_trial);

    const float legacy_status_height = font_size * (compact ? 9 : 12) + style.SeparatorSize + 4.0f * 4 + style.ItemSpacing.y * 10 + style.WindowPadding.y * 2;
    const float robot_status_panel_height = alliance ? std::min(legacy_status_height, (viewport->Size.y-left_panel_top)*.49f)
                                                    : legacy_status_height;
    ImGui::SetNextWindowPos(ImVec2(0, viewport->Size.y - robot_status_panel_height), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(left_panel_width, robot_status_panel_height));
    ShowRobotStatusPanel(state,compact);

    const float left_panel_total_height = viewport->Size.y - (alliance ? left_panel_top : viewport->Size.y * .2f) - robot_status_panel_height;
    bool toggle_main_video = false;
    bool toggle_udp_video_inversion_requested = false;
    if (!heavy_front) {
        const float left_panel_spacing = style.ItemSpacing.y;
        const float custom_video_panel_height = std::max(1.f,(left_panel_total_height - left_panel_spacing) * (alliance ? .61f : .5f));
        const float log_panel_height = left_panel_total_height - left_panel_spacing - custom_video_panel_height;
        const ImTextureRef secondary_video_texture_ref = using_custom_video_as_main
                                                                 ? video_texture_ref
                                                                 : custom_video_texture_ref;
        const ImVec2 secondary_video_size = using_custom_video_as_main
                                                    ? video_size
                                                    : custom_video_size;
        const bool secondary_video_display_ready = using_custom_video_as_main
                                                           ? udp_video_display_ready
                                                           : custom_video_display_ready;
        const char *secondary_video_title = alliance ? (using_custom_video_as_main ? "官方图传" : "工业相机") : using_custom_video_as_main
                                                    ? "UDP 视频流"
                                                    : "本车视频";
        std::string secondary_video_unavailable_message;
        if (!secondary_video_display_ready) {
            if (alliance) {
                secondary_video_unavailable_message = using_custom_video_as_main ? "等待官方图传" : "等待工业相机";
            } else if (using_custom_video_as_main) {
                secondary_video_unavailable_message = prefer_custom_video_as_main
                                                              ? "UDP 视频流当前不可用。"
                                                              : "UDP 视频流当前不可用，主画面正在临时使用 CustomByteBlock 视频流；UDP 恢复后会自动切回。";
            } else if (udp_video_display_ready) {
                secondary_video_unavailable_message = prefer_custom_video_as_main
                                                              ? "CustomByteBlock 视频流当前不可用，恢复后会自动切换到主画面。"
                                                              : "等待 CustomByteBlock 视频流...";
            } else {
                secondary_video_unavailable_message = prefer_custom_video_as_main
                                                              ? "当前两路视频都不可用，主画面偏好为 CustomByteBlock 视频流。"
                                                              : "当前两路视频都不可用，主画面偏好为 UDP 视频流。";
            }
        }

        ImGui::SetNextWindowPos(ImVec2(0, left_panel_top), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(left_panel_width, custom_video_panel_height));
        toggle_udp_video_inversion_requested = ShowCustomVideoPanel(
                secondary_video_texture_ref,
                secondary_video_size,
                secondary_video_title,
                secondary_video_display_ready,
                secondary_video_unavailable_message,
                udp_video_inverted, !alliance || using_custom_video_as_main, alliance ? &toggle_main_video : nullptr);

        ImGui::SetNextWindowPos(ImVec2(0, left_panel_top + custom_video_panel_height + left_panel_spacing), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(left_panel_width, log_panel_height));
        ShowLogPanel(state);
    }

    MenuAction menu_action = MenuAction::None;
    if (!alliance && is_in_game_mode()) {
        ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, viewport->Size.y));
        ShowCrosshair(state);
    }

    const float mini_map_width = left_panel_width;
    float mini_map_height = mini_map_width / 28 * 15;
    if (alliance || cup_2027) {
        const float aspect = alliance ? 1.f / RoboGo::app::ul_drawing::LeagueMapAspect(mini_map_texture_size) :
            (mini_map_texture_size.x > 0.f ? mini_map_texture_size.y / mini_map_texture_size.x : 2.f / 3.f);
        mini_map_height = std::min(viewport->Size.y * .33f, mini_map_width * aspect
                                   + ImGui::GetTextLineHeightWithSpacing() + 2.f * style.WindowPadding.y);
    }
    const bool peers_above_map = cup_2027 && cup_map;
    const float mini_cards_height = peers_above_map && !teammate_view.collapsed ?
        std::min(viewport->Size.y*.13f, ImGui::GetTextLineHeightWithSpacing() + mini_map_width*.27f) : 0.f;
    mini_map_height += mini_cards_height;
    unsigned mini_drawn = 0;
    if (heavy_front) {
        mini_map_height = 0.f;
    } else {
        ImGui::SetNextWindowPos(ImVec2(viewport->Size.x - mini_map_width, viewport->Size.y - mini_map_height), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(mini_map_width, mini_map_height));
        if (alliance) ShowAllianceVenueMap(mini_map_texture_ref, mini_map_texture_size, blue,pings,!menu_open);
        else if (cup_2027) ShowCupVenueMap(state,mini_map_texture_ref, mini_map_texture_size, blue, !id.empty(), cup_map,
            peers_above_map ? &teammate_view : nullptr, mini_cards_height, &mini_drawn,pings,!menu_open);
        else ShowMiniMap(state, mqtt_client, mini_map_texture_ref, mini_map_texture_size, cup_map && cup_map->Local() ? cup_map : nullptr);
    }

    // 给地图和增益留出位置。宽屏上小窗高度封顶，左右两侧不会挤到主画面中间。
    const float sidebar_room = viewport->Size.y - left_panel_top - mini_map_height;
    const float sidebar_max = std::min(viewport->Size.y * (alliance ? .29f : .43f),
                                       std::max(0.f, sidebar_room - 3.f * ImGui::GetTextLineHeightWithSpacing()));
    const float teammate_panel_height = (heavy_front || peers_above_map) ? 0.f : ShowTeammateSidebar(teammate_view,
            {viewport->Pos.x + viewport->Size.x - left_panel_width, viewport->Pos.y + left_panel_top},
            left_panel_width, sidebar_max);

    float buff_panel_width = left_panel_width;
    // 小窗和 Buff 面板之间留 6 像素，不然两块面板会贴在一起像被压扁了。
    float buff_panel_top = left_panel_top + teammate_panel_height
                           + (teammate_panel_height > 0.0f ? 6.0f : 0.0f);
    float buff_panel_height = viewport->Size.y - buff_panel_top - mini_map_height;
    if (buff_panel_height < 0.0f) {
        buff_panel_height = 0.0f;
    }
    if (!compact || !state.active_buffs.empty()) {
        ImGui::SetNextWindowPos(ImVec2(viewport->Size.x - buff_panel_width, buff_panel_top), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(buff_panel_width, buff_panel_height));
        ShowBuffPanel(state);
    }

    if (!menu_open && !expanded_map && using_custom_video_as_main && main_image_available) {
        const auto center = ImVec2(viewport->Pos.x + viewport->Size.x * .5f,
                                   viewport->Pos.y + viewport->Size.y * .5f);
        const auto top = ImVec2(center.x - 64.f, center.y + 65.f);
        auto *draw = ImGui::GetForegroundDrawList();
        char label[64];
        if (state.aim_reference_percent) std::snprintf(label, sizeof(label), "命中参考  %d%%", int(std::lround(*state.aim_reference_percent)));
        else std::snprintf(label, sizeof(label), "命中参考  --");
        const float width = std::max(128.f, ImGui::CalcTextSize(label).x);
        const float bar_y = top.y + ImGui::GetFontSize() + 6.f;
        draw->AddRectFilled({top.x - 8.f, top.y - 5.f}, {top.x + width + 8.f, bar_y + 11.f},
                            IM_COL32(9,18,26,155), 5.f);
        draw->AddText(top, IM_COL32(209,242,241,240), label);
        draw->AddRectFilled({top.x,bar_y}, {top.x+width,bar_y+5.f}, IM_COL32(190,215,220,55), 2.f);
        if (state.aim_reference_percent)
            draw->AddRectFilled({top.x,bar_y}, {top.x+width * *state.aim_reference_percent/100.f,bar_y+5.f}, IM_COL32(82,216,195,220), 2.f);
    }
    ShowBottomPanel(state);
    if (large_view > 0.f) ImGui::PopFont();
    ImGui::PopItemFlag();
    if (menu_open) menu_action = DrawCenteredMenu(state, mqtt_client, local_trial, waiting_for_video, alliance, displays);

    if (!alliance && !cup_2027 && local_trial && is_in_game_mode()) {
        const ImVec2 p(viewport->Pos.x + style.WindowPadding.x, viewport->Pos.y + style.WindowPadding.y);
        ImGui::GetForegroundDrawList()->AddText(p, IM_COL32(246,207,105,255), "本地测试");
    }
    return MainWindowActions{.toggle_udp_video_inversion = toggle_udp_video_inversion_requested,
                             .return_to_events = menu_action == MenuAction::ReturnToEvents,
                             .close_menu = menu_action == MenuAction::Resume,
                             .open_menu = open_menu,
                             .toggle_main_video = toggle_main_video,
                             .commander_team = menu_action == MenuAction::CommanderRed ? 0 :
                                               menu_action == MenuAction::CommanderBlue ? 1 : -1,
                             .map_drawn_mask = mini_drawn,
                             .toggle_match_signal = menu_action == MenuAction::ToggleMatchSignal,
                             .toggle_peer_style = menu_action == MenuAction::TogglePeerStyle};
}

void UpdateState(State &state) {
    auto now = std::chrono::steady_clock::now();
    const std::size_t previous_size = state.active_buffs.size();
    RoboGo::app::ExpireHudTimers(state, now);
    const std::size_t removed = previous_size - state.active_buffs.size();
    if (removed > 0) {
        SPDLOG_DEBUG("清理过期Buff removed={} remaining={}", removed, state.active_buffs.size());
    }
}

void PublishCustomControlIfDue(State &state, RoboGo::io::MqttClient &mqtt_client) {
    const auto now = std::chrono::steady_clock::now();
    if (!IsCustomControlPublishDue(state.last_custom_control_publish_time, now)) {
        return;
    }
    if (!state.robot_static_status.has_value() || !state.global_unit_status.has_value()) {
        return;
    }

    const auto &robot_health = state.global_unit_status->robot_health();
    const auto robot_health_size = robot_health.size();
    const auto half_robot_health_size = robot_health_size / 2;
    if (half_robot_health_size < static_cast<int>(kCustomControlRobotCount)
        || robot_health_size < half_robot_health_size + static_cast<int>(kCustomControlRobotCount)) {
        return;
    }

    std::array<uint16_t, kCustomControlRobotCount> enemy_health{};
    for (size_t k = 0; k < kCustomControlRobotCount; k++) {
        const int enemy_index = half_robot_health_size + static_cast<int>(k);
        const uint16_t hp = static_cast<uint16_t>(std::min(robot_health[enemy_index], uint32_t{65535}));
        enemy_health[k] = hp;
    }

    static uint8_t debug_increment_counter = 0;
    const uint8_t current_debug_counter = debug_increment_counter;
    debug_increment_counter = static_cast<uint8_t>(debug_increment_counter + 1);
    auto data = BuildCustomControlPayload(enemy_health,
                                          state.air_support_custom_control,
                                          current_debug_counter,
                                          now);

    CustomControl custom_control;
    custom_control.set_data(std::string(data.begin(), data.end()));
    std::string serialized;
    if (custom_control.SerializeToString(&serialized)) {
        mqtt_client.publish("CustomControl", serialized);
        state.last_custom_control_publish_time = now;
    }
    SPDLOG_INFO("空中支援呼叫数据: 是否呼叫={}", data[kCustomControlAirSupportCallOffset]);
    if (state.air_support_custom_control.previous_counter_remaining.has_value()) {
        SPDLOG_INFO("空中支援反制次数数据: 剩余反制次数={}",
                    *state.air_support_custom_control.previous_counter_remaining);
    } else {
        SPDLOG_INFO("空中支援反制次数数据: 剩余反制次数=unknown");
    }
    if (data[kCustomControlCounterCooldownOffset] != kInactiveAirSupportCounterCooldown) {
        SPDLOG_INFO("空中支援反制45s倒计时: 剩余={}s", data[kCustomControlCounterCooldownOffset]);
    }
    SPDLOG_INFO("CustomControl 已发出: 英雄={} 工程={} 步兵3={} 步兵4={} 哨兵={} 空中支援={} 反制倒计时={} 计数器={}",
                enemy_health[0],
                enemy_health[1],
                enemy_health[2],
                enemy_health[3],
                enemy_health[4],
                data[kCustomControlAirSupportCallOffset],
                data[kCustomControlCounterCooldownOffset],
                data[kCustomControlDebugCounterOffset]);
}

void HandleMqttMessage(State &state,
                       RoboGo::io::MqttClient &mqtt_client,
                       const std::string &topic,
                       const std::string &payload,
                       const CustomByteBlockPacketHandler &custom_byte_block_packet_handler,
                       std::chrono::steady_clock::time_point received_at) {
    const auto for_login = [&] {
        return state.seat_confirmed && state.robot_static_status && state.robot_static_status->has_robot_id() &&
               mqtt_client.get_client_id() == std::to_string(state.robot_static_status->robot_id());
    };
    // MQTT 入站消息的统一分发入口：
    // 1. 根据 topic 选择对应的 protobuf 类型并反序列化 payload。
    // 2. 把最新数据写入 State，供各个 ImGui 面板读取显示。
    const auto log_parse_failure = [&](const std::string &current_topic) {
        SPDLOG_ERROR("MQTT消息解析失败 topic={} bytes={}", current_topic, payload.size());
    };
    const auto log_parse_success = [&](const std::string &current_topic, const auto &) {
        SPDLOG_DEBUG("MQTT消息解析成功 topic={}", current_topic);
    };

    // 普通同步类消息：解析成功后直接覆盖 State 中的最新快照。
    if (topic == "GameStatus") {
        GameStatus game_status;
        if (game_status.ParseFromString(payload)) {
            log_parse_success(topic, game_status);
            const bool comparable = state.game_status && state.game_status->has_is_paused() &&
                game_status.has_is_paused() && !state.awaiting_clock_recovery &&
                state.game_status->current_round() == game_status.current_round() &&
                state.game_status->current_stage() == 4 && game_status.current_stage() == 4 &&
                RoboGo::app::MatchClockFreshness(state, received_at) == RoboGo::app::MatchReception::Current;
            if (comparable && game_status.is_paused() != state.game_status->is_paused())
                AppendSystemLog(state, 0, game_status.is_paused() ? "比赛暂停" : "比赛恢复");
            if (state.awaiting_clock_recovery || game_status.current_stage() != 4 ||
                !game_status.current_round() ||
                RoboGo::app::MatchClockFreshness(state, received_at) != RoboGo::app::MatchReception::Current)
                state.radar_info_to_client.reset();
            RoboGo::app::ApplyMatchClock(state, std::move(game_status), received_at);
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "GlobalUnitStatus") {
        GlobalUnitStatus global_unit_status;
        if (global_unit_status.ParseFromString(payload)) {
            log_parse_success(topic, global_unit_status);
            RoboGo::app::TrackCupOwnership(state, global_unit_status, received_at);
            state.global_unit_status = global_unit_status;
            state.units_received_at = received_at;
            RoboGo::app::ObserveUlHealthCaps(state);
            if (state.competition == RoboGo::app::Competition::Ul2027) {
                RoboGo::app::ObserveLeagueControl(state, received_at);
                const bool playing = !state.awaiting_clock_recovery &&
                    RoboGo::app::CanShowScoreChange(state, received_at);
                for (bool blue : {false, true})
                    state.hud_changes.control[blue].Observe(RoboGo::app::ControlDegree2027(state, blue), received_at, playing);
            } else if (state.competition == RoboGo::app::Competition::Uc2027) {
                const bool playing = RoboGo::app::CanShowScoreChange(state, received_at);
                for (bool blue : {false, true})
                    state.hud_changes.cup_base[blue].Observe(RoboGo::app::CupBaseHp(state, blue), received_at, playing);
                // Keep the wire order even for a commander with no robot identity.
                const auto ally = global_unit_status.has_total_cp_ally()
                    ? std::optional<uint32_t>(global_unit_status.total_cp_ally()) : std::nullopt;
                const auto opponent = global_unit_status.has_total_cp_enemy()
                    ? std::optional<uint32_t>(global_unit_status.total_cp_enemy()) : std::nullopt;
                state.hud_changes.cup_points[0].Observe(ally, received_at, playing);
                state.hud_changes.cup_points[1].Observe(opponent, received_at, playing);
            }
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "GlobalLogisticsStatus") {
        GlobalLogisticsStatus global_logistics_status;
        if (global_logistics_status.ParseFromString(payload)) {
            log_parse_success(topic, global_logistics_status);
            state.global_logistics_status = global_logistics_status;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "GlobalSpecialMechanism") {
        GlobalSpecialMechanism global_special_mechanism;
        if (global_special_mechanism.ParseFromString(payload)) {
            log_parse_success(topic, global_special_mechanism);
            state.global_special_mechanism = global_special_mechanism;
            state.cup_mechanism_at = received_at;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "Event") {
        Event event;
        if (event.ParseFromString(payload)) {
            log_parse_success(topic, event);
            {
                if (!event.has_event_id()) return;
                const bool cup = state.competition == RoboGo::app::Competition::Uc2027;
                std::string text;
                if (cup && event.event_id() == 15) {
                    state.cup_last_assembly_result = RoboGo::app::CupAssemblyResultCode(event.param());
                    text = "装配通报 · " + (state.cup_last_assembly_result
                        ? RoboGo::app::CupAssemblyResultName(*state.cup_last_assembly_result)
                        : std::string("结果未识别"));
                } else {
                    text = MatchEvent2027(event, cup);
                }
                if (!text.starts_with("比赛事件 ") && (!state.match_notice || state.match_notice->text != text ||
                    received_at >= state.match_notice->until))
                    state.match_notice = TimedMatchNotice{text, received_at + std::chrono::seconds(5)};
                AppendSystemLog(state, 0, text);
                return;
            }
            LogEntry log_entry;
            time_t now = time(nullptr);
            tm *timeinfo = localtime(&now);
            strftime(log_entry.time, sizeof(log_entry.time), "%H:%M:%S", timeinfo);
            log_entry.type = 0;
            switch (event.event_id()) {
                case 1: {
                    // 击杀事件（参数 1 为被击杀者，参数 2 为击杀者，如"1,101"，代表蓝方英雄击击毁红方英雄）
                    auto parts = SplitByComma(event.param());
                    if (parts.has_value()) {
                        log_entry.text = GetRobotName(parts->first) + " 击杀了 " + GetRobotName(parts->second);
                    } else {
                        log_entry.text = "击杀事件: " + event.param();
                    }
                    break;
                }
                case 2: {
                    // 前哨站被摧毁事件（参数值为被击毁的目标 id，红方前哨站为 11，蓝方前哨站为 111）
                    const std::string &param = event.param();
                    std::string target_name;
                    if (param == "11") {
                        target_name = "红方前哨站";
                    } else if (param == "111") {
                        target_name = "蓝方前哨站";
                    } else {
                        target_name = "前哨站" + param;
                    }
                    log_entry.text = target_name + "被摧毁";
                    break;
                }
                case 3: {
                    // TODO 暂时不处理
                    return;
                    // 当前大能量机关被成功激活的灯臂数量、平均环数（仅大能量机关被激活时触发该事件，参数值为激活成功臂数，平均环数(浮点数)，比如”10,9.6”代表激活十个灯臂，平均环数为 9.6）
                    auto parts = SplitByComma(event.param());
                    if (parts.has_value()) {
                        log_entry.text = "大能量机关激活成功: " + parts->first + "个灯臂，平均环数" + parts->second;
                    } else {
                        log_entry.text = "大能量机关激活: " + event.param();
                    }
                    break;
                }
                case 4: {
                    // 能量机关进入已激活状态（激活类型 1：小能量机关，2：大能量机关）
                    const std::string &param = event.param();
                    if (param == "1") {
                        log_entry.text = "小能量机关已激活";
                    } else if (param == "2") {
                        log_entry.text = "大能量机关已激活";
                    } else {
                        log_entry.text = "能量机关已激活: " + param;
                    }
                    break;
                }
                case 5: {
                    // TODO 暂时不处理
                    return;
                    // 己方英雄造成狙击伤害（参数值为累计造成狙击伤害数量）
                    log_entry.text = "己方英雄累计狙击伤害: " + event.param();
                    break;
                }
                case 6: {
                    // TODO 暂时不处理
                    return;
                    // 对方英雄造成狙击伤害（参数值为累计造成狙击伤害数量）
                    log_entry.text = "对方英雄累计狙击伤害: " + event.param();
                    break;
                }
                case 7: {
                    // 对方呼叫空中支援（无参数值）
                    NoteOpponentAirSupportCalled(state.air_support_custom_control);
                    log_entry.text = "对方呼叫空中支援";
                    break;
                }
                case 8: {
                    // 对方空中支援被反制（参数值为己方还剩余的可反制次数）
                    const std::string &param = event.param();
                    if (auto remaining = ParseByteParam(param); remaining.has_value()) {
                        if (NoteAirSupportCounterRemaining(state.air_support_custom_control,
                                                           *remaining,
                                                           std::chrono::steady_clock::now())) {
                            SPDLOG_INFO("空中支援反制45s倒计时开始: 己方剩余反制次数={}", *remaining);
                        }
                    }
                    log_entry.text = "对方空中支援被反制，己方剩余反制次数: " + param;
                    break;
                }
                case 9: {
                    // 飞镖命中（第一个参数为命中方，1 为红方命中，2 为蓝方命中；第二个参数值为命中目标）
                    auto parts = SplitByComma(event.param());
                    if (parts.has_value()) {
                        std::string side_name = (parts->first == "1") ? "红方" : "蓝方";
                        const std::string &target = parts->second;

                        std::string target_name;
                        if (target == "1") target_name = "前哨站";
                        else if (target == "2")
                            target_name = "基地固定目标";
                        else if (target == "3")
                            target_name = "基地随机固定目标";
                        else if (target == "4")
                            target_name = "基地随机移动目标";
                        else if (target == "5")
                            target_name = "基地末端移动目标";
                        else
                            target_name = "目标" + target;

                        log_entry.text = side_name + "飞镖命中" + target_name;
                    } else {
                        log_entry.text = "飞镖命中: " + event.param();
                    }
                    break;
                }
                case 10: {
                    // 对方飞镖闸门开启（无参数）
                    log_entry.text = "对方飞镖闸门开启";
                    break;
                }
                case 11: {
                    // TODO 暂时不处理
                    return;
                    // 基地遭到攻击（无参数值，每次触发存在 5s 内置冷却）
                    log_entry.text = "基地遭到攻击";
                    break;
                }
                case 12: {
                    // 对方前哨站停转（无参数）
                    log_entry.text = "对方前哨站停转";
                    break;
                }
                case 13: {
                    // 对方基地护甲展开（无参数）
                    log_entry.text = "对方基地护甲展开";
                    break;
                }
                case 14: {
                    // 装配过程中对方请求四级装配，进入强制退出缓冲期（无参数）
                    log_entry.text = "装配过程中对方请求四级装配，进入强制退出缓冲期";
                    break;
                }
                case 15: {
                    // 装配结果事件(0 成功，1 拔出，2 超时，3 离开装配区过久，4 工程战亡，5 四级难度未满足完成协作时限，6 主动退出，7 完成装配但结算时未检测到有能量单元，8 缓冲期到期，装配流程强制结束)
                    const std::string &param = event.param();
                    std::string result_name;
                    if (param == "0") result_name = "成功";
                    else if (param == "1")
                        result_name = "拔出";
                    else if (param == "2")
                        result_name = "超时";
                    else if (param == "3")
                        result_name = "离开装配区过久";
                    else if (param == "4")
                        result_name = "工程战亡";
                    else if (param == "5")
                        result_name = "四级难度未满足完成协作时限";
                    else if (param == "6")
                        result_name = "主动退出";
                    else if (param == "7")
                        result_name = "完成装配但结算时未检测到有能量单元";
                    else if (param == "8")
                        result_name = "缓冲期到期，装配流程强制结束";
                    else
                        result_name = "未知结果(" + param + ")";
                    log_entry.text = "装配结果: " + result_name;
                    break;
                }
                default: {
                    log_entry.text = "未知事件: ID=" + std::to_string(event.event_id()) + ", 参数=" + event.param();
                    break;
                }
            }
            AppendSystemLog(state, log_entry.type, log_entry.text);
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotInjuryStat") {
        RobotInjuryStat robot_injury_stat;
        if (robot_injury_stat.ParseFromString(payload)) {
            log_parse_success(topic, robot_injury_stat);
            state.robot_injury_stat = robot_injury_stat;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotRespawnStatus") {
        RobotRespawnStatus robot_respawn_status;
        if (robot_respawn_status.ParseFromString(payload)) {
            log_parse_success(topic, robot_respawn_status);
            state.robot_respawn_status = robot_respawn_status;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotStaticStatus") {
        RobotStaticStatus robot_static_status;
        if (robot_static_status.ParseFromString(payload)) {
            log_parse_success(topic, robot_static_status);
            const bool changed_seat =
                state.robot_static_status && state.robot_static_status->has_robot_id() && robot_static_status.has_robot_id() &&
                state.robot_static_status->robot_id() != robot_static_status.robot_id();
            if (changed_seat) RoboGo::app::ResetMatchSnapshot(state, robot_static_status.robot_id());
            state.robot_static_status = robot_static_status;
            state.seat_confirmed = robot_static_status.has_robot_id();
            if (!state.seat_confirmed) state.radar_info_to_client.reset();
            RoboGo::app::ObserveUlHealthCaps(state);
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotDynamicStatus") {
        RobotDynamicStatus robot_dynamic_status;
        if (robot_dynamic_status.ParseFromString(payload)) {
            log_parse_success(topic, robot_dynamic_status);
            if (robot_dynamic_status.has_current_health()) {
                const bool playing = !state.awaiting_clock_recovery && state.robot_static_status && state.robot_static_status->has_robot_id() &&
                    RoboGo::app::CanShowScoreChange(state, received_at);
                auto &hp = state.hud_changes.own_health;
                const auto next = robot_dynamic_status.current_health();
                if (playing && hp.current && next < *hp.current && received_at >= hp.received &&
                    received_at - hp.received < RoboGo::app::kMatchClockTimeout)
                    AppendSystemLog(state, 0, "本车血量降至 " + std::to_string(next));
                hp.Observe(next, received_at, playing);
            }
            state.robot_dynamic_status = robot_dynamic_status;
            state.body_received_at = received_at;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotModuleStatus") {
        RobotModuleStatus robot_module_status;
        if (robot_module_status.ParseFromString(payload)) {
            log_parse_success(topic, robot_module_status);
            state.robot_module_status = robot_module_status;
            state.modules_received_at = received_at;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotPosition") {
        // 2027 §2.2.13 未给出坐标单位和原点，不与 §2.2.19 的厘米坐标混画。
        RobotPosition robot_position;
        if (robot_position.ParseFromString(payload)) {
            log_parse_success(topic, robot_position);
            state.robot_position = robot_position;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "Buff") {
        Buff buff;
        if (buff.ParseFromString(payload)) {
            log_parse_success(topic, buff);
            BuffWithTimestamp buff_entry;
            buff_entry.buff = buff;
            buff_entry.update_time = std::chrono::steady_clock::now();
            auto it = std::ranges::find_if(state.active_buffs, [&buff](const BuffWithTimestamp &existing) {
                return existing.buff.robot_id() == buff.robot_id() && existing.buff.buff_type() == buff.buff_type();
            });
            if (it != state.active_buffs.end()) {
                it->buff = buff;
                it->update_time = buff_entry.update_time;
                SPDLOG_INFO("更新Buff robot_id={} buff_type={} left_time={}",
                            buff.robot_id(),
                            buff.buff_type(),
                            buff.buff_left_time());
            } else {
                state.active_buffs.push_back(buff_entry);
                SPDLOG_INFO("新增Buff robot_id={} buff_type={} left_time={}",
                            buff.robot_id(),
                            buff.buff_type(),
                            buff.buff_left_time());
            }
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "PenaltyInfo") {
        PenaltyInfo penalty_info;
        if (penalty_info.ParseFromString(payload)) {
            log_parse_success(topic, penalty_info);
            if (for_login()) RoboGo::app::ApplySeatPenalty(state, penalty_info, received_at);
            LogEntry log_entry;
            time_t now = time(nullptr);
            tm *timeinfo = localtime(&now);
            strftime(log_entry.time, sizeof(log_entry.time), "%H:%M:%S", timeinfo);
            log_entry.type = 1;
            uint32_t penalty_type = penalty_info.penalty_type();
            uint32_t penalty_effect_sec = penalty_info.penalty_effect_sec();
            std::string penalty_name;
            switch (penalty_type) {
                case 1:
                    penalty_name = "黄牌";
                    break;
                case 2:
                    penalty_name = "双方黄牌";
                    break;
                case 3:
                    penalty_name = "红牌";
                    break;
                case 4:
                    penalty_name = "超功率";
                    break;
                case 5:
                    penalty_name = "超热量";
                    break;
                case 6:
                    penalty_name = "超射速";
                    break;
                default:
                    penalty_name = "未知判罚类型(" + std::to_string(penalty_type) + ")";
                    break;
            }
            log_entry.text = penalty_name + ", 受罚效果时长" + std::to_string(penalty_effect_sec) + "秒";
            AppendSystemLog(state, log_entry.type, log_entry.text);
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotPathPlanInfo") {
        RobotPathPlanInfo robot_path_plan_info;
        if (robot_path_plan_info.ParseFromString(payload)) {
            log_parse_success(topic, robot_path_plan_info);
            state.robot_path_plan_info = robot_path_plan_info;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "MapClickInfo") {
        MapClickInfo map_click_info;
        if (map_click_info.ParseFromString(payload)) {
            log_parse_success(topic, map_click_info);
            state.map_click_info = map_click_info;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RadarInfoToClient") {
        RadarInfoToClient radar_info_to_client;
        if (!for_login()) {
            RoboGo::app::ApplyOfficialPositions(state, {}, received_at);
        } else if (radar_info_to_client.ParseFromString(payload)) {
            log_parse_success(topic, radar_info_to_client);
            RoboGo::app::ApplyOfficialPositions(state, std::move(radar_info_to_client), received_at);
        } else {
            RoboGo::app::ApplyOfficialPositions(state, {}, received_at);
            log_parse_failure(topic);
        }
    } else if (topic == "CustomByteBlock") {
        CustomByteBlock custom_byte_block;
        if (custom_byte_block.ParseFromString(payload)) {
            log_parse_success(topic, custom_byte_block);
            const std::string &data = custom_byte_block.data();
            if (!data.empty() && custom_byte_block_packet_handler) {
                custom_byte_block_packet_handler(std::span<const uint8_t>(
                        reinterpret_cast<const uint8_t *>(data.data()),
                        data.size()));
            }
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "TechCoreMotionStateSync") {
        TechCoreMotionStateSync tech_core_motion_state_sync;
        if (tech_core_motion_state_sync.ParseFromString(payload)) {
            log_parse_success(topic, tech_core_motion_state_sync);
            state.tech_core_motion_state_sync = tech_core_motion_state_sync;
            state.cup_core_received_at = received_at;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RobotPerformanceSelectionSync") {
        RobotPerformanceSelectionSync robot_performance_selection_sync;
        if (robot_performance_selection_sync.ParseFromString(payload)) {
            log_parse_success(topic, robot_performance_selection_sync);
            state.robot_performance_selection_sync = robot_performance_selection_sync;
            state.last_received_robot_performance_selection_sync = received_at;
            if (state.competition == RoboGo::app::Competition::Uc2027 &&
                robot_performance_selection_sync.has_chassis()) {
                state.chassis_return = ReturnedPreference{robot_performance_selection_sync.chassis(), received_at};
            }
            if (state.competition == RoboGo::app::Competition::Ul2027) {
                const auto &sync = robot_performance_selection_sync;
                if (sync.has_shooter()) state.shooter_return = ReturnedPreference{sync.shooter(), received_at};
                if (sync.has_chassis()) state.chassis_return = ReturnedPreference{sync.chassis(), received_at};
                if (sync.has_sentry_control()) state.sentry_return = ReturnedPreference{sync.sentry_control(), received_at};
            }
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "DeployModeStatusSync") {
        DeployModeStatusSync deploy_mode_status_sync;
        if (deploy_mode_status_sync.ParseFromString(payload)) {
            log_parse_success(topic, deploy_mode_status_sync);
            state.deploy_mode_status_sync = deploy_mode_status_sync;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "RuneStatusSync") {
        RuneStatusSync rune_status_sync;
        if (rune_status_sync.ParseFromString(payload)) {
            log_parse_success(topic, rune_status_sync);
            state.rune_status_sync = rune_status_sync;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "SentryStatusSync") {
        SentryStatusSync sentry_status_sync;
        if (sentry_status_sync.ParseFromString(payload)) {
            log_parse_success(topic, sentry_status_sync);
            state.sentry_status_sync = sentry_status_sync;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "DartSelectTargetStatusSync") {
        DartSelectTargetStatusSync dart_select_target_status_sync;
        if (dart_select_target_status_sync.ParseFromString(payload)) {
            log_parse_success(topic, dart_select_target_status_sync);
            state.dart_select_target_status_sync = dart_select_target_status_sync;
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "SentryCtrlResult") {
        SentryCtrlResult sentry_ctrl_result;
        if (sentry_ctrl_result.ParseFromString(payload)) {
            log_parse_success(topic, sentry_ctrl_result);
            // TODO 需要添加相关UI
        } else {
            log_parse_failure(topic);
        }
    } else if (topic == "AirSupportStatusSync") {
        AirSupportStatusSync air_support_status_sync;
        if (air_support_status_sync.ParseFromString(payload)) {
            log_parse_success(topic, air_support_status_sync);
            auto previous = state.air_support_status_sync;
            state.air_support_status_sync = air_support_status_sync;

            if (!previous.has_value()) {
                if (air_support_status_sync.airsupport_status() == 1) {
                    AppendSystemLog(state, 0, "空中支援已开始");
                }
            } else if (previous->airsupport_status() != air_support_status_sync.airsupport_status()) {
                if (air_support_status_sync.airsupport_status() == 1) {
                    AppendSystemLog(state, 0, "空中支援已开始");
                } else {
                    AppendSystemLog(state, 0, "空中支援已结束");
                }
            }

            if (!previous.has_value() || previous->is_being_targeted() != air_support_status_sync.is_being_targeted()) {
                if (air_support_status_sync.is_being_targeted() != 0) {
                    AppendSystemLog(state, 1, "空中机器人正在被激光照射");
                } else if (previous.has_value()) {
                    AppendSystemLog(state, 0, "空中机器人已脱离激光照射");
                }
            }

            if (!previous.has_value() || previous->shooter_status() != air_support_status_sync.shooter_status()) {
                if (air_support_status_sync.shooter_status() == 0) {
                    AppendSystemLog(state, 1, "空中机器人发射机构被锁定，无法解除");
                } else if (air_support_status_sync.shooter_status() == 2) {
                    AppendSystemLog(state, 1, "空中机器人发射机构被锁定，可花费金币解除");
                } else if (previous.has_value()) {
                    AppendSystemLog(state, 0, "空中机器人发射机构恢复正常");
                }
            }
        } else {
            log_parse_failure(topic);
        }
    } else {
        SPDLOG_WARN("收到未处理MQTT话题 topic={} bytes={}", topic, payload.size());
    }
}

std::string GetRobotName(const std::string &robot_id) {
    if (robot_id.empty()) {
        SPDLOG_WARN("收到空机器人ID");
        return "未知机器人";
    }

    int id = 0;
    try {
        id = std::stoi(robot_id);
    } catch (const std::exception &error) {
        SPDLOG_WARN("机器人ID解析失败 robot_id={} message={}", robot_id, error.what());
        return "未知机器人";
    }
    bool is_red = id < 100;
    int num = is_red ? id : id - 100;

    std::string prefix = is_red ? "红方" : "蓝方";
    std::string suffix;

    switch (num) {
        case 1:
            suffix = "英雄";
            break;
        case 2:
            suffix = "工程";
            break;
        case 3:
            suffix = "步兵3";
            break;
        case 4:
            suffix = "步兵4";
            break;
        case 5:
            suffix = "步兵5";
            break;
        case 6:
            suffix = "无人机";
            break;
        case 7:
            suffix = "哨兵";
            break;
        case 8:
            suffix = "飞镖";
            break;
        case 9:
            suffix = "雷达";
            break;
        case 11:
            suffix = "前哨站";
            break;
        case 12:
            suffix = "基地";
            break;
        default:
            suffix = std::to_string(num) + "号";
            break;
    }

    return prefix + suffix;
}

const char *GetAirSupportStatusName(uint32_t airsupport_status) {
    switch (airsupport_status) {
        case 0:
            return "未进行空中支援";
        case 1:
            return "正在空中支援";
        default:
            return "未知空中支援状态";
    }
}

const char *GetAirSupportShooterStatusName(uint32_t shooter_status) {
    switch (shooter_status) {
        case 0:
            return "已锁定(不可解除)";
        case 1:
            return "正常";
        case 2:
            return "已锁定(可解除)";
        default:
            return "未知";
    }
}
