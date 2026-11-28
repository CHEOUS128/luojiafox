#include "panel/cup_map_panel.h"
#include "panel/ping_ui.h"
#include "panel/replay_video_cards.h"
#include "panel/cup_zone_marks.h"
#include "app/ul_drawing.h"
#include "arena/replay_badges.h"
#include "net/teammate_link.h"
#include <cstring>

namespace {
using Time = CupMapReplay::Time;
using Canvas = RoboGo::arena::ReplayCanvas;
using namespace luojiamaster::replay_cards;

// Recorded footage and arena simulations use the same local operator map pieces.
// Positions are always the recorded points; only the number plates can move.
void DrawReplayPieces(CupMapReplay& replay, const ImRect& field, bool cup_2027, Time now, Canvas* canvas,
                      ImDrawList* draw, float panel_font = 0.f) {
    if (field.GetWidth() < 2.f || field.GetHeight() < 2.f) return;
    const bool expanded = canvas != nullptr;
    const bool blue_side = replay.seat > 100;
    const auto peers = CupMapReplay::PeerSeats(replay.seat);
    draw->PushClipRect(field.Min,field.Max,true);
    using RoboGo::arena::badges::Box;
    struct Chip {
        const RoboGo::arena::ReplayMarker* marker;
        ImVec2 point;
    };
    std::array<Chip,8> chips{};
    std::array<Box,16> occupied{};
    int count = 0;
    const float font = ImGui::GetFontSize();
    const float role_size = panel_font > 0.f ? panel_font :
        (expanded ? std::max(17.f, font) : std::clamp(field.GetWidth()*.049f, 13.f, 16.f));
    const float radius = role_size * .72f;
    const float number_size = expanded ? role_size*.88f : std::max(11.f, role_size*.85f);
    const auto bounds = Box{field.Min,field.Max};
    for (const auto& marker : replay.Visible(now)) {
        const auto uv = CupMapReplay::FigureUV(marker.u,marker.v,cup_2027,blue_side);
        const ImVec2 p{field.Min.x+uv.x*field.GetWidth(),field.Min.y+uv.y*field.GetHeight()};
        if (!field.Contains(p) || count == chips.size()) continue;
        chips[count] = {&marker,p};
        occupied[count++] = {{p.x-radius-2.f,p.y-radius-2.f},{p.x+radius+2.f,p.y+radius+2.f}};
        const int seat = marker.team*100 + marker.number;
        const bool own = seat == replay.seat;
        const bool stale = marker.age_seconds >= 3;
        if (canvas) {
            for (std::size_t slot = 0; slot < peers.size(); ++slot)
                if (peers[slot] == seat) canvas->pins[slot] = {p,true,true,marker.age_seconds};
        }
        draw->AddCircleFilled(p,radius+1.f,IM_COL32(16,23,31,245));
        const auto tint = marker.team ? IM_COL32(39,109,178,255) : IM_COL32(170,60,60,255);
        draw->AddCircleFilled(p,radius,stale ? IM_COL32(128,137,144,220) : tint);
        if (own) draw->AddCircle(p,radius+2.f,IM_COL32(255,227,138,255),0,1.7f);
        char glyph[5]{};
        const auto role = !cup_2027 && marker.number == 1 ? U'英' : RoboGo::arena::pieces::RoleCharacter(marker.number);
        ImTextCharToUtf8(glyph,role);
        const auto size = ImGui::GetFont()->CalcTextSizeA(role_size,FLT_MAX,0.f,glyph);
        draw->AddText(ImGui::GetFont(),role_size,{std::round(p.x-size.x*.5f),std::round(p.y-size.y*.5f)},
                      stale ? IM_COL32(200,205,210,255) : IM_COL32_WHITE,glyph);
    }
    int reserved = count;
    for (int i=0; i<count; ++i) {
        const auto& marker = *chips[i].marker;
        const bool own = marker.team*100 + marker.number == replay.seat;
        char label[32];
        std::snprintf(label,sizeof(label),"%s%d%s",expanded ? (marker.team ? "蓝" : "红") : "",
                      marker.number,own ? " 我" : "");
        if (expanded && marker.age_seconds >= 3) {
            const auto n = std::strlen(label);
            std::snprintf(label+n,sizeof(label)-n," · %d 秒前", marker.age_seconds);
        }
        const auto text = ImGui::GetFont()->CalcTextSizeA(number_size,FLT_MAX,0.f,label);
        const float pad = expanded ? 3.f : 2.f;
        const ImVec2 size{text.x+2*pad,text.y+2.f};
        if (size.x > field.GetWidth() || size.y > field.GetHeight()) continue;
        const auto tag = RoboGo::arena::badges::Place(occupied[i],size,bounds,occupied.data(),reserved);
        occupied[reserved++] = tag;
        const auto p = chips[i].point;
        const ImVec2 end{std::clamp(p.x,tag.lo.x,tag.hi.x),std::clamp(p.y,tag.lo.y,tag.hi.y)};
        const ImVec2 begin{std::clamp(end.x,occupied[i].lo.x,occupied[i].hi.x),
                           std::clamp(end.y,occupied[i].lo.y,occupied[i].hi.y)};
        const ImU32 ink = own ? IM_COL32(255,227,138,255) : IM_COL32_WHITE;
        draw->AddLine(begin,end,ink,1.f);
        draw->AddRectFilled(tag.lo,tag.hi,IM_COL32(18,25,31,232),2.f);
        draw->AddText(ImGui::GetFont(),number_size,{tag.lo.x+pad,tag.lo.y+1.f},ink,label);
        if (canvas && canvas->label_count < static_cast<int>(canvas->labels.size()))
            canvas->labels[canvas->label_count++] = {tag.lo,tag.hi,occupied[i].lo,occupied[i].hi};
    }
    if (const auto cue = replay.Landmark(now)) {
        const auto uv = CupMapReplay::FigureUV(cue->u,cue->v,cup_2027,blue_side);
        const ImVec2 p{field.Min.x + uv.x*field.GetWidth(), field.Min.y + uv.y*field.GetHeight()};
        const float ring = expanded ? font*.72f : std::clamp(field.GetWidth()*.018f,3.f,font*.62f);
        draw->AddCircle(p,ring+3.f,IM_COL32(255,218,118,255),16,2.f);
        const char* label = cue->label;
        const auto width = ImGui::CalcTextSize(label).x;
        const float x = std::clamp(p.x+ring+5.f, field.Min.x, std::max(field.Min.x,field.Max.x-width));
        const float y = std::clamp(p.y-font, field.Min.y, std::max(field.Min.y,field.Max.y-font));
        draw->AddText({x+1,y+1},IM_COL32(15,17,24,255),label);
        draw->AddText({x,y},IM_COL32(255,235,162,255),label);
    }
    draw->PopClipRect();
}

void LocalSignalMenu(CupMapReplay& replay, const RecordingSlot (&slots)[2], Time now, MainWindowActions& actions) {
    if (ImGui::Button("测试信号")) ImGui::OpenPopup("##cup-signals");
    if (!ImGui::BeginPopup("##cup-signals")) return;
    const auto peers = CupMapReplay::PeerSeats(replay.seat);
    for (int i=0; i<2; ++i) {
        ImGui::PushID(i);
        const std::string pause = std::string(replay.PositionPaused(peers[i])?"恢复位置 · ":"暂停位置 · ") + slots[i].label;
        if (ImGui::MenuItem(pause.c_str())) replay.TogglePosition(peers[i],now);
        const bool stopped = slots[i].picture && slots[i].picture->paused;
        const std::string stop = std::string(stopped?"恢复录像 · ":"断开录像 · ") + slots[i].label;
        if (ImGui::MenuItem(stop.c_str(),nullptr,false,slots[i].source>=0)) actions.toggle_replay_feed=slots[i].source;
        ImGui::PopID();
    }
    ImGui::EndPopup();
}
} // namespace

