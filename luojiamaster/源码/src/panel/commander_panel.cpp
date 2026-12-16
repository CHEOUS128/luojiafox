#include "panel/display_seats.h"
#include "commander_panel.h"
#include "header_panel.h"
#include "app/cup_zones.h"
#include "panel/replay_video_cards.h"
#include "panel/brand_mark.h"
#include "panel/ping_ui.h"
#include "panel/match_check.h"
#include "panel/hud_text.h"
#include "app/match_values.h"

namespace {

using RoboGo::arena::Mode;
constexpr std::array<const char *, 3> kSeats{"重装 1 号", "步兵 3 号", "步兵 4 号"};
constexpr ImGuiWindowFlags kNoScroll = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
constexpr ImVec4 kFocusText{.36f,.94f,.80f,1.f};

int SelectedSlot(const CommanderDeskState& desk) {
    constexpr int roles[]{1,3,4};
    for (int slot=0;slot<3;++slot)
        if (desk.focus.Is(100*desk.team+roles[slot])) return slot;
    return -1;
}

bool Tab(const char* label, bool current) {
    if (current) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.075f,.32f,.31f,1.f));
    const bool pressed=ImGui::Button(label);
    if (current) {
        ImGui::PopStyleColor();
        auto a=ImGui::GetItemRectMin(), b=ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddLine({a.x+3.f,b.y-1.f},{b.x-3.f,b.y-1.f},
                                           luojiamaster::replay_cards::focus_color,2.f);
    }
    return pressed;
}

const char *MapName(Mode mode) {
    switch (mode) {
        case Mode::Light: return "精简三维";
        case Mode::Detailed: return "精细三维";
        case Mode::Flat: return "二维俯视";
        default: return "等待场馆";
    }
}

void DrawVideo(CommanderDeskState &desk, const TeammateViewState &feeds, int slot, ImVec2 size,
               CommanderDeskActions &actions, int &clicked, bool interactive) {
    ImGui::PushID(slot);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const ImRect rect(a, ImVec2(a.x + size.x, a.y + size.y));
    auto *draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(rect.Min, rect.Max, IM_COL32(20, 28, 33, 255), 4.f);
    const float pad = std::min(8.f, std::min(size.x, size.y) * .06f);
    ImRect content = rect;
    content.Expand(-pad);
    if (desk.focused < 0 && slot == 0) {
        const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
        desk.thumbnail_pixels = {content.GetWidth() * scale.x,
            (content.GetHeight() - (desk.video_only ? 0.f : ImGui::GetTextLineHeightWithSpacing())) * scale.y};
    }
    TeammatePeerView waiting{};
    waiting.label = kSeats[slot];
    const auto &feed = slot < feeds.count ? feeds.peers[slot] : waiting;
    if (DrawTeammateTile(draw, feed, content, desk.zoom[slot], true))
        actions.drawn_mask |= 1u << slot;
    if (slot==SelectedSlot(desk)) luojiamaster::replay_cards::FocusBorder(draw,rect);
    if (ImGui::InvisibleButton("画面", size) && interactive) clicked = slot;
    if (interactive && ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        desk.zoom[slot] = std::clamp(desk.zoom[slot] + ImGui::GetIO().MouseWheel * .25f, 1.f, 4.f);
    }
    ImGui::PopID();
}

void DrawFloatingCards(CommanderDeskState &desk, const TeammateViewState &feeds,
                       const RoboGo::arena::ReplayCanvas &canvas, CommanderDeskActions &actions,
                       int &clicked, int previous_hit, bool interactive) {
    using namespace luojiamaster::replay_cards;
    std::array<RecordingSlot,3> slots{};
    for (int i=0; i<3; ++i)
        slots[i] = {kSeats[i], i < feeds.count ? &feeds.peers[i] : nullptr, i};
    DrawRecordingCards(desk.cards,desk.focused,desk.zoom,slots.data(),3,canvas,desk.show_markers,
                       interactive,previous_hit,clicked,actions.drawn_mask,&desk.thumbnail_pixels,SelectedSlot(desk));
}

