#pragma once

#include "platform/platform_backend.h"
#include "app/seat_layout.h"
#include "app/match_access.h"
#include <chrono>

namespace luojiamaster {

// Owned by one match session. The platform owns both windows and their textures.
struct DisplaySeats {
    RoboGo::platform::PlatformBackend &platform;
    std::chrono::steady_clock::time_point identify_until{};
    std::chrono::steady_clock::time_point refresh_after{};
    std::vector<RoboGo::platform::AuxMonitor> monitors;
    SeatLayout layout;
    bool commander = false;
    bool pointer_hint = true;
    PointerPulse pulse;
    std::string profile, message;

    void Enter(bool is_commander) {
        commander = is_commander;
        message.clear();
        profile.clear();
        layout = {};
        try {
            profile = SeatLayout::Path(commander);
            layout = SeatLayout::Read(profile);
        } catch (const std::exception&) {
            message = "本机布局读取失败，使用默认布局";
        }
        if (layout.front.empty()) return;
        monitors = platform.AuxMonitors();
        if (!layout.Matches(monitors) || !platform.OpenAuxDisplay(layout.front,false))
            message = "显示器与上次不同，已使用单屏";
    }

    void Save() {
        message.clear();
        if (!layout.Write(profile)) message="布局保存失败，本局仍可用";
    }

    void RememberMonitors() {
        const auto status = platform.GetAuxDisplayStatus();
        if (status.preview) return;
        layout.front.clear();
        layout.side.clear();
        if (status.open && monitors.size()==2) {
            layout.front=status.device;
            layout.side=monitors[0].id==status.device ? monitors[1].id : monitors[0].id;
        }
        Save();
    }

    bool Identifying() const { return std::chrono::steady_clock::now() < identify_until; }

    void Controls() {
        if (ImGui::Button("双屏设置")) ImGui::OpenPopup("选择正面比赛屏");
        if (!ImGui::BeginPopup("选择正面比赛屏")) return;
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        auto status = platform.GetAuxDisplayStatus();
        const auto now = std::chrono::steady_clock::now();
        if (ImGui::IsWindowAppearing() || now >= refresh_after) {
            monitors = platform.AuxMonitors();
            refresh_after = now + std::chrono::seconds(1);
        }
        ImGui::TextUnformatted("正面比赛屏放在哪块显示器？");
        ImGui::TextDisabled("另一块显示器作为桌边信息屏");
        ImGui::Separator();
        if (monitors.size() >= 2) {
            for (const auto &monitor : monitors) {
                ImGui::PushID(monitor.id.c_str());
                const bool selected = status.open && !status.preview && status.device == monitor.id;
                std::string name = monitor.label;
                if (selected) name += "  · 正面比赛屏";
                else if (!status.open && monitor.main_window) name += "  · 当前窗口";
                if (ImGui::Selectable(name.c_str(), selected) && !selected &&
                    platform.OpenAuxDisplay(monitor.id, false)) RememberMonitors();
                ImGui::PopID();
            }
        } else ImGui::TextDisabled("当前只有一块可用屏幕");
        if (ImGui::Selectable("在本屏预览桌边信息窗", status.open && status.preview))
            platform.OpenAuxDisplay("", true);
        if (status.open) {
            if (ImGui::Selectable("识别两块屏幕"))
                identify_until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            if (!status.preview && ImGui::Selectable("交换两块屏幕") && platform.SwapAuxMonitors())
                RememberMonitors();
            if (ImGui::Selectable("回到单屏")) {
                platform.CloseAuxDisplay();
                if (!status.preview) RememberMonitors();
            }
        }
        ImGui::Separator();
        ImGui::TextDisabled("%s", commander ? "指挥手 · 双屏布局" : "重装 · 双屏布局");
        if (commander) {
            if (ImGui::Checkbox("全景地图，视频留在桌边", &layout.panorama)) Save();
        } else {
            if (ImGui::Checkbox("正面简洁，等级和经验放桌边", &layout.compact)) Save();
        }
        ImGui::Checkbox("鼠标跨屏时点亮屏幕边缘", &pointer_hint);
        if (ImGui::Button("恢复默认")) {
            pointer_hint = true;
            layout = {};
            platform.CloseAuxDisplay();
            Save();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("按岗位记住布局");
        if (!message.empty()) ImGui::TextUnformatted(message.c_str());
        if (!status.message.empty()) ImGui::TextWrapped("%s", status.message.c_str());
        ImGui::EndPopup();
    }

    void DrawMainLabel() const {
        if (!Identifying()) return;
        const auto *vp = ImGui::GetMainViewport();
        auto *list = ImGui::GetForegroundDrawList();
        const float s = std::clamp(vp->Size.y / 12.f, 28.f, 96.f);
        const ImVec2 p(vp->Pos.x + 24, vp->Pos.y + 24);
        list->AddRectFilled(p, {p.x + s * 5.5f, p.y + s * 1.35f}, IM_COL32(14,30,37,235), 8.f);
        list->AddText(ImGui::GetFont(), s, {p.x + s*.25f, p.y + s*.15f}, IM_COL32_WHITE, "正面比赛屏");
    }
};

} // namespace luojiamaster