void DrawCupReplayMini(CupMapReplay& local_replay, const ImRect& field, bool cup_2027, ImDrawList* draw,
                       float panel_font) {
    DrawReplayPieces(local_replay,field,cup_2027,CupMapReplay::Samples::Clock::now(),nullptr,
                     draw ? draw : ImGui::GetWindowDrawList(),panel_font);
}

MainWindowActions ShowCupExpandedMap(const State& state, ImTextureRef texture, ImVec2 size, bool cup_2027, bool blue,
                                     CupMapReplay* replay, const TeammateViewState* recordings,luojiamaster::PingUi* pings) {
    MainWindowActions actions{};
    const auto* vp = ImGui::GetMainViewport();
    const float base = ImGui::GetFontSize();
    const float font = std::clamp(2.f*std::floor(std::min(vp->WorkSize.x/96.f,vp->WorkSize.y/55.f)/2.f),
                                  base,std::max(36.f,base));
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * font / base);
    const float pad = ImGui::GetFontSize()*.7f;
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{pad,pad});
    ImGui::PushStyleColor(ImGuiCol_WindowBg,ImVec4(.049f,.074f,.088f,1.f));
    const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("超级对抗赛全场图###CupExpandedMap",nullptr,flags)) {
        const bool operator_view = replay && recordings;
        const auto now = CupMapReplay::Samples::Clock::now();
        const auto competition = cup_2027 ? RoboGo::app::Competition::Uc2027 : RoboGo::app::Competition::Uc2026;
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d 超级对抗赛 · %s方",cup_2027?2027:2026,blue?"蓝":"红");
        RecordingSlot slots[2]{};
        if (operator_view) {
            const auto peers = CupMapReplay::PeerSeats(replay->seat);
            for (int i=0; i<2; ++i) {
                const int source = ReplaySlotFor(*recordings,peers[i]);
                slots[i] = {RoboGo::net::TeamSeatName(competition,peers[i]),source<0?nullptr:&recordings->peers[source],source};
            }
            ImGui::SameLine(0,pad);
            if (replay->Local()) {
                ImGui::TextDisabled(state.room_replay ? "桌上联机 · 位置：本地样例" : replay->Full() ? "完整赛程 · 场馆仿真" : "本地测试 · 位置：本地样例");
                ImGui::SameLine(0,pad);
                LocalSignalMenu(*replay,slots,now,actions);
            } else ImGui::TextDisabled("正式 · 全场图位置未接入");
        }
        const char* hint = "M / Esc 收起";
        const float hint_x = ImGui::GetWindowWidth()-pad-ImGui::CalcTextSize(hint).x;
        if (ImGui::GetItemRectMax().x+pad < ImGui::GetWindowPos().x+hint_x)
            ImGui::SameLine(hint_x);
        ImGui::TextDisabled("%s",hint);
        if (pings) luojiamaster::ping_ui::Toolbar(*pings,false);
        ImGui::Separator();
        const auto lo = ImGui::GetCursorScreenPos();
        const auto area = ImGui::GetContentRegionAvail();
        Canvas canvas{};
        std::optional<ImRect> ping_field;
        canvas.lo = lo;
        canvas.hi = {lo.x+std::max(1.f,area.x),lo.y+std::max(1.f,area.y)};
        if (texture.GetTexID()!=ImTextureID_Invalid && size.x>0.f && size.y>0.f) {
            const auto [a,b] = cup_2027 ? std::pair{blue?ImVec2(1,1):ImVec2(0,0),blue?ImVec2(0,0):ImVec2(1,1)}
                                         : LegacyMapFieldUV(size);
            const float aspect = std::abs((b.x-a.x)*size.x) / std::max(1.f,std::abs((b.y-a.y)*size.y));
            const auto box = RoboGo::app::ul_drawing::Fit(canvas.lo,canvas.hi,std::max(.01f,aspect));
            ImGui::GetWindowDrawList()->AddImage(texture,box.a,box.b,a,b);
            if (operator_view && replay->Local())
                DrawReplayPieces(*replay,{box.a,box.b},cup_2027,now,&canvas,ImGui::GetWindowDrawList());
            if (cup_2027) luojiamaster::cup_sites::Map(ImGui::GetWindowDrawList(),{box.a,box.b},blue,
                RoboGo::app::ReadCupZones(state),true,ImGui::GetFontSize()*.88f,&canvas);
            if (pings) {
                ping_field.emplace(box.a,box.b);
                luojiamaster::ping_ui::DrawMap(ImGui::GetWindowDrawList(),*ping_field,true,blue,*pings,false);
            }
        } else ImGui::TextDisabled("场馆图未就绪");
        bool over_video=false;
        if (operator_view) {
            const auto& io = ImGui::GetIO();
            const int hit = ImGui::IsWindowHovered() ? replay->cards.Hit(io.MousePos,replay->focused,2) : -1;
            int clicked = -1;
            DrawRecordingCards(replay->cards,replay->focused,replay->zoom,slots,2,canvas,true,true,hit,
                               clicked,actions.map_drawn_mask);
            over_video=hit>=0 || clicked>=0 || replay->cards.Hit(io.MousePos,replay->focused,2)>=0;
            if (clicked>=0) replay->focused = replay->focused==clicked ? -1 : clicked;
        }
        if (ping_field) luojiamaster::ping_ui::PickMap(*ping_field,true,blue,*pings,over_video);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopFont();
    return actions;
}