void SignalMenu(CommanderDeskState &desk, const TeammateViewState &feeds,
                RoboGo::app::CommanderMarkerReplay::Time frame_time, CommanderDeskActions &actions,
                const State* state, luojiamaster::DisplaySeats* displays) {
    if (ImGui::Button(desk.local_trial ? "测试信号" : "赛前检查")) ImGui::OpenPopup("##signals");
    if (!ImGui::BeginPopup("##signals")) return;
    if (desk.local_trial) {
        if (ImGui::MenuItem(desk.test_match_signal_paused ? "恢复赛况接收" : "断开赛况接收"))
            actions.toggle_match_signal = true;
        for (int slot = 0; slot < static_cast<int>(kSeats.size()); ++slot) {
            const bool paused = slot < feeds.count && feeds.peers[slot].paused;
            const std::string label = std::string(paused ? "恢复 " : "断开 ") + kSeats[slot];
            if (ImGui::MenuItem(label.c_str(), nullptr, false, slot < feeds.count)) actions.toggle_feed = slot;
        }
        ImGui::Separator();
        for (const int id : {103,104}) {
            const auto title=std::string(desk.replay.PositionPaused(id) ? "恢复蓝 " : "暂停蓝 ")+std::to_string(id%100)+" 位置";
            if (ImGui::MenuItem(title.c_str())) desk.replay.TogglePosition(id,frame_time);
        }
    }
    ImGui::MenuItem("显示车辆棋子", nullptr, &desk.show_markers);
    ImGui::MenuItem("队友纯视频", nullptr, &desk.video_only);
    ImGui::MenuItem("分数变化留痕", nullptr, &hud::score_trail);
    if (state) {
        ImGui::Separator();
        luojiamaster::MatchCheck(*state, desk.local_trial, true, displays);
    }
    ImGui::EndPopup();
}

} // namespace

