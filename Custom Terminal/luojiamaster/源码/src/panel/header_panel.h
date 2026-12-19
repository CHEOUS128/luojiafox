#pragma once

#include "main_window.h"

void ShowHeaderPanel(const State &state, bool local_trial);

// Shared by the main map and the status pane of the optional desk window.
ImVec2 DrawCommanderScores(ImDrawList* draw, ImVec2 at, float width, float font, const GameStatus* game,
                           const State* state, bool blue);

const char *GetGameResultName(uint32_t game_result);
std::string LeaguePhaseText(const GameStatus *game);
std::string CupPhaseText(const GameStatus *game);
std::string CupTimeText(const GameStatus *game);

bool ShowAllianceHeader(const State &state, bool local_trial, bool blue, bool heavy);
