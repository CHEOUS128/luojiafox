#include "teammate_panel.h"
#include "app/commander_marker_replay.h"
#include "app/match_values.h"
#include "app/official_positions.h"
#include "hud_text.h"
#include "net/teammate_link.h"

void PrepareTeammateCards(TeammateViewState& view, const State& state,
                          RoboGo::app::CommanderMarkerReplay* samples, std::optional<bool> commander_blue,
                          bool video_only, std::chrono::steady_clock::time_point now) {
    using namespace RoboGo::app;
    const auto own_side = commander_blue.has_value() ? commander_blue : BlueIdentity2027(state.robot_static_status);
    const auto* markers = samples ? &samples->Visible(now) : nullptr;
    // The formal match and the M map must agree on which reports may be displayed.
    // An unconfirmed login, another seat, or a restricted feed is not a local sample.
    std::vector<RoboGo::arena::ReplayMarker> official;
    bool report_expired = false;
    if (!samples && own_side && own_side == BlueIdentity2027(state.robot_static_status) &&
        ReceiveCupPositions(state, now)) {
        official = OfficialMarkers(state, *own_side ? 1 : 0, now);
        markers = &official;
        report_expired = state.radar_info_to_client && now >= state.radar_received_at &&
            now - state.radar_received_at >= std::chrono::seconds(3);
    }
    const bool health_current = state.global_unit_status && state.units_received_at != decltype(now){} &&
        now >= state.units_received_at && now - state.units_received_at < kMatchClockTimeout;
    for (int i = 0; i < view.count && i < static_cast<int>(view.peers.size()); ++i) {
        auto& peer = view.peers[i];
        peer.seen = state.peer_images[i].seen;
        peer.video_only = video_only;
        peer.health.reset();
        peer.position = PeerPosition::Unavailable;
        // A manually specified address does not establish a player identity.
        const int id = peer.robot_id;
        if (id <= 0 || !own_side || (id >= 100) != *own_side ||
            peer.label != RoboGo::net::TeamSeatName(state.competition, id)) continue;
        if (health_current)
            peer.health = HealthForTeam2027(own_side, state.global_unit_status, *own_side, id % 100);
        if (!markers) continue;
        const auto found = std::find_if(markers->begin(), markers->end(), [id](const auto& point) {
            return point.team * 100 + point.number == id;
        });
        if (found != markers->end())
            peer.position = found->age_seconds >= 3 ? PeerPosition::Stale : PeerPosition::Current;
        else
            peer.position = (samples ? samples->PositionPaused(id) : report_expired)
                ? PeerPosition::Stale : PeerPosition::Waiting;
    }
}

