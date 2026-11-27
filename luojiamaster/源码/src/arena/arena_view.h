#pragma once
#include "imgui.h"
#include "arena/replay_marker.h"
#include <array>
#include <vector>

namespace RoboGo::app { struct CupZones; }
namespace RoboGo::arena {
enum class Mode { Flat, Light, Detailed, Unavailable };
// Local recording cards use the same screen coordinates as the sample pieces.
struct ReplayPin {
    ImVec2 screen{};
    bool has_position{}, inside{};
    int age_seconds{};
};
struct ReplayLabelBox {
    ImVec2 lo{}, hi{}; // final nameplate after label avoidance
    ImVec2 piece_lo{}, piece_hi{};
};
struct ReplayCanvas {
    ImVec2 lo{}, hi{};
    std::array<ReplayPin,3> pins{}; // seats 1, 3, 4
    std::array<ReplayLabelBox,12> labels{}; // eight vehicle labels and four public score sites
    int label_count{};
    bool map_dragging{};
};
struct MapCue { float u, v; const char* label; };
Mode Draw(const ImVec2& size, Mode requested, ImTextureID flat, double benchmark_seconds = -1,
          const std::vector<ReplayMarker>& markers = {}, ReplayCanvas* canvas = nullptr,
          int replay_team = 0, bool pointer_on_card = false, const MapCue* cue = nullptr, const app::CupZones* zones = nullptr);
void ResetCamera();
const char* Status();
}
