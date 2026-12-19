#include "header_panel.h"
#include "panel/brand_mark.h"
#include "panel/cup_zone_marks.h"
#include "app/match_values.h"
#include "panel/hud_text.h"
#include <cstring>

namespace {
using RoboGo::app::kUlStartingControlDegree;

float TextWidth(const char *text, float font) {
    return ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, 0.f, text).x;
}

void CenteredText(ImDrawList *draw, float x, float top, float font, const char *text, ImU32 color = IM_COL32_WHITE) {
    hud::Outline(draw, {x - TextWidth(text, font) * .5f, top}, color, text, font);
}

constexpr ImU32 amber = IM_COL32(255, 214, 138, 255);

// Both competitions share the scoreboard geometry. Clip the same silhouette for every
// fill, so a low score is still proportional at the angled end of the ribbon.
void ScoreRibbon(ImDrawList *draw, ImVec2 a, ImVec2 b, bool blue, ImU32 tint, float fraction,
                 float before = 0.f, float fade = 0.f) {
    const float h = b.y - a.y;
    const float cut = h * .31f;
    const ImVec2 points[] = {{a.x, a.y + (blue ? 0.f : cut)},
                             {blue ? b.x - cut : a.x + cut, a.y},
                             {b.x, a.y + (blue ? cut : 0.f)},
                             {b.x - cut * .38f, b.y}, {a.x + cut * .38f, b.y}};
    draw->AddConvexPolyFilled(points, 5, blue ? IM_COL32(11, 43, 66, 185) : IM_COL32(72, 24, 37, 185));
    const auto paint = [&](float start, float end, ImU32 color) {
        if (end <= start) return;
        const float x = blue ? a.x : b.x;
        const float w = b.x - a.x;
        draw->PushClipRect({x + (blue ? start : -end)*w, a.y},
                           {x + (blue ? end : -start)*w, b.y}, true);
        draw->AddConvexPolyFilled(points, 5, color);
        draw->PopClipRect();
    };
    paint(0.f, fraction, tint);
    if (fade > 0.f) paint(fraction, before, IM_COL32(255, 232, 198, static_cast<int>(202.f*fade)));
    draw->AddPolyline(points, 5, IM_COL32(8, 19, 30, 174), 1.9f, ImDrawFlags_Closed);
    draw->AddPolyline(points, 5, tint, 1.f, ImDrawFlags_Closed);
    draw->AddLine({a.x + cut, a.y + 1.f}, {b.x - cut, a.y + 1.f}, IM_COL32(255, 255, 255, 103));
}

// Each figure occupies the same cell, even if the OS supplies a proportional font.
float ClockFace(ImDrawList *draw, float center, float top, float font, float max_width,
                const char *time, bool warning) {
    float digit = TextWidth("-", font);
    for (char c = '0'; c <= '9'; ++c) {
        const char sample[] = {c, 0};
        digit = std::max(digit, TextWidth(sample, font));
    }
    const float colon = std::max(.34f * font, TextWidth(":", font));
    const float width = digit * static_cast<float>(std::strlen(time)-1) + colon;
    const float scale = std::min(1.f, max_width / std::max(1.f, width));
    const float left = center - .5f * width * scale;
    font *= scale;
    draw->AddRectFilled({left - font*.19f, top}, {2*center-left + font*.19f, top+font},
                        IM_COL32(8, 19, 30, 122), font*.13f);
    float x = left;
    for (auto *p = time; *p; ++p) {
        const float advance = scale * (*p == ':' ? colon : digit);
        const char glyph[] = {*p, 0};
        CenteredText(draw, x + advance*.5f, top, font, glyph, warning ? amber : hud::white);
        x += advance;
    }
    return left - font*.19f;
}