namespace {

bool HasImage(const TeammatePeerView &peer) {
    return !peer.paused && peer.display_ready && peer.texture_ref.GetTexID() != ImTextureID_Invalid
           && peer.texture_size.x > 0.f && peer.texture_size.y > 0.f;
}

// Keep the entire status strip in the original title line, outside the image.
void DrawTitle(ImDrawList* draw, const TeammatePeerView& peer, const ImRect& rect,
               bool live, const char* map_hint) {
    const bool interrupted = !live && (peer.paused || peer.seen || HasImage(peer));
    const char* position = peer.position == PeerPosition::Stale ? "位置过期" :
                           peer.position == PeerPosition::Waiting ? "位置待更新" : map_hint;
    const char* status = interrupted ? "视频中断" :
                         !live ? (peer.peer_connected || peer.peer_served ? "等待图传" : "等待连接") :
                         peer.just_recovered ? "已恢复" : position ? position : "在线";
    const ImU32 ink = interrupted ? IM_COL32(255,165,132,255) : !live ? hud::muted :
                      position && !peer.just_recovered ? IM_COL32(255,205,128,255) : IM_COL32(132,224,191,255);
    const float font = ImGui::GetFontSize();
    const float gap = font * .38f;
    const float w = rect.GetWidth();
    const float accent = w > 7.f*font ? font*.92f : 0.f;
    const float x = rect.Min.x + accent;
    const auto width = [](const char* text) { return ImGui::CalcTextSize(text).x; };
    if (accent) {
        const ImVec2 p{rect.Min.x, rect.Min.y + font*.13f};
        const float d = font*.72f;
        // A broken link, waiting link and live link must also read in monochrome.
        const float stroke = std::max(1.f,font*.1f);
        if (interrupted) {
            draw->AddLine(p, {p.x+d,p.y+d}, ink, stroke);
            draw->AddLine({p.x+d,p.y}, {p.x,p.y+d}, ink, stroke);
        } else if (!live) {
            draw->AddCircle({p.x+d*.5f,p.y+d*.5f}, d*.42f, ink, 0, stroke);
        } else {
            draw->AddTriangleFilled(p, {p.x+d*.7f,p.y+d*.56f}, {p.x+d*.28f,p.y+d}, ink);
            draw->AddTriangleFilled({p.x+d,p.y}, {p.x+d*.79f,p.y+d*.73f}, {p.x+d*.53f,p.y+d*.4f}, ink);
        }
    }
    const char* label = peer.label.c_str();
    const auto hp = peer.health ? "HP " + std::to_string(*peer.health) : std::string{};
    const auto hp_color = peer.health == 0 ? IM_COL32(255,165,132,255) : hud::muted;
    // A thumbnail may only fit two fields. Keep the green link light and
    // replace the redundant "online" text with HP, never a warning.
    const bool compact_hp = !hp.empty() && live && !position && !peer.just_recovered &&
        width(label) + width(hp.c_str()) + width(status) + 2*gap > w - accent;
    if (compact_hp) status = hp.c_str();
    if (width(label) + width(status) + gap > w - accent && peer.robot_id > 0 && peer.label != "手工地址") {
        switch (peer.robot_id % 100) {
        case 1: label = "重装1"; break;
        case 3: label = "步兵3"; break;
        case 4: label = "步兵4"; break;
        }
    }
    const float text_width = width(label) + gap + width(status);
    const float scale = std::min(1.f, (w - accent) / text_width);
    const float y = rect.Min.y + (1.f - scale) * font * .5f;
    hud::Outline(draw, {x,y}, hud::white, label, font*scale);
    const float status_x = rect.Max.x - width(status)*scale;
    hud::Outline(draw, {status_x,y}, compact_hp ? hp_color : ink, status, font*scale);
    if (scale < 1.f) return;
    float next = x + width(label) + gap;
    if (position && (interrupted || !live || peer.just_recovered) && next + width(position) + gap <= status_x) {
        hud::Outline(draw, {next,y}, IM_COL32(255,205,128,255), position);
        next += width(position) + gap;
    }
    if (!compact_hp && !hp.empty() && next + width(hp.c_str()) + gap <= status_x) {
        hud::Outline(draw, {next,y}, hp_color, hp.c_str());
        next += width(hp.c_str()) + gap;
    }
    if (peer.position == PeerPosition::Current && !map_hint && next + width("位置同步") + gap <= status_x)
        hud::Outline(draw, {next,y}, hud::muted, "位置同步");
}

} // namespace

