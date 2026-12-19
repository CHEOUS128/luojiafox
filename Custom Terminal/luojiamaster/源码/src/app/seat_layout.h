#pragma once
#include "platform/platform_util.h"
#include "platform/aux_display.h"
#include <algorithm>
#include <vector>

namespace luojiamaster {

// One local profile for each UC role. A desktop preview is intentionally transient.
// Only an exact match for both physical panels may reopen a two-display session.
struct SeatLayout {
    bool split = false;
    bool panorama = false;
    bool compact = false;
    std::string front, side;

    bool Matches(const std::vector<RoboGo::platform::AuxMonitor>& monitors) const {
        return monitors.size()==2 && !front.empty() && !side.empty() && front!=side &&
            ((monitors[0].id==front && monitors[1].id==side) ||
             (monitors[1].id==front && monitors[0].id==side));
    }

    static std::string Path(bool commander) {
        using namespace RoboGo::platform_util;
#ifdef _WIN32
        auto dir=DefaultLogDirectory().parent_path();
#else
        auto dir=ConfigDirectory();
#endif
        return PathToUtf8(dir/(commander ? "uc2027-commander.layout" : "uc2027-heavy.layout"));
    }

    static SeatLayout Read(const std::string& path) {
        namespace util=RoboGo::platform_util;
        if (path.empty()) return {};
        std::error_code error;
        if (std::filesystem::file_size(util::PathFromUtf8(path),error)>4096 || error) return {};
        auto in=util::OpenBinaryInput(path);
        SeatLayout layout;
        std::string flags;
        if (!std::getline(in,flags) || flags.size()!=3 || flags.find_first_not_of("01")!=std::string::npos ||
            !std::getline(in,layout.front) || !std::getline(in,layout.side)) return {};
        layout.split=flags[0]=='1';
        layout.panorama=flags[1]=='1';
        layout.compact=flags[2]=='1';
        return layout;
    }
    bool Write(const std::string& path) const {
        namespace util=RoboGo::platform_util;
        if (path.empty()) return false;
        std::error_code error;
        std::filesystem::create_directories(util::PathFromUtf8(path).parent_path(),error);
        if (error) return false;
        auto out=util::OpenUtf8Output(path);
        out << split << panorama << compact << '\n' << front << '\n' << side << '\n';
        out.close();
        return out.good();
    }
};
} // namespace luojiamaster