// Pause, telemetry loss and settlement use different silhouettes as well as text.
void PhaseLabel(ImDrawList *draw, float center, float top, float font, float width,
                const char *text, const GameStatus *game, bool stale) {
    const bool final = !stale && game && game->has_current_stage() && game->current_stage() == 5;
    const bool paused = !final && game && game->has_is_paused() && game->is_paused();
    const bool highlight = paused || stale || final;
    const float measured = TextWidth(text, font);
    const float fit = std::min(1.f, width / std::max(1.f, measured + (highlight ? font * 1.4f : 0.f)));
    const float h = font*fit, w = measured*fit;
    const float y = top + .5f * (font-h);
    if (highlight) {
        const float left = center - .5f*w - .64f*h;
        draw->AddRectFilled({left,y}, {2*center-left,y+h}, IM_COL32(15,26,38,176), .22f*h);
        for (float edge : {left, 2*center-left}) {
            if (stale) {
                draw->AddCircle({edge, y+.5f*h}, h*.22f, amber, 0, std::max(1.f,h*.09f));
            } else if (paused) {
                for (float x : {edge-.18f*h, edge+.05f*h})
                    draw->AddRectFilled({x,y+.22f*h},{x+.13f*h,y+.78f*h}, amber);
            } else {
                draw->AddQuadFilled({edge,y+.2f*h},{edge+.24f*h,y+.5f*h},
                                    {edge,y+.8f*h},{edge-.24f*h,y+.5f*h}, amber);
            }
        }
    }
    CenteredText(draw, center, y, h, text, highlight ? amber : hud::white);
}

bool OwnRole(const State &state, bool blue, int role) {
    const auto &seat = state.robot_static_status;
    return seat && seat->has_robot_id() && seat->robot_id() == static_cast<uint32_t>((blue ? 100 : 0) + role);
}

bool DecidedBy(const State &state, uint32_t reason) {
    const auto &game = state.game_status;
    return game && game->has_current_stage() && game->current_stage() == 5 &&
           game->has_end_reason() && game->end_reason() == reason &&
           !state.awaiting_clock_recovery &&
           RoboGo::app::MatchClockFreshness(state, std::chrono::steady_clock::now()) == RoboGo::app::MatchReception::Current;
}

template<bool increasing>
float ScoreFade(const State &state, const RoboGo::app::ScoreChange<increasing> &change,
                std::optional<uint32_t> reading) {
    if (!hud::score_trail || !reading || change.current != reading) return 0.f;
    const auto now = std::chrono::steady_clock::now();
    return RoboGo::app::CanShowScoreChange(state, now) ? change.Strength(now) : 0.f;
}

// Cup CP is cumulative, so only an increase lights up the new total.
void ControlHighlight(ImDrawList *draw, const State &state, std::optional<bool> own_blue, bool blue,
                      float left, float right, float y, float font) {
    if (!own_blue) return;
    const auto cp = RoboGo::app::ControlForTeam2027(own_blue, state, blue);
    if (!cp) return;
    const auto &gain = state.hud_changes.cup_points[*own_blue != blue];
    const float fade = DecidedBy(state, 2) ? 1.f : ScoreFade(state, gain, cp);
    if (fade > 0.f)
        draw->AddLine({left,y}, {right,y}, IM_COL32(255, 219, 152, static_cast<int>(255.f*fade)),
                      std::max(1.f,font*.12f));
}

