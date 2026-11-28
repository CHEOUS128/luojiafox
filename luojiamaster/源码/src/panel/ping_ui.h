#pragma once
#include "app/field_ping.h"
#include "arena/replay_projection.h"
#include "panel/hud_text.h"
#include <functional>

namespace luojiamaster {
// One per local match. The trial-room snapshot supplies the only visible markers.
struct PingUi {
    int seat{};
    bool connected{};
    std::vector<field_ping::Ping> active;
    std::optional<field_ping::Kind> armed;
    std::function<bool(field_ping::Kind,float,float,float)> place;
    std::function<bool(int,std::uint32_t)> confirm;
    std::function<bool(std::uint32_t)> withdraw;
    bool pressed_field{};

    void Cancel() { armed.reset(); pressed_field=false; }
    bool Place(float u,float v,float height=0.f) {
        if (!armed || !connected || !place || !field_ping::Valid(*armed,u,v,height)) return false;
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

inline std::string Summary(const PingUi& ui,const Ping& p) {
    const char* area=p.u<.35f ? "红方半场" : p.u>.65f ? "蓝方半场" : "中场";
    std::string line=SeatName(p.sender)+" · "+area+" · "+Name(p.kind);
    if (p.sender==ui.seat) {
        for (const int seat : field_ping::Seats)
            if (p.SeenBy(seat)) line+="  "+SeatName(seat)+"已收到";
    } else if (p.SeenBy(ui.seat)) line+="  已收到";
    return line;
}

inline void Toolbar(PingUi& ui,bool commander) {
    ImGui::PushID("field-ping");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(commander ? "地图指令" : "队内标点");
    if (!ui.connected) {
        ImGui::SameLine(); ImGui::TextDisabled("等待房间连接");
        ui.Cancel();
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
    if (ui.armed) {
        ImGui::SameLine(); ImGui::TextDisabled("点场地落标");
        ImGui::SameLine(); if (ImGui::SmallButton("取消")) ui.Cancel();
    }
    if (!ui.active.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("当前标点")) ImGui::OpenPopup("标点列表");
        if (ImGui::BeginPopup("标点列表")) {
            for (const auto& ping : ui.active) {
                ImGui::PushID(ping.sender);
                ImGui::TextUnformatted((SeatName(ping.sender)+" · "+Name(ping.kind)).c_str());
                ImGui::SameLine();
                if (ping.sender==ui.seat) {
                    if (ImGui::SmallButton("撤回") && ui.withdraw) ui.withdraw(ping.id);
                    for (int seat : field_ping::Seats) if (ping.SeenBy(seat)) {
                        ImGui::SameLine(); ImGui::TextDisabled("%s已收到",SeatName(seat).c_str());
                    }
                } else if (ping.SeenBy(ui.seat)) ImGui::TextDisabled("已确认");
                else if (ImGui::SmallButton("收到") && ui.confirm) ui.confirm(ping.sender,ping.id);
                ImGui::PopID();
            }
            ImGui::EndPopup();
        }
    }
    ImGui::PopID();
}

inline void DrawPin(ImDrawList* draw,ImVec2 pos,const Ping& p,bool compact) {
    const float font=ImGui::GetFontSize();
    const float r=compact ? std::clamp(font*.26f,4.f,7.f) : std::clamp(font*.42f,6.f,14.f);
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
    if (!compact) hud::Outline(draw,{pos.x+r+4,pos.y-font*.48f},color,Name(p.kind));
}

inline void MiniButton(PingUi& ui) {
    ImGui::SameLine();
    ImGui::BeginDisabled(!ui.connected);
    if (ImGui::SmallButton(ui.armed ? "取消" : "标点")) {
        if (ui.armed) ui.Cancel();
        else ui.armed=Kind::Mark;
    }
    ImGui::EndDisabled();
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
inline void DrawMap(ImDrawList* draw,const ImRect& field,bool cup,bool blue,const PingUi& ui,bool compact) {
    draw->PushClipRect(field.Min,field.Max,true);
    for (const Ping& ping : ui.active) {
        const auto uv=ToFigure(ping.u,ping.v,cup,blue);
        DrawPin(draw,{field.Min.x+uv.x*field.GetWidth(), field.Min.y+uv.y*field.GetHeight()},ping,compact);
    }
    draw->PopClipRect();
}
inline void PickMap(const ImRect& field,bool cup,bool blue,PingUi& ui,bool blocked=false) {
    if (!ui.armed || !ui.connected || field.GetWidth()<1.f || field.GetHeight()<1.f) return;
    const auto& io=ImGui::GetIO();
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
    const Ping* recent=nullptr;
    if (dual_screen) recent=Latest(ui);
    else {
        for (const Ping& p : ui.active)
            if (p.sender!=ui.seat && (!recent || p.created>recent->created)) recent=&p;
        if (recent && field_ping::Clock::now()-recent->created>std::chrono::seconds(3)) return;
    }
    if (!recent) return;
    const auto* vp=ImGui::GetMainViewport();
    const float font=std::clamp(vp->Size.y/48.f,15.f,28.f);
    const std::string msg=Summary(ui,*recent)+
                          (ui.seat%100==9 ? "" : "   [M]");
    const auto size=ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0.f,msg.c_str());
    const ImVec2 pos{vp->Pos.x+(vp->Size.x-size.x)*.5f,vp->Pos.y+vp->Size.y*.265f};
    auto* draw=ImGui::GetForegroundDrawList();
    draw->AddRectFilled({pos.x-8,pos.y-3},{pos.x+size.x+8,pos.y+size.y+3},IM_COL32(19,29,36,212),4.f);
    draw->AddText(ImGui::GetFont(),font,pos,Color(recent->kind),msg.c_str());
}
} // namespace ping_ui
} // namespace luojiamaster
