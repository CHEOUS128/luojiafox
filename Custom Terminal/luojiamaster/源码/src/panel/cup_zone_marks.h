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

// Inner line = current ownership. The independent outer arc can belong to
// the other team. No wall-clock animation is used for activation progress.
inline void DrawSiteRing(ImDrawList* draw, ImVec2 p, float radius, const RoboGo::app::CupZone& zone) {
    const auto tint = Tint(zone.blue);
    const float stroke = std::clamp(radius*.2f,1.3f,2.7f);
    const auto shadow = IM_COL32(8,16,24,217);
    const float dot = radius*.36f;
    if (!zone.blue) {
        draw->AddRect({p.x-dot,p.y-dot},{p.x+dot,p.y+dot},shadow,0.f,stroke+2.f);
        draw->AddRect({p.x-dot,p.y-dot},{p.x+dot,p.y+dot},tint,0.f,stroke);
        return;
    }
    draw->AddCircle(p,radius,shadow,24,stroke+2.f);
    if (zone.temporary) {
        constexpr float segment = 2.f*IM_PI/6.f;
        for (int n=0; n<6; ++n) {
            draw->PathArcTo(p,radius-.5f,segment*(n+.18f),segment*(n+.82f),4);
            draw->PathStroke(tint,stroke);
        }
    } else draw->AddCircle(p,radius,tint,24,stroke);
    if (zone.activation) {
        const float outer = radius+2.f*stroke;
        const float fraction = float(zone.activation->seconds)/RoboGo::app::kCupActivationSeconds;
        draw->AddCircle(p,outer,shadow,36,stroke+2.f);
        draw->PathArcTo(p,outer-.5f,-.5f*IM_PI,(2.f*fraction-.5f)*IM_PI,24);
        draw->PathStroke(Tint(zone.activation->blue),stroke+.6f);
    }
    if (zone.pulse > 0.f) {
        const auto alpha = static_cast<ImU32>(220.f*zone.pulse);
        const ImU32 fade = (tint & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
        draw->AddCircle(p,radius*(1.25f+2.2f*(1.f-zone.pulse)),fade,40,stroke);
    }
}

// Keep the building pinned. Only its caption may move aside for an existing
// vehicle badge, a previous building label or the viewport edge.
inline ImRect Caption(const ImRect& bounds, ImVec2 p, float gap, ImVec2 size,
                      const RoboGo::arena::ReplayCanvas* canvas) {
    const float x = std::clamp(p.x-size.x*.5f,bounds.Min.x,bounds.Max.x-size.x);
    const float y = std::clamp(p.y-size.y*.5f,bounds.Min.y,bounds.Max.y-size.y);
    const std::array<ImVec2,4> candidates{{
        {x,p.y+gap}, {x,p.y-gap-size.y}, {p.x+gap,y}, {p.x-gap-size.x,y}
    }};
    ImRect best;
    int cost = INT_MAX;
    for (const auto& pt : candidates) {
        const ImRect tag{pt,{pt.x+size.x,pt.y+size.y}};
        if (!bounds.Contains(tag)) continue;
        int overlaps = 0;
        if (canvas) for (int i=0; i<canvas->label_count; ++i) {
            const auto& used = canvas->labels[i];
            if (tag.Overlaps({used.lo,used.hi})) ++overlaps;
            if (tag.Overlaps({used.piece_lo,used.piece_hi})) overlaps+=2;
        }
        if (overlaps < cost) { best=tag; cost=overlaps; }
        if (!cost) break;
    }
    return best;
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
        const float radius = detailed ? std::max(8.f,font*.75f) : std::max(4.f,font*.38f);
        DrawSiteRing(draw,anchor,radius,zone);
        const float d = radius*(zone.activation ? 1.55f : 1.1f);
        const ImU32 color = Tint(zone.blue);
        const ImVec2 lo{anchor.x-d,anchor.y-d}, hi{anchor.x+d,anchor.y+d};
        const char* name = detailed ? site.name : site.short_name;
        const char* owner = detailed ? Owner(zone,zones.stale) : (!zone.blue ? "?" : zone.temporary ? "临" : "");
        char timer[32]{};
        if (detailed && zone.activation)
            std::snprintf(timer,sizeof(timer),"%s %d/%ds",zone.activation->blue ? "蓝" : "红",
                          zone.activation->seconds,RoboGo::app::kCupActivationSeconds);
        auto width = [font](const char* text) { return ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0.f,text).x; };
        const float pad = detailed ? font*.32f : 2.f;
        const float owner_x = pad+width(name)+(detailed ? pad : 0.f);
        const float timer_x = owner_x+width(owner)+pad;
        const ImVec2 size{timer_x+(*timer ? width(timer)+pad : 0.f),font+(detailed ? 5.f : 2.f)};
        if (size.x > bounds.GetWidth() || size.y > bounds.GetHeight()) continue;
        const auto tag = Caption(bounds,anchor,d+2.f,size,canvas);
        if (!tag.GetWidth()) continue;
        const float y = tag.GetCenter().y-.5f*font;
        draw->AddRectFilled(tag.Min,tag.Max,IM_COL32(14,23,31,228),3.f);
        draw->AddText(ImGui::GetFont(),font,{tag.Min.x+pad,y},detailed ? hud::muted : color,name);
        draw->AddText(ImGui::GetFont(),font,{tag.Min.x+owner_x,y},color,owner);
        if (*timer) draw->AddText(ImGui::GetFont(),font,{tag.Min.x+timer_x,y},Tint(zone.activation->blue),timer);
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
