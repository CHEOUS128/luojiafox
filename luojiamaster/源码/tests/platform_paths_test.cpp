#include "platform/platform_util.h"
#include "platform/linux_power.h"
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
    // Use fixtures only. A desktop without a battery must not show a low-power alert.
    char tmp[] = "/tmp/luojia-power-XXXXXX";
    if (!mkdtemp(tmp)) return 5;
    const fs::path root(tmp);
    using RoboGo::platform::SystemBatteries;
    if (!SystemBatteries(root).empty()) return 6;
    const auto add = [&](const char* name, const char* fields) {
        const auto path = root / name;
        fs::create_directory(path);
        auto file = OpenUtf8Output(PathToUtf8(path / "uevent"));
        file << "POWER_SUPPLY_TYPE=Battery\n" << fields;
        file.close();
        return file.good();
    };
    if (!add("鼠标", "POWER_SUPPLY_SCOPE=Device\nPOWER_SUPPLY_CAPACITY=1\n") ||
        !add("空槽", "POWER_SUPPLY_PRESENT=0\nPOWER_SUPPLY_CAPACITY=0\n") ||
        !add("无数据", "POWER_SUPPLY_CAPACITY=4x\n") ||
        !add("越界", "POWER_SUPPLY_CAPACITY=101\n") ||
        !add("电池 A", "POWER_SUPPLY_STATUS=Discharging\nPOWER_SUPPLY_CAPACITY=0\n")) return 7;
    auto batteries = SystemBatteries(root);
    fs::remove_all(root);
    if (batteries.size() != 1 || batteries[0].percent != 0 || !batteries[0].discharging ||
        batteries[0].charging || !SystemBatteries(root).empty()) return 8;
    std::cout << "desktop resources, XDG paths, UTF-8 and Linux system battery filtering OK\n";
    return 0;
}