// 标题始终在视频上方。收不到画面时仍在原槽位显示岗位和原因。
bool DrawTeammateTile(ImDrawList *draw, const TeammatePeerView &peer, const ImRect &rect,
              float zoom, bool large, const char* map_hint) {
    if (rect.GetWidth() <= 0.f || rect.GetHeight() <= 0.f) return false;
    draw->PushClipRect(rect.Min, rect.Max, true);
    const bool live = HasImage(peer) && peer.live;
    const bool clean = peer.video_only && live;
    const float line = clean ? 0.f : ImGui::GetTextLineHeightWithSpacing();
    if (!clean) DrawTitle(draw, peer, rect, live, map_hint);
    const ImRect picture({rect.Min.x, std::min(rect.Max.y, rect.Min.y + line)}, rect.Max);
    const bool draw_image = picture.GetHeight() > 0.f && HasImage(peer);
    if (draw_image) {
        const float fit = std::min(picture.GetWidth() / peer.texture_size.x,
                                   picture.GetHeight() / peer.texture_size.y);
        const ImVec2 center = picture.GetCenter();
        const ImVec2 half(peer.texture_size.x * fit * .5f, peer.texture_size.y * fit * .5f);
        // 滚轮只改变取样范围；画面边框保持原来的大小和比例。
        const float extent = .5f / std::clamp(zoom, 1.f, 4.f);
        const float a = .5f - extent;
        const float b = .5f + extent;
        const ImVec2 uv0 = peer.frame_inverted ? ImVec2(b, b) : ImVec2(a, a);
        const ImVec2 uv1 = peer.frame_inverted ? ImVec2(a, a) : ImVec2(b, b);
        const ImVec2 a0{center.x - half.x, center.y - half.y}, b0{center.x + half.x, center.y + half.y};
        draw->AddImage(peer.texture_ref, a0, b0, uv0, uv1);
        if (!live && half.x > line && half.y > line) {
            // Last picture held while waiting. Two bars in the corner distinguish
            // a frozen image from a live camera that happens to be stationary.
            const ImVec2 c{b0.x-line*.78f, a0.y+line*.78f};
            draw->AddCircleFilled(c, line*.55f, IM_COL32(12,21,32,201));
            for (float dx : {-.22f,.07f})
                draw->AddRectFilled({c.x+line*dx,c.y-.26f*line}, {c.x+line*(dx+.15f),c.y+.26f*line},
                                    IM_COL32(255,198,128,255));
        }
    } else if (large) {
        const char *waiting = peer.paused || peer.seen ? "等待视频恢复" :
                              peer.peer_connected || peer.peer_served ? "等待队友画面" : "等待队友连接";
        const ImVec2 text = ImGui::CalcTextSize(waiting);
        const ImVec2 c = picture.GetCenter();
        if (text.x < picture.GetWidth() && text.y < picture.GetHeight())
            hud::Outline(draw, {c.x - text.x * .5f, c.y - text.y * .5f}, hud::muted, waiting);
    }
    if (!clean && draw_image && peer.just_recovered && peer.live)
        draw->AddRect(picture.Min, picture.Max, IM_COL32(141,220,181,218), 2.f, 1.5f);
    draw->PopClipRect();
    return draw_image;
}

float ShowTeammateSidebar(const TeammateViewState &view, ImVec2 pos, float width, float max_height) {
    const int count = std::clamp(view.count, 0, static_cast<int>(view.peers.size()));
    if (!count || width <= 0.f || max_height <= 0.f) return 0.f;
    const float pad = std::max(4.f, ImGui::GetStyle().WindowPadding.x);
    const float line = ImGui::GetTextLineHeightWithSpacing();
    const float header = line + 2.f * pad;
    const float inner_width = std::max(1.f, width - 2.f * pad);
    const float gap = std::max(3.f, line * .2f);
    const float cell = std::min(line + inner_width * 9.f / 16.f,
                                std::max(0.f, (max_height - header - (count - 1) * gap) / count));
    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect(pos, {pos.x + width, pos.y + max_height}, true);
    const ImVec2 at(pos.x + pad, pos.y + pad);
    hud::Outline(draw, at, hud::white, "队友视角");
    const char *keys = view.collapsed ? "K 展开 · L 查看" : "K 收起 · L 查看";
    const float keys_width = ImGui::CalcTextSize(keys).x;
    if (ImGui::CalcTextSize("队友视角").x + keys_width + pad < inner_width)
        hud::Outline(draw, {pos.x + width - pad - keys_width, at.y}, hud::muted, keys);
    float y = pos.y + header;
    if (!view.collapsed) {
        for (int i = 0; i < count; ++i) {
            DrawTeammateTile(draw, view.peers[i], {{at.x, y}, {at.x + inner_width, y + cell}}, 1.f, false);
            y += cell + (i + 1 < count ? gap : 0.f);
        }
    }
    draw->PopClipRect();
    return std::min(max_height, y - pos.y);
}

