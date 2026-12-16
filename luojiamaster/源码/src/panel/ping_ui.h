#pragma once
#include "app/field_ping.h"
#include "arena/replay_projection.h"
#include "panel/hud_text.h"
#include <functional>
#include <utility>

namespace luojiamaster {
// One UI snapshot for both displays. A transport receipt is never a player's reply.
struct PingUi {
    int seat{};
    bool connected{};
    bool duplicate{}, transport_error{}, awaiting_identity{}, local_trial{};
    std::vector<int> online;
    std::vector<field_ping::Ping> active;
    std::optional<field_ping::Kind> armed;
    std::function<bool(field_ping::Kind,float,float,float)> place;
    std::function<bool(int,std::uint32_t)> confirm;
    std::function<bool(std::uint32_t)> withdraw;
    bool pressed_field{}, toolbar_shown{};

    using Key = std::pair<int, std::uint32_t>;
    mutable std::vector<Key> drawn, aux_drawn;
    mutable std::vector<std::pair<Key,ImVec2>> pins;

    void BeginFrame() { drawn.clear(); aux_drawn.clear(); pins.clear(); toolbar_shown=false; }
    void RecordDraw(const field_ping::Ping& p, bool aux=false) const {
        if (p.sender==seat || p.sample || p.DisplayedBy(seat)) return;
        auto& out=aux ? aux_drawn : drawn;
        const Key key{p.sender,p.id};
        if (std::find(out.begin(),out.end(),key)==out.end()) out.push_back(key);
    }
    void RecordPin(const field_ping::Ping& p,ImVec2 pos) const {
        if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return;
        const auto count=drawn.size();
        RecordDraw(p);
        if (count!=drawn.size()) pins.emplace_back(drawn.back(),pos);
    }
    // Floating video cards are laid out after the field. Don't acknowledge
    // a marker hidden behind one. A later visible notice can still count.
    template<class Hit> void ExcludeCoveredPins(Hit covered) const {
        for (const auto& [key,point] : pins)
            if (covered(point)) std::erase(drawn,key);
    }
    bool Available() const {
        return connected && !duplicate && !transport_error && !awaiting_identity;
    }
    void Cancel() { armed.reset(); pressed_field=false; }
    bool Place(float u,float v,float height=0.f) {
        if (!armed || !Available() || !place || !field_ping::Valid(*armed,u,v,height)) return false;
        if (!place(*armed,u,v,height)) return false;
        Cancel();
        return true;
    }
};

namespace ping_ui {
using field_ping::Kind;
using field_ping::Ping;
inline const char* Name(Kind kind) {
    switch(kind) {
        case Kind::Gather: return "集合";
        case Kind::Attack: return "进攻";
        case Kind::Retreat: return "撤退";
        default: return "标点";
    }
}
inline ImU32 Color(Kind kind) {
    switch(kind) {
        case Kind::Gather: return IM_COL32(115,231,205,255);
        case Kind::Attack: return IM_COL32(255,156,99,255);
        case Kind::Retreat: return IM_COL32(149,192,255,255);
        default: return IM_COL32(255,217,113,255);
    }
}
inline std::string SeatName(int seat) {
    const std::string team = seat >= 100 ? "蓝" : "红";
    const int role=seat%100;
    return team + (role==9 ? "方指挥手" : std::to_string(role));
}

inline const Ping* Latest(const PingUi& ui) {
    if (ui.active.empty()) return nullptr;
    return &*std::max_element(ui.active.begin(),ui.active.end(),
        [](const Ping& a,const Ping& b){return a.created<b.created;});
}

inline const char* BlockReason(const PingUi& ui) {
    if (ui.duplicate) return "这个岗位已有人登录，请换一个岗位";
    if (ui.awaiting_identity) return "等待官方确认身份";
    if (ui.transport_error) return "队内连接不可用";
    return "等待同队连接";
}
inline std::string Connection(const PingUi& ui) {
    if (!ui.Available()) return BlockReason(ui);
    if (ui.online.empty()) return ui.local_trial ? "仅本机" : "队友未连接";
    std::string line=ui.local_trial ? "同机在线" : "队内在线";
    for (int seat : ui.online) line+="  "+SeatName(seat);
    return line;
}

inline std::string Receipts(const Ping& p) {
    std::string line;
    for (const int seat : field_ping::Seats) {
        if (p.SeenBy(seat)) line+="  "+SeatName(seat)+"已收到";
        else if (p.DisplayedBy(seat)) line+="  "+SeatName(seat)+"已显示";
    }
    if (!line.empty()) return line.substr(2);
    return p.sent ? "已发出" : "仅本机";
}

inline std::string Summary(const PingUi& ui,const Ping& p) {
    const char* area=p.u<.35f ? "红方半场" : p.u>.65f ? "蓝方半场" : "中场";
    std::string line=SeatName(p.sender)+" · "+area+" · "+Name(p.kind);
    if (p.sample) line+="（样例）";
    if (p.sender==ui.seat) line+="  "+Receipts(p);
    else if (p.SeenBy(ui.seat)) line+="  已收到";
    return line;
}

inline void PingList(PingUi& ui) {
    if (!ImGui::BeginPopup("标点列表")) return;
    if (ui.active.empty() || !ui.Available()) ImGui::CloseCurrentPopup();
    ImGui::TextUnformatted(Connection(ui).c_str());
    ImGui::Separator();
    for (const auto& ping : ui.active) {
        // Include the ID so a replacement between press and release can't
        // inherit a click meant for the previous marker.
        ImGui::PushID(ping.sender);
        ImGui::PushID(static_cast<int>(ping.id));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Color(ping.kind)),"%s",
                           Summary(ui,ping).c_str());
        if (ImGui::IsItemVisible() && !ImGui::IsWindowAppearing()) ui.RecordDraw(ping);
        if (ping.sender==ui.seat) {
            ImGui::SameLine();
            if (ImGui::Button("撤回") && ui.withdraw) ui.withdraw(ping.id);
        } else if (!ping.SeenBy(ui.seat)) {
            ImGui::SameLine();
            if (ImGui::Button("收到") && ui.confirm) ui.confirm(ping.sender,ping.id);
        }
        ImGui::PopID();
        ImGui::PopID();
    }
    ImGui::Separator();
    ImGui::TextDisabled("已显示 = 画面已更新    已收到 = 队友点了收到");
    ImGui::EndPopup();
}