void DrawTeamBars(const State &state, bool blue, float left, float right, float top, float font) {
    auto *draw = ImGui::GetWindowDrawList();
    const ImU32 team = blue ? IM_COL32(13, 154, 208, 246) : IM_COL32(218, 65, 80, 246);
    const float bar_height = font * 1.61f;
    const ImVec2 start{left, top}, end{right, top + bar_height};
    const auto control = RoboGo::app::ControlDegree2027(state, blue);
    const auto &drop = state.hud_changes.control[blue];
    const float fade = ScoreFade(state, drop, control);
    constexpr float full_scale = static_cast<float>(kUlStartingControlDegree);
    ScoreRibbon(draw, start, end, blue, team, std::min(control.value_or(0), kUlStartingControlDegree)/full_scale,
                std::min(drop.before, kUlStartingControlDegree)/full_scale, fade);
    const char *label = blue ? "蓝方控制度" : "红方控制度";
    char points[32] = "等待";
    if (control) ImFormatString(points, IM_ARRAYSIZE(points), "%u / %u", *control, kUlStartingControlDegree);
    const float padding = font * .55f;
    const float text_y = top + (bar_height - font) * .5f;
    hud::Outline(draw, {blue ? right - padding - TextWidth(label, font) : left + padding, text_y},
                 IM_COL32_WHITE, label, font);
    hud::Outline(draw, {blue ? left + padding : right - padding - TextWidth(points, font), text_y},
                 DecidedBy(state, 2) ? amber : IM_COL32_WHITE, points, font);

    // Keep the middle of the video free. On narrow screens omit optional
    // history before reducing the size of the current score.
    const auto &game = state.game_status;
    const auto other = RoboGo::app::ControlDegree2027(state, !blue);
    if (control && other && game && !state.awaiting_clock_recovery &&
        RoboGo::app::MatchClockFreshness(state, std::chrono::steady_clock::now()) == RoboGo::app::MatchReception::Current) {
        const bool ours = RoboGo::app::BlueIdentity2027(state.robot_static_status) == blue;
        std::string delta;
        if (ours) {
            delta = *control == *other ? "我方持平" : *control > *other ?
                "我方领先 " + std::to_string(*control - *other) : "我方落后 " + std::to_string(*other - *control);
        }
        const auto loss = state.hud_changes.history.Delta(blue, game->stage_countdown_sec());
        std::string trend;
        if (game->current_stage() == 4)
            trend = std::string("近10秒 ") + (loss ? (*loss > 0 ? "+" : "") + std::to_string(*loss) : "等待");
        const float a = left + 2 * padding + TextWidth(blue ? points : label, font);
        const float b = right - 2 * padding - TextWidth(blue ? label : points, font);
        std::string text = delta + (delta.empty() || trend.empty() ? "" : "  ·  ") + trend;
        if (TextWidth(text.c_str(), .74f * font) > b - a) text = ours ? delta : trend;
        if (b > a && !text.empty()) {
            const float f = std::min(.88f * font, font * (b-a) / TextWidth(text.c_str(), font));
            if (f >= .68f * font)
                CenteredText(draw, (a+b)*.5f, top + (bar_height-f)*.5f, f, text.c_str());
        }
    }

    constexpr std::array<int, 3> roles{1, 3, 7};
    constexpr std::array<const char *, 3> names{"重装 1", "步兵 3", "哨兵 7"};
    const float gap = font * .55f;
    const float width = (right - left - 2.f * gap) / 3.f;
    const float names_top = end.y + font * .20f;
    const float rail_top = names_top + font * 1.05f;
    const float rail_bottom = rail_top + font * .35f;
    for (size_t i = 0; i < roles.size(); ++i) {
        const float x = left + static_cast<float>(i) * (width + gap);
        const float center = x + width * .5f;
        const auto hp = RoboGo::app::Health2027(state.robot_static_status, state.global_unit_status, blue, roles[i]);
        const auto cap = RoboGo::app::HealthCap2027(state, blue, roles[i]);
        const bool ours = OwnRole(state, blue, roles[i]);
        const std::string title = ours ? std::string("我 · ") + names[i] : names[i];
        const float title_font = font * std::min(1.f, width / TextWidth(title.c_str(),font));
        CenteredText(draw, center, names_top, title_font, title.c_str(), ours ? amber : hud::white);
        draw->AddRectFilled({x, rail_top}, {x + width, rail_bottom}, IM_COL32(32, 37, 44, 177));
        char number[32] = "等待";
        if (hp) {
            // Unconfirmed max: absolute scale with a tick every 100 HP, not a percentage.
            const uint32_t scale = cap.value_or(roles[i] == 1 ? 450u : 350u);
            const float filled = width * (std::min(*hp, scale) / static_cast<float>(scale));
            if (filled > 0.f) draw->AddRectFilled({x, rail_top}, {x + filled, rail_bottom}, team);
            if (cap) {
                ImFormatString(number, IM_ARRAYSIZE(number), "%u/%u", *hp, *cap);
            } else {
                ImFormatString(number, IM_ARRAYSIZE(number), "%u 点", *hp);
                for (uint32_t tick = 100; tick < scale; tick += 100) {
                    const float tx = x + width * tick / scale;
                    draw->AddLine({tx, rail_top}, {tx, rail_bottom}, IM_COL32(235, 241, 245, 225));
                }
                if (ImGui::IsWindowHovered() && !(ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) &&
                    ImGui::IsMouseHoveringRect({x, names_top}, {x + width, rail_bottom + 1.3f * font}))
                    ImGui::SetTooltip("每格 100 点血，满血值待确认");
            }
        }
        draw->AddRect({x, rail_top}, {x + width, rail_bottom}, IM_COL32(235, 241, 245, 174));
        CenteredText(draw, center, rail_bottom + font * .13f, font, number,
                     !hp ? hud::muted : *hp == 0 ? amber : hud::white);
    }
}
} // namespace