int ShowTeammateOverview(const TeammateViewState &view, bool menu_open, bool local_test, unsigned& drawn_mask) {
    const int count = std::clamp(view.count, 0, static_cast<int>(view.peers.size()));
    if (!count) return -1;
    const bool focused = view.focused >= 0 && view.focused < count;
    const int columns = focused ? 1 : count;
    const auto *vp = ImGui::GetMainViewport();
    const ImVec2 end(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);
    auto *draw = ImGui::GetBackgroundDrawList();
    draw->AddRectFilled(vp->Pos, end, IM_COL32(14, 18, 22, 255));

    const float current_font = ImGui::GetFontSize();
    const float target_font = std::clamp(2.f * std::floor(std::min(vp->Size.x / 88.f, vp->Size.y / 48.f) / 2.f),
                                         current_font, std::max(current_font, 38.f));
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * target_font / current_font);
    const float line = ImGui::GetTextLineHeightWithSpacing();
    const float pad = std::max(6.f, line * .6f);
    const ImVec2 top(vp->Pos.x + pad, vp->Pos.y + pad);
    const char *title = local_test ? "队友视角 · 本地测试" : "队友视角";
    const char *hint = columns == 2 ? "单击画面放大 · L 回本车"
                       : count == 2 ? "单击回到双画面 · 滚轮缩放 · L 回本车" : "滚轮缩放 · L 回本车";
    hud::Outline(draw, top, hud::white, title);
    const float hint_x = end.x - pad - ImGui::CalcTextSize(hint).x;
    if (hint_x > top.x + ImGui::CalcTextSize(title).x + pad)
        hud::Outline(draw, {hint_x, top.y}, hud::muted, hint);

    // 画面画在背景层，菜单可以盖在上面。点击只在总览独立窗口接收。
    const bool allow_click = count == 2 && !menu_open;
    if (allow_click) {
        ImGui::SetNextWindowPos(vp->Pos);
        ImGui::SetNextWindowSize(vp->Size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("##TeammateOverviewInput", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
                     | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav
                     | ImGuiWindowFlags_NoBringToFrontOnFocus);
    }
    int clicked = -1;
    const float cell_width = std::max(1.f, (vp->Size.x - (columns + 1) * pad) / columns);
    for (int column = 0; column < columns; ++column) {
        const int index = focused ? view.focused : column;
        const float x = top.x + column * (cell_width + pad);
        const ImRect rect({x, top.y + line + pad}, {x + cell_width, end.y - pad});
        if (DrawTeammateTile(draw, view.peers[index], rect, columns == 1 ? view.zoom : 1.f, true))
            drawn_mask |= 1u << index;
        if (allow_click && rect.GetHeight() > 0.f) {
            ImGui::SetCursorScreenPos(rect.Min);
            ImGui::PushID(index);
            if (ImGui::InvisibleButton("peer", rect.GetSize())) clicked = index;
            if (ImGui::IsItemHovered()) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                if (!view.peers[index].video_only) {
                    const float wing = std::min({line, rect.GetWidth()*.1f, rect.GetHeight()*.1f});
                    const float stroke = std::max(1.f,wing*.09f);
                    for (float side : {-1.f, 1.f}) {
                        const float x0 = side < 0.f ? rect.Min.x - pad*.38f : rect.Max.x + pad*.38f;
                        const float y0 = rect.Min.y - pad*.28f;
                        const ImVec2 fold[] = {{x0, y0+wing}, {x0, y0}, {x0-side*wing, y0+wing*.15f}};
                        draw->AddPolyline(fold, 3, IM_COL32(255,171,85,244), stroke);
                    }
                }
            }
            ImGui::PopID();
        }
    }
    if (allow_click) {
        ImGui::End();
        ImGui::PopStyleVar();
    }
    ImGui::PopFont();
    return clicked;
}
