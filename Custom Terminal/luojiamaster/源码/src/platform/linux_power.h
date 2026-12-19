#pragma once

#include "platform/platform_util.h"
#include <charconv>
#include <vector>

namespace RoboGo::platform {

struct SystemBattery {
    int percent;
    bool discharging;
    bool charging;
};

// Each uevent is one supply snapshot. Ignore mice, keyboards and empty battery bays.
inline std::vector<SystemBattery> SystemBatteries(
        const std::filesystem::path& root = "/sys/class/power_supply") {
    std::vector<SystemBattery> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        auto input = platform_util::OpenBinaryInput(platform_util::PathToUtf8(it->path() / "uevent"));
        bool battery = false, skip = false;
        SystemBattery current{-1, false, false};
        constexpr std::string_view capacity = "POWER_SUPPLY_CAPACITY=";
        for (std::string line; std::getline(input, line);) {
            if (line == "POWER_SUPPLY_TYPE=Battery") battery = true;
            if (line == "POWER_SUPPLY_PRESENT=0" || line == "POWER_SUPPLY_SCOPE=Device") skip = true;
            if (line == "POWER_SUPPLY_STATUS=Discharging") current.discharging = true;
            if (line == "POWER_SUPPLY_STATUS=Charging") current.charging = true;
            if (line.starts_with(capacity)) {
                const auto last = line.data() + line.size();
                auto result = std::from_chars(line.data() + capacity.size(), last, current.percent);
                if (result.ec != std::errc{} || result.ptr != last) skip = true;
            }
        }
        if (battery && !skip && !input.bad() && current.percent >= 0 && current.percent <= 100)
            out.push_back(current);
    }
    return out;
}

} // namespace RoboGo::platform
