#pragma once
#include "app/cup_zones.h"
#include "arena/arena_view.h"
#include "panel/hud_text.h"

namespace luojiamaster::cup_sites {
using RoboGo::app::CupZones;
struct Site { const char* name; const char* short_name; float x, y, mesh_top; };
// Centres of the fixed building landmarks in embedded rule figure 4-1
// (903 x 499), identified using callouts 4 and 15 of figure 4-4.
// mesh_top is the highest surface at the calibrated point in the two scene
// assets (ray/triangle intersections, the models agree within 2 mm).
inline constexpr std::array<Site,4> sites{{
    {"R 前哨","R哨",355,371,1.818f}, {"B 前哨","B哨",548,128,1.819f},
    {"R 基地","R基",92,249,1.304f}, {"B 基地","B基",811,249,1.319f}
}};

inline const char* Owner(const RoboGo::app::CupZone& zone, bool stale) {
    if (!zone.blue) return stale ? "待更新" : "等待";
    if (*zone.blue) return zone.temporary ? "蓝临控" : "蓝全控";
    return zone.temporary ? "红临控" : "红全控";
}

inline ImU32 Tint(std::optional<bool> blue) {
    if (!blue) return IM_COL32(192,199,202,255);
    return *blue ? IM_COL32(110,207,249,255) : IM_COL32(255,158,150,255);
}

template<typename Project>
void Draw(ImDrawList* draw, const ImRect& bounds, const CupZones& zones,
          Project project, bool detailed, float font, RoboGo::arena::ReplayCanvas* canvas = nullptr) {
    draw->PushClipRect(bounds.Min,bounds.Max,true);
    for (size_t i=0; i<sites.size(); ++i) {
        const auto& site = sites[i];
        const auto& zone = zones.site[i];
        const auto anchor = project(i,site);
        if (!bounds.Contains(anchor)) continue;
        const float d = std::max(2.f,font*.23f);
        const ImU32 color = Tint(zone.blue);
        const ImVec2 lo{anchor.x-d,anchor.y-d}, hi{anchor.x+d,anchor.y+d};
        draw->AddRectFilled(lo,hi,zone.blue && !zone.temporary ? color : IM_COL32(24,30,34,240));
        draw->AddRect(lo,hi,color,0,1.6f);
        char label[64];
        if (detailed) std::snprintf(label,sizeof(label),"%s · %s",site.name,Owner(zone,zones.stale));
        else std::snprintf(label,sizeof(label),"%s%s",site.short_name,zone.blue ? (zone.temporary ? "临" : "") : "?");
        const auto size = ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0.f,label);
        const float x = std::clamp(anchor.x-size.x*.5f,bounds.Min.x+2.f,std::max(bounds.Min.x+2.f,bounds.Max.x-size.x-2.f));
        const float y = std::clamp(hi.y+2.f,bounds.Min.y+1.f,std::max(bounds.Min.y+1.f,bounds.Max.y-size.y-1.f));
        const ImRect tag{{x-2.f,y-1.f},{x+size.x+2.f,y+size.y+1.f}};
        draw->AddRectFilled(tag.Min,tag.Max,IM_COL32(22,28,33,222),2.f);
        draw->AddText(ImGui::GetFont(),font,{x,y},color,label);
        if (canvas && canvas->label_count < int(canvas->labels.size()))
            canvas->labels[canvas->label_count++] = {tag.Min,tag.Max,lo,hi};
    }
    draw->PopClipRect();
}

inline void Map(ImDrawList* draw, const ImRect& bounds, bool blue, const CupZones& zones,
                bool detailed, float font, RoboGo::arena::ReplayCanvas* canvas = nullptr) {
    Draw(draw,bounds,zones,[&](size_t,const Site& site) {
        const float u=site.x/903.f, v=site.y/499.f;
        return ImVec2{bounds.Min.x+(blue ? 1.f-u : u)*bounds.GetWidth(),
                      bounds.Min.y+(blue ? 1.f-v : v)*bounds.GetHeight()};
    },detailed,font,canvas);
}
} // namespace luojiamaster::cup_sites