CommanderDeskActions ShowCommanderDesk(CommanderDeskState &desk, const TeammateViewState &feeds,
                                       const GameStatus *game,
                                       ImTextureID field_plan, RoboGo::app::CommanderMarkerReplay::Time frame_time,
                                       double benchmark_seconds, luojiamaster::DisplaySeats *displays, const State* score,
                                       luojiamaster::PingUi* pings) {
    bool desk_screen = displays && displays->platform.GetAuxDisplayStatus().open;
    CommanderDeskActions actions;
    const auto *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    const float base = ImGui::GetFontSize();
    const float wanted = std::clamp(2.f * std::floor(std::min(viewport->Size.x / 95.f, viewport->Size.y / 52.f) / 2.f),
                                    base, std::max(32.f, base));
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * wanted / base);
    const float pad = ImGui::GetFontSize() * .65f;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {pad, pad});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {pad * .7f, pad * .65f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {pad*.72f,pad*.36f});
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.10f,.19f,.235f,1.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.13f,.33f,.35f,1.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(.09f,.39f,.36f,1.f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.045f,.071f,.082f,1.f));
    const bool visible = ImGui::Begin("指挥席###commander", nullptr, ImGuiWindowFlags_NoDecoration |
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | kNoScroll);
    if (visible) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kFocusText,"指挥席");
        ImGui::SameLine();
        ImGui::TextColored(!desk.local_trial && luojiamaster::links.gate != luojiamaster::Gate::Ready ?
            ImVec4(1,.77f,.43f,1) : ImVec4(.74f,.81f,.84f,1), "%s · %s",
            desk.local_trial ? "本地测试" : desk.source_status.c_str(), desk.team == 0 ? "红方" : "蓝方");
        ImGui::SameLine();
        ImGui::BeginDisabled(benchmark_seconds >= 0.);
        const bool preset = displays ? !(desk_screen ? displays->layout.panorama : displays->layout.split)
                                     : desk.floating_cards;
        bool use_floating = preset;
        if (Tab("随车小窗", preset)) use_floating = true;
        ImGui::SameLine();
        if (Tab(desk_screen ? "全景地图" : "左右分栏", !preset)) use_floating = false;
        if (displays) {
            if (use_floating != preset) {
                (desk_screen ? displays->layout.panorama : displays->layout.split) = !use_floating;
                displays->Save();
            }
            ImGui::SameLine();
            displays->Controls();
            desk_screen=displays->platform.GetAuxDisplayStatus().open;
            use_floating=!(desk_screen ? displays->layout.panorama : displays->layout.split);
        }
        if (use_floating != desk.floating_cards) {
            desk.floating_cards = use_floating;
            desk.cards = {};
            desk.focused = -1;
            desk.zoom.fill(1.f);
            desk.thumbnail_pixels = {};
        }
        ImGui::SameLine();
        SignalMenu(desk, feeds, frame_time, actions, score, displays);
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("返回赛事")) actions.return_to_events = true;
        const auto headerEnd = ImGui::GetItemRectMax();
        luojiamaster::brand::DrawHudMarkInGap(ImGui::GetWindowDrawList(), headerEnd.x + pad,
                viewport->WorkPos.x + viewport->WorkSize.x - pad,
                (ImGui::GetItemRectMin().y + headerEnd.y) * .5f, ImGui::GetFontSize() * 1.25f);
        const State* live_score = desk.local_trial || luojiamaster::links.gate == luojiamaster::Gate::Ready ? score : nullptr;
        const auto round = game && game->has_current_round() ? std::to_string(game->current_round()) : "等待";
        const float score_width = ImGui::GetContentRegionAvail().x;
        ImGui::TextWrapped("第 %s 局   %s   剩余 %s", round.c_str(),
                           desk.match_clock_stale ? "赛况待更新" : CupPhaseText(game).c_str(),
                           CupTimeText(desk.match_clock_stale ? nullptr : game).c_str());
        if (score_width - ImGui::GetItemRectSize().x > ImGui::GetFontSize()*34.f)
            ImGui::SameLine(0.f,pad*3.f);
        ImGui::Dummy(DrawCommanderScores(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(),
            ImGui::GetContentRegionAvail().x, ImGui::GetFontSize(), game, live_score, desk.team != 0));
        ImGui::Separator();
        int clicked = -1;
        const bool interactive = benchmark_seconds < 0.;
        if (interactive && desk.focused != SelectedSlot(desk)) desk.focused=-1;
        if (pings && pings->armed && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            pings->Cancel();
        if (!desk_screen && !desk.floating_cards && desk.focused >= 0 && desk.focused < static_cast<int>(kSeats.size())) {
            ImGui::TextDisabled("单击画面回到总览 · 滚轮缩放");
            const ImVec2 area = ImGui::GetContentRegionAvail();
            DrawVideo(desk, feeds, desk.focused, {std::max(1.f,area.x), std::max(1.f,area.y)}, actions, clicked, interactive);
        } else {
            const ImVec2 area = ImGui::GetContentRegionAvail();
            const float gap = ImGui::GetStyle().ItemSpacing.x;
            const float map_width = std::max(1.f, (desk_screen || desk.floating_cards) ? area.x : (area.x - gap) * .70f);
            if (ImGui::BeginChild("场馆", {map_width,0.f}, ImGuiChildFlags_None, kNoScroll)) {
                ImGui::SetNextItemWidth(std::min(map_width * .36f, ImGui::GetFontSize() * 8.f));
                if (ImGui::BeginCombo("##map-choice", MapName(desk.requested_mode))) {
                    for (const Mode mode : {Mode::Light, Mode::Detailed, Mode::Flat})
                        if (ImGui::Selectable(MapName(mode), desk.requested_mode == mode))
                            desk.requested_mode = mode;
                    ImGui::EndCombo();
                }
                ImGui::SameLine();
                if (ImGui::Button("回到俯视")) RoboGo::arena::ResetCamera();
                static const std::vector<RoboGo::arena::ReplayMarker> no_markers;
                const auto& markers = desk.show_markers ? (desk.local_trial ? desk.replay.Visible(frame_time) : desk.official_markers) : no_markers;
                if (RoboGo::arena::HasCloseup()) {
                    ImGui::SameLine();
                    if (ImGui::Button("返回原视角")) RoboGo::arena::LeaveCloseup();
                } else if (desk.focus.selected) {
                    auto m=std::find_if(markers.begin(),markers.end(),[&](const auto& item){
                        return desk.focus.Is(100*item.team+item.number) && item.age_seconds<3;
                    });
                    ImGui::SameLine();
                    ImGui::BeginDisabled(m==markers.end() || (pings && pings->armed.has_value()));
                    if (ImGui::Button("看近景") && m!=markers.end()) RoboGo::arena::EnterCloseup(*m);
                    ImGui::EndDisabled();
                }
                if (desk.focus.selected && map_width>ImGui::GetFontSize()*34.f) {
                    ImGui::SameLine();
                    if (ImGui::Button("取消选中")) {
                        desk.focus.Clear();
                        desk.focused=-1;
                        RoboGo::arena::LeaveCloseup();
                    }
                }
                if (ImGui::GetWindowPos().x+map_width-ImGui::GetItemRectMax().x>ImGui::GetFontSize()*24.f) {
                    ImGui::SameLine(0,pad);
                    ImGui::TextDisabled(desk.requested_mode == Mode::Flat ? "左键平移 · 滚轮缩放" : "左键平移 · 右键旋转 · 滚轮缩放");
                }
                if (ImGui::GetWindowPos().x+map_width-ImGui::GetItemRectMax().x>ImGui::GetFontSize()*18.f) {
                    ImGui::SameLine(0,pad);
                    ImGui::TextDisabled("点己方棋子选人 · 再点看近景");
                }
                if (pings && interactive)
                    luojiamaster::ping_ui::Toolbar(*pings, true);
                const ImVec2 available = ImGui::GetContentRegionAvail();
                const float status_height = ImGui::GetTextLineHeightWithSpacing();
                const ImVec2 size(std::max(1.f,available.x), std::max(1.f,available.y - status_height));
                const int hit = desk.floating_cards && interactive && ImGui::IsWindowHovered()
                    ? desk.cards.Hit(ImGui::GetIO().MousePos, desk.focused) : -1;
                const bool block_mouse = desk.floating_cards && interactive && (hit >= 0 || desk.cards.pressed >= 0);
                RoboGo::arena::ReplayCanvas canvas{};
                const auto landmark = desk.local_trial ? desk.replay.Landmark(frame_time) : std::nullopt;
                RoboGo::arena::MapCue cue{};
                if (landmark) cue = {landmark->u,landmark->v,landmark->label};
                const auto zones = live_score ? RoboGo::app::ReadCupZones(*live_score,desk.team != 0,std::chrono::steady_clock::now()) : RoboGo::app::CupZones{};
                actions.actual_mode = RoboGo::arena::Draw(size, desk.requested_mode, field_plan, benchmark_seconds,
                    markers, &canvas, desk.team, block_mouse, landmark ? &cue : nullptr, &zones,
                    interactive ? pings : nullptr, interactive ? &desk.focus : nullptr);
                const int selected=SelectedSlot(desk);
                if (interactive && desk.focused!=selected) desk.focused=-1;
                if (actions.actual_mode != Mode::Unavailable) actions.map_marker_count = markers.size();
                if (desk.floating_cards) {
                    DrawFloatingCards(desk, feeds, canvas, actions, clicked, hit, interactive);
                    if (pings) pings->ExcludeCoveredPins([&](ImVec2 point) {
                        return desk.cards.Hit(point,desk.focused)>=0;
                    });
                }
                ImGui::TextDisabled("%s", !desk.show_markers ? "棋子已隐藏" : desk.local_trial ? "位置：本地样例" :
                    markers.empty() ? "位置：等待本席数据" : "位置：本席回传 · 坐标方向待联调");
                if (selected>=0 && map_width>ImGui::GetFontSize()*32.f) {
                    const auto& pin=canvas.pins[selected];
                    const auto* status=!desk.show_markers ? "棋子已隐藏" :
                        !pin.has_position ? "位置待更新" : pin.age_seconds>=3 ? "位置过期" :
                        !pin.inside ? "在画面外" : RoboGo::arena::HasCloseup() ? "近景" : "已选中";
                    ImGui::SameLine(0,pad);
                    ImGui::TextColored(kFocusText,"%s · %s",kSeats[selected],status);
                }
                if (actions.actual_mode != desk.requested_mode) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s · %s", MapName(actions.actual_mode), RoboGo::arena::Status());
                }
            }
            ImGui::EndChild();
            if (!desk_screen && !desk.floating_cards) {
                ImGui::SameLine();
                if (ImGui::BeginChild("队友视频", {0.f,0.f}, ImGuiChildFlags_None, kNoScroll)) {
                    const ImVec2 room = ImGui::GetContentRegionAvail();
                    const float h = std::max(1.f,(room.y - 2.f * ImGui::GetStyle().ItemSpacing.y) / 3.f);
                    for (int slot = 0; slot < static_cast<int>(kSeats.size()); ++slot)
                        DrawVideo(desk, feeds, slot, {std::max(1.f,room.x), h}, actions, clicked, interactive);
                }
                ImGui::EndChild();
            }
        }
        if (clicked >= 0) {
            if (clicked < feeds.count) desk.focus.Select(feeds.peers[clicked].robot_id);
            desk.focused = desk.focused == clicked ? -1 : clicked;
        }
    }
    ImGui::End();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(4);
    ImGui::PopFont();
    return actions;
}
