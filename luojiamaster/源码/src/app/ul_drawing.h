#pragma once
#include "app/application_types.h"
#include "panel/hud_text.h"
#include <algorithm>
#include <string_view>

namespace RoboGo::app::ul_drawing {
inline void Gap(float height) { ImGui::Dummy(ImVec2(0, height)); }
inline void Kicker(const char *text) {
    ImGui::TextColored(ImVec4(.41f,.82f,.72f,1), "%s", text);
}
inline void Title(const char *text, float size) {
    ImGui::PushFont(nullptr, size); ImGui::TextUnformatted(text); ImGui::PopFont();
}
inline void Status(std::string_view text) {
    if (text.empty()) return;
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1,.80f,.51f,1));
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(text.data(), text.data()+text.size());
    ImGui::PopTextWrapPos(); ImGui::PopStyleColor();
}
inline bool Button(const char *text, bool primary=false, float width=0) {
    if (primary) {
        ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(.13f,.44f,.39f,1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(.17f,.53f,.47f,1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,ImVec4(.11f,.36f,.32f,1));
    }
    const bool pressed=ImGui::Button(text,ImVec2(width,0));
    if(primary) ImGui::PopStyleColor(3);
    return pressed;
}
struct Rect { ImVec2 a,b; };
inline Rect Fit(ImVec2 a, ImVec2 b, float ratio){
    const float w=std::min(b.x-a.x,(b.y-a.y)*ratio), h=w/ratio;
    const ImVec2 p((a.x+b.x-w)*.5f,(a.y+b.y-h)*.5f);
    return {p,ImVec2(p.x+w,p.y+h)};
}
inline void Label(ImDrawList *dl, ImVec2 point, float fontsize, const char *text, ImU32 color){
    ImFont *font=ImGui::GetFont();
    const auto size=font->CalcTextSizeA(fontsize,1e5f,0,text);
    dl->AddText(font,fontsize,ImVec2(point.x-size.x*.5f,point.y-size.y*.5f),color,text);
}
// Official guide, fig. 3-1: the three control-area emblems in the complete
// overhead image (including the walls). Coordinates are fractions of that image.
struct LeagueLandmark { ImVec2 uv; const char *name; };
inline constexpr std::array<LeagueLandmark, 3> league_landmarks{{
    {{.302f, .406f}, "红方高地"}, {{.5f, .5f}, "中央控制区"}, {{.698f, .592f}, "蓝方高地"}
}};
inline float LeagueMapAspect(ImVec2 pixels) {
    return pixels.x > 0.f && pixels.y > 0.f ? pixels.x / pixels.y : 1060.f / 723.f;
}
inline ImVec2 LeagueMapPoint(Rect box, ImVec2 uv, bool blue) {
    if (blue) uv = {1.f - uv.x, 1.f - uv.y};
    return {box.a.x + (box.b.x - box.a.x) * uv.x, box.a.y + (box.b.y - box.a.y) * uv.y};
}
enum class LeagueMapDetail { Terrain, Named };
inline std::optional<Rect> Map(const TextureView &tex, float height, bool blue, LeagueMapDetail detail, bool sample_points = false) {
    const ImVec2 top = ImGui::GetCursorScreenPos();
    const ImVec2 area{std::max(1.f, ImGui::GetContentRegionAvail().x), std::max(1.f, height)};
    ImGui::Dummy(area);
    ImDrawList *draw = ImGui::GetWindowDrawList();
    if (!tex.IsReady()) {
        Label(draw, {top.x + area.x * .5f, top.y + area.y * .5f}, ImGui::GetFontSize(),
              "场馆图未就绪", IM_COL32_WHITE);
        return {};
    }
    const auto field = Fit(top, {top.x + area.x, top.y + area.y}, LeagueMapAspect(tex.size));
    const ImVec2 uv0 = blue ? ImVec2(1, 1) : ImVec2(0, 0);
    const ImVec2 uv1 = blue ? ImVec2(0, 0) : ImVec2(1, 1);
    draw->AddImage(tex.texture_ref, field.a, field.b, uv0, uv1);
    if (detail == LeagueMapDetail::Terrain && !sample_points) return field;
    draw->PushClipRect(field.a, field.b, true);
    const float width = field.b.x - field.a.x;
    const float font = std::min(ImGui::GetFontSize(), width / 24.f);
    if (detail == LeagueMapDetail::Named && font >= 11.f) {
        for (const auto &site : league_landmarks) {
            const ImVec2 pin = LeagueMapPoint(field, site.uv, blue);
            const auto label = ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0.f, site.name);
            // Put names below their emblems in screen space even for the blue seat.
            const ImVec2 pos{pin.x - .5f * label.x, pin.y + .065f * (field.b.y - field.a.y)};
            hud::Outline(draw, pos, hud::white, site.name, font);
        }
    }
    if (sample_points) { // Optional dots in the separate window diagnostics.
        const auto dot = [&](ImVec2 uv, const char *name) {
            const auto pos = LeagueMapPoint(field, uv, blue);
            draw->AddCircleFilled(pos, std::max(8.f, font * .75f), IM_COL32(71, 73, 139, 255));
            Label(draw, pos, font, name, IM_COL32_WHITE);
        };
        dot({.18f, .76f}, "1");
        dot({.79f, .26f}, "2");
    }
    draw->PopClipRect();
    return field;
}
} // namespace RoboGo::app::ul_drawing