inline void Toolbar(PingUi& ui,bool commander) {
    ui.toolbar_shown=true;
    ImGui::PushID("field-ping");
    const float right=ImGui::GetCursorScreenPos().x+ImGui::GetContentRegionAvail().x;
    const float gap=ImGui::GetStyle().ItemSpacing.x;
    const auto space=[&] { return right-ImGui::GetItemRectMax().x-gap; };
    const auto fits=[&](const char* label) {
        return space()>=ImGui::CalcTextSize(label).x+ImGui::GetStyle().FramePadding.x*2.f;
    };
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(commander ? "地图指令" : "队内标点");
    if (!ui.Available()) {
        ImGui::SameLine(); ImGui::TextDisabled("%s",BlockReason(ui));
        ui.Cancel();
        PingList(ui);
        ImGui::PopID();
        return;
    }
    for (Kind kind : {Kind::Mark,Kind::Gather,Kind::Attack,Kind::Retreat}) {
        if (commander == (kind == Kind::Mark)) continue;
        ImGui::SameLine();
        const bool selected = ui.armed == kind;
        if (selected) ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(.14f,.43f,.42f,1.f));
        if (ImGui::Button(Name(kind))) { ui.Cancel(); if (!selected) ui.armed=kind; }
        if (selected) ImGui::PopStyleColor();
    }
    const Ping *mine=nullptr, *incoming=nullptr;
    for (const auto& p : ui.active) {
        if (p.sender==ui.seat) mine=&p;
        else if (!p.SeenBy(ui.seat) && (!incoming || incoming->created<p.created)) incoming=&p;
    }
    if (!ui.active.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("当前标点")) ImGui::OpenPopup("标点列表");
    }
    if (ui.armed) {
        if (fits("取消")) {
            ImGui::SameLine(); if (ImGui::Button("取消")) ui.Cancel();
        }
        if (fits("点击场地落标")) { ImGui::SameLine(); ImGui::TextDisabled("点击场地落标"); }
    } else {
        if (mine && fits("撤回")) {
            ImGui::SameLine();
            ImGui::PushID(static_cast<int>(mine->id));
            if (ImGui::Button("撤回") && ui.withdraw) ui.withdraw(mine->id);
            ImGui::PopID();
        }
        if (incoming) {
            const auto reply=std::string("收到 · ")+SeatName(incoming->sender)+" "+Name(incoming->kind)
                           +(incoming->sample ? "（样例）" : "");
            if (fits(reply.c_str())) {
                ImGui::SameLine();
                ImGui::PushID(incoming->sender);
                ImGui::PushID(static_cast<int>(incoming->id));
                ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(.10f,.40f,.38f,1.f));
                if (ImGui::Button(reply.c_str()) && ui.confirm) ui.confirm(incoming->sender,incoming->id);
                ImGui::PopStyleColor();
                ImGui::PopID();
                ImGui::PopID();
            }
        } else if (const auto* recent=Latest(ui); recent && recent->sender!=ui.seat) {
            const auto sent=std::string("已回复 ")+SeatName(recent->sender)+(recent->sample ? "（样例）" : "");
            if (fits(sent.c_str())) { ImGui::SameLine(); ImGui::TextDisabled("%s",sent.c_str()); }
        }
        if (mine) {
            const auto status=Receipts(*mine);
            if (fits(status.c_str())) {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(.57f,.90f,.82f,1.f),"%s",status.c_str());
                ImGui::SetItemTooltip("已显示表示对方屏幕出现了标点，已收到表示队友点了收到。");
            }
        }
    }
    auto link=Connection(ui);
    if (mine && link=="仅本机" && !mine->sent) link.clear();
    if (!link.empty() && fits(link.c_str())) {
        ImGui::SameLine(right-ImGui::GetWindowPos().x-ImGui::CalcTextSize(link.c_str()).x);
        ImGui::TextColored(ui.online.empty() ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled) :
                           ImVec4(.57f,.90f,.82f,1.f),"%s",link.c_str());
    }
    PingList(ui);
    ImGui::PopID();
}