bool ShowAllianceHeader(const State &state, bool local_trial, bool blue, bool heavy) {
    bool menu = false;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    if (ImGui::Begin("HeaderWindow", nullptr, flags)) {
        const ImVec2 pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        const float native_font = ImGui::GetFontSize();
        const float font = std::min({std::clamp(size.x / 80.f, native_font, native_font * 1.6f),
                                     size.y / 5.2f, size.x / 49.f});
        const float center = pos.x + size.x * .5f;
        const float center_half_width = 5.5f * font;
        const float top = pos.y + font * .32f;
        DrawTeamBars(state, false, pos.x + font, center - center_half_width, top, font);
        DrawTeamBars(state, true, center + center_half_width, pos.x + size.x - font, top, font);

        auto *draw = ImGui::GetWindowDrawList();
        const auto &game = state.game_status;
        char seat[64] = {};
        ImFormatString(seat, IM_ARRAYSIZE(seat), "%s · %s%s", local_trial ? "本地测试" : state.loopback_source ? "本机联调" : "高校联盟赛",
                       blue ? "蓝方" : "红方", heavy ? "重装" : "步兵");
        CenteredText(draw, center, top - .15f * font, .91f * font, seat);
        const bool stale = RoboGo::app::MatchClockFreshness(state, std::chrono::steady_clock::now()) ==
                           RoboGo::app::MatchReception::Stale;
        const bool paused = game && game->has_is_paused() && game->is_paused();
        const auto clock = CupTimeText(stale || !game ? nullptr : &*game);
        const float clock_left = ClockFace(draw, center, top+.76f*font, 1.76f*font,
                                          2.f*center_half_width-font, clock.c_str(), stale || paused);
        luojiamaster::brand::DrawHudMarkInGap(draw, center - center_half_width + .2f * font,
                clock_left - .25f*font,
                top + 1.65f * font, 1.05f * font);
        const std::string phase = stale ? "赛况待更新" : LeaguePhaseText(game ? &*game : nullptr);
        char status[96] = {};
        if (game && game->has_current_stage() && game->current_stage() == 5 && !stale)
            ImFormatString(status, IM_ARRAYSIZE(status), "%s", phase.c_str());
        else if (game && game->has_current_round())
            ImFormatString(status, IM_ARRAYSIZE(status), "第 %u 局 · %s", game->current_round(), phase.c_str());
        else
            ImFormatString(status, IM_ARRAYSIZE(status), "局数待定 · %s", phase.c_str());
        PhaseLabel(draw, center, top + 2.55f * font, font, 2.f * center_half_width - .5f * font,
                   status, game ? &*game : nullptr, stale);

        const char *menu_label = "比赛菜单  Esc";
        const float button_width = ImGui::CalcTextSize(menu_label).x + 2.f * ImGui::GetStyle().FramePadding.x;
        ImGui::SetCursorScreenPos({center - button_width * .5f, top + 3.68f * font});
        menu = ImGui::SmallButton(menu_label);
    }
    ImGui::End();
    ImGui::PopStyleVar();
    return menu;
}

