#pragma once
#include "main_window.h"
#include "panel/cup_map_replay.h"

std::pair<ImVec2,ImVec2> LegacyMapFieldUV(const ImVec2& size);
void DrawCupReplayMini(CupMapReplay& local_replay, const ImRect& field, bool cup_2027,
                       ImDrawList* draw = nullptr, float panel_font = 0.f,
                       luojiamaster::SeatFocus* focus = nullptr, std::optional<ImVec2> pick = {});

MainWindowActions ShowCupExpandedMap(const State& state, ImTextureRef texture, ImVec2 texture_size, bool cup_2027, bool blue,
                                     CupMapReplay* local_replay, const TeammateViewState* recordings,
                                     luojiamaster::PingUi* pings=nullptr);