// Keep the position exact. If several players mark one spot, move only
// the nameplates, trying the other side and then nearby rows.
struct PinLabels {
    std::array<ImRect,field_ping::Seats.size()> boxes{};
    std::size_t count{};
    ImRect Place(ImVec2 pos,ImVec2 size,float gap,const ImRect& area) {
        ImRect candidate;
        for (int row=0;row<=static_cast<int>(count)*2;++row) {
            const int offset=(row%2 ? 1 : -1)*((row+1)/2);
            const float y=std::clamp(pos.y-size.y*.5f+offset*(size.y+4.f),area.Min.y,
                                     std::max(area.Min.y,area.Max.y-size.y));
            for (float x : {pos.x+gap,pos.x-gap-size.x}) {
                x=std::clamp(x,area.Min.x,std::max(area.Min.x,area.Max.x-size.x));
                candidate={x,y,x+size.x,y+size.y};
                ImRect padded=candidate;
                padded.Expand(2.f);
                if (padded.Contains(pos)) continue;
                if (std::none_of(boxes.begin(),boxes.begin()+count,
                                 [&](const ImRect& placed){ return padded.Overlaps(placed); }))
                    return boxes[count++]=candidate;
            }
        }
        return boxes[count++]=candidate;
    }
};

inline void DrawPin(ImDrawList* draw,ImVec2 pos,const Ping& p,PinLabels* labels) {
    const float font=ImGui::GetFontSize();
    const float r=labels ? std::clamp(font*.42f,6.f,14.f) : std::clamp(font*.26f,4.f,7.f);
    const auto color=Color(p.kind);
    const float t=std::chrono::duration<float>(field_ping::Clock::now()-p.created).count();
    if (t>=0.f && t<.9f) {
        const float f=t/.9f;
        draw->AddCircle(pos,r*(1.25f+2.3f*f),(color&0x00ffffffu)|(ImU32(200*(1.f-f))<<24),32,2.f);
    }
    draw->AddCircleFilled(pos,r+2,IM_COL32(18,28,34,240),20);
    if (p.kind==Kind::Gather) {
        draw->AddCircle(pos,r,color,20,2.f);
        draw->AddCircleFilled(pos,2.f,color,10);
    } else if (p.kind==Kind::Attack || p.kind==Kind::Retreat) {
        const float dy=p.kind==Kind::Attack ? r : -r;
        draw->AddTriangleFilled({pos.x,pos.y-dy},{pos.x-r,pos.y+dy*.7f},{pos.x+r,pos.y+dy*.7f},color);
    } else draw->AddQuadFilled({pos.x,pos.y-r},{pos.x+r,pos.y},{pos.x,pos.y+r},{pos.x-r,pos.y},color);
    if (labels && labels->count<labels->boxes.size()) {
        const auto label=SeatName(p.sender)+" · "+Name(p.kind)+(p.sample ? "（样例）" : "");
        const auto box=labels->Place(pos,ImGui::CalcTextSize(label.c_str()),r+5.f,
                                     {draw->GetClipRectMin(),draw->GetClipRectMax()});
        if (std::abs(box.GetCenter().y-pos.y)>font*.6f)
            draw->AddLine(pos,{std::clamp(pos.x,box.Min.x,box.Max.x),box.GetCenter().y},color,1.f);
        hud::Outline(draw,box.Min,color,label.c_str());
    }
}