void AddTextInTheCenterOfRect(ImDrawList *draw_list, const char *text_begin, const char *text_end, float left, float top, float right, float bottom, ImU32 col) {
    ImVec2 text_size = ImGui::CalcTextSize(text_begin, text_end);
    draw_list->AddText(ImVec2(left + (right - left) / 2 - text_size.x / 2, top + (bottom - top) / 2 - text_size.y / 2), col, text_begin, text_end);
}

const char *GetGameResultName(uint32_t game_result) {
    switch (game_result) {
        case 0:
            return "平局";
        case 1:
            return "红方胜利";
        case 2:
            return "蓝方胜利";
        default:
            return nullptr;
    }
}

namespace {
std::string SettlementText(const GameStatus &game, bool league) {
    const char *winner = game.has_game_result() ? GetGameResultName(game.game_result()) : nullptr;
    std::string phase = winner ? winner : "比赛结算";
    const std::array<const char *, 8> reasons{
        "", league ? "" : "基地被摧毁", league ? "控制度" : "累计控制度",
        "全队总伤害", "全队剩余血量", "平局", "异常终止", "裁判判定"};
    if (game.has_end_reason() && game.end_reason() < reasons.size()) {
        const char *reason = reasons[game.end_reason()];
        if (*reason && phase != reason) phase.append(" · ").append(reason);
    }
    return phase;
}
} // namespace

std::string CupPhaseText(const GameStatus *game) {
    if (!game) return "等待赛况";
    if (game->has_current_stage() && game->current_stage() == 5) return SettlementText(*game, false);
    if (game->has_is_paused() && game->is_paused()) return "已暂停";
    constexpr std::array<const char *, 5> phases{"未开赛", "准备阶段", "裁判自检", "开赛倒计时", "比赛中"};
    if (!game->has_current_stage()) return "等待赛况";
    return game->current_stage() < phases.size() ? phases[game->current_stage()] : "未知阶段";
}

std::string LeaguePhaseText(const GameStatus *game) {
    constexpr std::array<const char *, 6> phases{"未开赛", "准备", "自检", "开赛倒计时", "比赛中", "结算"};
    if (!game || !game->has_current_stage() || game->current_stage() >= phases.size()) return "等待赛况";
    if (game->current_stage() != 5) return game->is_paused() ? "已暂停" : phases[game->current_stage()];
    return SettlementText(*game, true);
}

std::string CupTimeText(const GameStatus *game) {
    if (!game || !game->has_stage_countdown_sec() || game->stage_countdown_sec() < 0) return "--:--";
    const auto seconds = game->stage_countdown_sec();
    char buffer[32];
    ImFormatString(buffer, IM_ARRAYSIZE(buffer), "%02d:%02d", seconds / 60, seconds % 60);
    return buffer;
}

