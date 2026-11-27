#pragma once

#include <cstdint>
#include <string>

namespace RoboGo::platform {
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
