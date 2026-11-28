#pragma once

#include <cstdint>
#include <string>

namespace RoboGo::platform {
// A press that becomes a drag must not place a marker when the button is released.
struct AuxTap {
    double start_x{},start_y{};
    bool pressed{};
    void Begin(double x,double y) { start_x=x; start_y=y; pressed=true; }
    void Move(double x,double y) {
        const double dx=x-start_x,dy=y-start_y;
        if (dx*dx+dy*dy>25.) pressed=false;
    }
    bool End(double x,double y) {
        Move(x,y);
        const bool tap=pressed;
        pressed=false;
        return tap;
    }
};

struct AuxMonitor {
    std::string id;
    std::string label;
    bool main_window = false;
};

struct AuxDisplayStatus {
    bool open = false;
    bool preview = false;
    std::string device;
    std::string message;
    std::uint64_t present_count = 0;
    std::uint64_t last_frame_id = 0;
};
} // namespace RoboGo::platform