namespace {
void CupCenteredText(ImDrawList *draw, float center, float top, float font, float width,
                     const char *text, ImU32 color = IM_COL32_WHITE) {
    const float fitted_font = font * std::min(1.f, width / std::max(1.f, TextWidth(text, font)));
    CenteredText(draw, center, top, fitted_font, text, color);
}

// The neutral outpost meter belongs to a fixed R/B location, independent of who controls it.
void DrawCupHealthMeter(ImDrawList *draw, float left, float right, float top, float height,
                        const char *label, std::optional<uint32_t> hp, uint32_t cap,
                        ImU32 tint, bool fill_from_right, float font, const State *base_state = nullptr) {
    const ImVec2 start{left, top}, end{right, top + height};
    const float fraction = static_cast<float>(std::min(hp.value_or(0), cap)) / static_cast<float>(cap);
    const bool base = base_state != nullptr;
    const bool decisive = base && DecidedBy(*base_state, 1);
    if (base) {
        const auto &drop = base_state->hud_changes.cup_base[!fill_from_right];
        const float before = static_cast<float>(std::min(drop.before,cap)) / static_cast<float>(cap);
        ScoreRibbon(draw, start, end, !fill_from_right, tint, fraction, before, ScoreFade(*base_state, drop, hp));
    } else {
        const float radius = height * .18f;
        draw->AddRectFilled(start, end, IM_COL32(27, 35, 43, 145), radius);
        if (fraction > 0.f) {
            const float width = (right - left) * fraction;
            draw->AddRectFilled({fill_from_right ? right - width : left, top},
                                {fill_from_right ? right : left + width, end.y}, tint, radius);
        }
        draw->AddRect(start, end, tint, radius);
    }
    char number[32] = "等待";
    if (hp) ImFormatString(number, IM_ARRAYSIZE(number), "%u / %u", *hp, cap);
    const float inset = font * (base ? .59f : .45f);
    const float combined_width = TextWidth(label, font) + TextWidth(number, font) + inset;
    const float text_font = font * std::min(1.f, std::max(1.f, right - left - 2.f * inset) / combined_width);
    const float y = top + .5f * (height - text_font);
    // Keep both teams' base values next to the clock. Site R/B labels stay neutral.
    const bool mirror = base && !fill_from_right;
    hud::Outline(draw, {mirror ? right-inset-TextWidth(label,text_font) : left+inset, y},
                 IM_COL32_WHITE, label, text_font);
    hud::Outline(draw, {mirror ? left+inset : right-inset-TextWidth(number,text_font), y},
                 !hp ? hud::muted : (decisive || *hp == 0) ? amber : hud::white, number, text_font);
}

void DrawCupTeam(ImDrawList *draw, const State &state, bool blue, float left, float right,
                 float top, float font) {
    const ImU32 tint = blue ? IM_COL32(21, 157, 201, 245) : IM_COL32(201, 64, 68, 245);
    DrawCupHealthMeter(draw, left, right, top, 1.44f * font, blue ? "蓝方基地" : "红方基地",
                       RoboGo::app::CupBaseHp(state, blue), 10000, tint, !blue, font, &state);

    const float width = right - left;
    const float gap = .5f * font;
    const float outpost_width = .55f * width;
    const float station_left = blue ? right - outpost_width : left;
    const float cp_center = blue ? (left + station_left - gap) * .5f : (left + outpost_width + gap + right) * .5f;
    DrawCupHealthMeter(draw, station_left, station_left + outpost_width, top + 1.65f * font,
                       1.20f * font, blue ? "B 前哨站" : "R 前哨站", RoboGo::app::CupOutpostHp(state, blue),
                       1000, IM_COL32(102, 125, 140, 215), !blue, .91f * font);
    char control[64] = "累计控制度  等待";
    if (const auto cp = RoboGo::app::ControlDegree2027(state, blue))
        ImFormatString(control, IM_ARRAYSIZE(control), "累计控制度  %u", *cp);
    const float cp_width = width - outpost_width - gap;
    const bool decisive = DecidedBy(state, 2);
    ControlHighlight(draw, state, RoboGo::app::BlueIdentity2027(state.robot_static_status), blue,
                     cp_center-cp_width*.45f, cp_center+cp_width*.45f, top+2.87f*font, font);
    CupCenteredText(draw, cp_center, top + 1.74f * font, font, cp_width, control, decisive ? amber : hud::white);

    constexpr std::array<int, 4> ids{1, 3, 4, 7};
    constexpr std::array<const char *, 4> names{"重装 1", "步兵 3", "步兵 4", "哨兵 7"};
    const float slot = width / ids.size();
    for (size_t i = 0; i < ids.size(); ++i) {
        const float x = left + slot * (static_cast<float>(i) + .5f);
        const auto hp = RoboGo::app::Health2027(state.robot_static_status, state.global_unit_status, blue, ids[i]);
        const float y = top + 3.18f * font;
        // Other seats' maximum HP is not sent in the public roster. Show the actual reading.
        const bool ours = OwnRole(state, blue, ids[i]);
        const std::string title = ours ? std::string("我 · ") + names[i] : names[i];
        CupCenteredText(draw, x, y, .88f * font, slot - gap, title.c_str(), ours ? amber : hud::white);
        char hp_text[32] = "等待";
        if (hp) ImFormatString(hp_text, IM_ARRAYSIZE(hp_text), "%u", *hp);
        CupCenteredText(draw, x, y + 1.04f * font, font, slot - gap, hp_text,
                        !hp ? hud::muted : *hp == 0 ? amber : hud::white);
    }
}

void DrawCupPair(ImDrawList* draw, const RoboGo::app::CupZones& zones, size_t first,
                 float left, float right, float y, float font, bool playing) {
    using namespace luojiamaster::cup_sites;
    const float width=right-left;
    const auto owner=zones.PairOwner(first);
    const char* gain=first == 0 ? "+1/秒" : "+3/秒";
    char group[64];
    if (owner && playing) ImFormatString(group,IM_ARRAYSIZE(group),"%s  %s%s",first == 0 ? "前哨" : "基地",*owner ? "蓝" : "红",gain);
    else ImFormatString(group,IM_ARRAYSIZE(group),"%s阵地",first == 0 ? "前哨" : "基地");
    CupCenteredText(draw,left+width*.19f,y,font,width*.36f,group,Tint(playing ? owner : std::nullopt));
    for (int i=0; i<2; ++i) {
        const auto& zone=zones.site[first+i];
        char token[48];
        ImFormatString(token,IM_ARRAYSIZE(token),"%c · %s",i ? 'B' : 'R',Owner(zone,zones.stale));
        CupCenteredText(draw,left+width*(.52f+.32f*i),y,font,width*.30f,token,Tint(zone.blue));
    }
}

void DrawCupHeader(const State &state, bool local_trial) {
    auto *draw = ImGui::GetWindowDrawList();
    const auto pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    const float font = std::max(1.f, std::min({size.x / 85.f, size.y / 6.15f, 34.f * ImGui::GetScale()}));
    const float center = pos.x + size.x * .5f, half = 6.4f * font;
    const float top = pos.y + .30f * font;
    DrawCupTeam(draw, state, false, pos.x + font, center - half, top, font);
    DrawCupTeam(draw, state, true, center + half, pos.x + size.x - font, top, font);

    const auto *game = state.game_status ? &*state.game_status : nullptr;
    const auto now = std::chrono::steady_clock::now();
    const auto reception=RoboGo::app::MatchClockFreshness(state,now);
    const bool stale = reception == RoboGo::app::MatchReception::Stale;
    const auto time = CupTimeText(stale ? nullptr : game);
    const auto phase = stale ? std::string("赛况待更新") : CupPhaseText(game);
    const bool paused = !stale && game && game->has_is_paused() && game->is_paused();
    const auto zones = RoboGo::app::ReadCupZones(state, RoboGo::app::BlueIdentity2027(state.robot_static_status), now);
    const bool playing = game && game->has_current_stage() && game->current_stage() == 4 && !paused &&
        reception == RoboGo::app::MatchReception::Current;
    DrawCupPair(draw,zones,0,pos.x+font,center-half,top+5.21f*font,.78f*font,playing);
    DrawCupPair(draw,zones,2,center+half,pos.x+size.x-font,top+5.21f*font,.78f*font,playing);
    const float center_width = 2.f * half - font * .4f;
    CupCenteredText(draw, center, top, .92f * font, center_width, "2027 超级对抗赛");
    const float clock_left = ClockFace(draw, center, top+.92f*font, 1.65f*font,
                                      2.f*half-font, time.c_str(), stale || paused);
    luojiamaster::brand::DrawHudMarkInGap(draw, center - half + .3f * font,
            clock_left - .25f*font, top + 1.72f * font, font);
    PhaseLabel(draw, center, top + 2.65f * font, font, center_width, phase.c_str(), game, stale);

    std::string round = "局数待定";
    if (game && game->has_current_round()) {
        round = "第 " + std::to_string(game->current_round());
        if (game->has_total_rounds()) round += "/" + std::to_string(game->total_rounds());
        round += " 局";
    }
    const auto red = !stale && game && game->has_red_score() ? std::to_string(game->red_score()) : "等待";
    const auto blue = !stale && game && game->has_blue_score() ? std::to_string(game->blue_score()) : "等待";
    const auto score = round + " · 比分 " + red + " : " + blue;
    CupCenteredText(draw, center, top + 3.80f * font, .88f * font, center_width, score.c_str());

    const auto own_blue = RoboGo::app::BlueIdentity2027(state.robot_static_status);
    const auto role = own_blue ? state.robot_static_status->robot_id() % 100u : 0u;
    const char *seat = role == 1 ? "重装 1" : role == 3 ? "步兵 3" : role == 4 ? "步兵 4" : nullptr;
    std::string identity = local_trial ? "本地测试" : state.loopback_source ? "本机联调" : "正式";
    if (seat) identity.append(*own_blue ? " · 蓝方" : " · 红方").append(seat);
    else identity += " · 身份待确认";
    CupCenteredText(draw, center, top + 4.89f * font, .86f * font, center_width, identity.c_str());
}
} // namespace

