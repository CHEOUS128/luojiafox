#pragma once

namespace RoboGo::arena {

// Canonical map position, normalized left-to-right and top-to-bottom.
struct ReplayMarker {
    int team;
    int number;
    float u, v;
    int age_seconds;
    float floor_y{}; // local model surface, absent from the 2D match packet
    unsigned special{}; // 2027 §2.2.19: 1 marked, 2 marked with positioning module offline
    const char* SpecialLabel() const {
        return special == 2 ? " · 定位离线" : special == 1 ? " · 标记" : "";
    }
};

} // namespace RoboGo::arena