inline void MiniButton(PingUi& ui) {
    ImGui::SameLine();
    ImGui::BeginDisabled(!ui.Available());
    if (ImGui::SmallButton(ui.armed ? "取消" : "标点")) {
        if (ui.armed) ui.Cancel();
        else ui.armed=Kind::Mark;
    }
    ImGui::EndDisabled();
    if (!ui.Available() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s",BlockReason(ui));
}

// The league floor uses the whole atlas. Cup samples live within the calibrated frame.
inline ImVec2 ToFigure(float u,float v,bool cup,bool blue) {
    if (cup) {
        const auto point=RoboGo::arena::RuleFigurePoint(u,v);
        u=point.x/903.f; v=point.y/499.f;
    }
    return blue ? ImVec2{1.f-u,1.f-v} : ImVec2{u,v};
}
inline ImVec2 FromFigure(float u,float v,bool cup,bool blue) {
    if (blue) {u=1.f-u;v=1.f-v;}
    if (cup) {
        using Cam=RoboGo::arena::NavCamera;
        v=(499.f*v-Cam::figure_y0)/Cam::figure_v_y;
        u=(903.f*u-Cam::figure_x0-Cam::figure_v_x*v)/Cam::figure_u_x;
    }
    return {u,v};
}
inline ImVec2 PinPosition(const ImRect& field,bool cup,bool blue,const Ping& ping) {
    const auto uv=ToFigure(ping.u,ping.v,cup,blue);
    return {field.Min.x+uv.x*field.GetWidth(),field.Min.y+uv.y*field.GetHeight()};
}
inline PinLabels DrawMap(ImDrawList* draw,const ImRect& field,bool cup,bool blue,const PingUi& ui,bool compact,bool aux=false) {
    PinLabels labels;
    draw->PushClipRect(field.Min,field.Max,true);
    const ImRect visible{draw->GetClipRectMin(),draw->GetClipRectMax()};
    for (const Ping& ping : ui.active) {
        const auto pos=PinPosition(field,cup,blue,ping);
        DrawPin(draw,pos,ping,compact ? nullptr : &labels);
        if (visible.Contains(pos)) {
            if (aux) ui.RecordDraw(ping,true);
            else ui.RecordPin(ping,pos);
        }
    }
    draw->PopClipRect();
    return labels;
}
inline void PickMap(const ImRect& field,bool cup,bool blue,PingUi& ui,bool blocked=false) {
    if (!ui.armed || !ui.Available() || field.GetWidth()<1.f || field.GetHeight()<1.f) return;
    const auto& io=ImGui::GetIO();
    if (io.AppFocusLost) { ui.pressed_field=false; return; }
    const bool over=field.Contains(io.MousePos) && ImGui::IsWindowHovered() && !blocked;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) ui.pressed_field=over;
    if (!ImGui::IsMouseReleased(ImGuiMouseButton_Left)) return;
    const bool click=ui.pressed_field && over &&
        io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < io.MouseDragThreshold*io.MouseDragThreshold;
    ui.pressed_field=false;
    if (!click) return;
    const auto uv=FromFigure((io.MousePos.x-field.Min.x)/field.GetWidth(),
                             (io.MousePos.y-field.Min.y)/field.GetHeight(),cup,blue);
    ui.Place(uv.x,uv.y);
}

inline void Notice(const PingUi& ui,bool dual_screen=false) {
    if (ui.toolbar_shown) return;
    const bool warning=ui.duplicate || (ui.local_trial && ui.transport_error);
    const Ping* recent=nullptr;
    if (!warning && dual_screen) recent=Latest(ui);
    else if (!warning) {
        for (const Ping& p : ui.active)
            if (p.sender!=ui.seat && (!recent || p.created>recent->created)) recent=&p;
        if (!recent) recent=Latest(ui);
        if (recent && field_ping::Clock::now()-recent->created>std::chrono::seconds(3)) return;
    }
    if (!recent && !warning) return;
    const auto* vp=ImGui::GetMainViewport();
    float font=std::clamp(vp->Size.y/48.f,15.f,28.f);
    const std::string msg=warning ? BlockReason(ui) : Summary(ui,*recent)+
                          (ui.seat%100==9 ? "" : "   [M]");
    auto size=ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0.f,msg.c_str());
    if (size.x+20.f>vp->Size.x && size.x>0.f) {
        font=std::max(12.f,font*(vp->Size.x-20.f)/size.x);
        size=ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0.f,msg.c_str());
    }
    const ImVec2 pos{vp->Pos.x+(vp->Size.x-size.x)*.5f,vp->Pos.y+vp->Size.y*.265f};
    auto* draw=ImGui::GetForegroundDrawList();
    draw->AddRectFilled({pos.x-8,pos.y-3},{pos.x+size.x+8,pos.y+size.y+3},IM_COL32(19,29,36,212),4.f);
    draw->AddText(ImGui::GetFont(),font,pos,warning ? IM_COL32(255,176,112,255) : Color(recent->kind),msg.c_str());
    if (recent && size.x<=vp->Size.x && pos.y+size.y<=vp->Pos.y+vp->Size.y) ui.RecordDraw(*recent);
}
} // namespace ping_ui
} // namespace luojiamaster