ImVec2 DrawCommanderScores(ImDrawList* draw, ImVec2 at, float width, float font, const GameStatus* game,
                           const State* state, bool blue) {
    if (width <= 0.f) return {};
    // Games won are absolute. In-round totals are relative to the selected commander side.
    if (state && RoboGo::app::MatchClockFreshness(*state, std::chrono::steady_clock::now()) ==
                 RoboGo::app::MatchReception::Stale) game = nullptr;
    const auto cp = [state,blue](bool for_blue) {
        if (state) {
            const auto value = RoboGo::app::ControlForTeam2027(blue, *state, for_blue);
            if (value) return std::to_string(*value);
        }
        return std::string("等待");
    };
    const auto red = game && game->has_red_score() ? std::to_string(game->red_score()) : "等待";
    const auto blue_games = game && game->has_blue_score() ? std::to_string(game->blue_score()) : "等待";
    float x = 0.f, y = 0.f, used = 0.f;
    const auto pair = [&](const char* title, const std::string& r, const std::string& b, bool control) {
        auto* face = ImGui::GetFont();
        const auto size = [&](const char* text) { return face->CalcTextSizeA(font,FLT_MAX,0.f,text).x; };
        const auto red_text = "红 " + r, blue_text = "蓝 " + b;
        const float gap = font*.55f, first = size(title)+gap, second = first+size(red_text.c_str())+gap;
        const float total = second+size(blue_text.c_str());
        if (x + total > width && x > 0.f) { x = 0.f; y += font*1.35f; }
        const float scale = std::min(1.f,width/total);
        const ImVec2 pos{at.x+x,at.y+y};
        draw->AddText(face,font*scale,pos,IM_COL32(207,221,227,255),title);
        draw->AddText(face,font*scale,{pos.x+first*scale,pos.y},IM_COL32(255,154,144,255),red_text.c_str());
        draw->AddText(face,font*scale,{pos.x+second*scale,pos.y},IM_COL32(124,204,255,255),blue_text.c_str());
        if (state && control) {
            const float bottom = pos.y + font*scale;
            ControlHighlight(draw, *state, blue, false, pos.x+first*scale, pos.x+(second-gap)*scale, bottom, font*scale);
            ControlHighlight(draw, *state, blue, true, pos.x+second*scale, pos.x+total*scale, bottom, font*scale);
        }
        used = std::max(used,x+total*scale);
        x += total*scale + font*1.6f;
    };
    pair("大比分",red,blue_games,false);
    pair("本局累计控制度",cp(false),cp(true),true);
    return {used, y+font};
}

void ShowHeaderPanel(const State &state, bool local_trial) {
    ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings;
    if (!ImGui::Begin("HeaderWindow", nullptr, window_flags)) {
        ImGui::End();
        return;
    }
    DrawCupHeader(state, local_trial);
    ImGui::End();
}
