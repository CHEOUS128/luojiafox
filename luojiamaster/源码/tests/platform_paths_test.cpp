#include "platform/platform_util.h"
#include <iostream>

int main() {
    using namespace RoboGo::platform_util;
    namespace fs = std::filesystem;
    const auto exe = fs::canonical("/proc/self/exe");
    fs::current_path("/");
    if (ExecutableDirectory() != exe.parent_path()) return 1;
    if (setenv("HOME", "/home/test", 1) || setenv("XDG_CONFIG_HOME", "relative", 1)
        || setenv("XDG_STATE_HOME", "/tmp/中文 日志", 1)) return 2;
    if (ConfigDirectory() != "/home/test/.config/luojiamaster") return 3;
    if (DefaultLogDirectory() != "/tmp/中文 日志/luojiamaster/logs") return 4;
    std::cout << "desktop resources, relative XDG fallback and UTF-8 log paths OK\n";
    return 0;
}
