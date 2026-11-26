#pragma once

#include "platform/platform_backend.h"
#include <chrono>

namespace luojiamaster {

// Owned by one match session. The platform owns both windows and their textures.
struct DisplaySeats {
    RoboGo::platform::PlatformBackend &platform;
    std::chrono::steady_clock::time_point identify_until{};
    std::chrono::steady_clock::time_point refresh_after{};
    std::vector<RoboGo::platform::AuxMonitor> monitors;

    bool Identifying() const { return std::chrono::steady_clock::now() < identify_until; }

    void Controls() {
        if (ImGui::Button("双屏设置")) ImGui::OpenPopup("选择副屏");
        if (!ImGui::BeginPopup("选择副屏")) return;
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        auto status = platform.GetAuxDisplayStatus();
        const auto now = std::chrono::steady_clock::now();
        if (ImGui::IsWindowAppearing() || now >= refresh_after) {
            monitors = platform.AuxMonitors();
            refresh_after = now + std::chrono::seconds(1);
        }
        ImGui::TextUnformatted("把视频放在哪块屏上");
        ImGui::Separator();
        bool external = false;
        for (const auto &monitor : monitors) {
            if (monitor.main_window) continue;
            external = true;
            ImGui::PushID(monitor.id.c_str());
            if (ImGui::Selectable(monitor.label.c_str(), status.open && !status.preview && status.device == monitor.id))
                platform.OpenAuxDisplay(monitor.id, false);
            ImGui::PopID();
        }
        if (!external) ImGui::TextDisabled("当前只有一块可用屏幕");
        if (ImGui::Selectable("在本屏预览副窗", status.open && status.preview))
            platform.OpenAuxDisplay("", true);
        if (status.open) {
            if (ImGui::Selectable("识别主屏和副屏"))
                identify_until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            if (!status.preview && ImGui::Selectable("交换两块屏幕"))
                platform.SwapAuxMonitors();
            if (ImGui::Selectable("收回副窗")) platform.CloseAuxDisplay();
        }
        if (!status.message.empty()) ImGui::TextWrapped("%s", status.message.c_str());
        ImGui::EndPopup();
    }

    void DrawMainLabel() const {
        if (!Identifying()) return;
        const auto *vp = ImGui::GetMainViewport();
        auto *list = ImGui::GetForegroundDrawList();
        const float s = std::clamp(vp->Size.y / 12.f, 28.f, 96.f);
        const ImVec2 p(vp->Pos.x + 24, vp->Pos.y + 24);
        list->AddRectFilled(p, {p.x + s * 2.5f, p.y + s * 1.35f}, IM_COL32(14,30,37,235), 8.f);
        list->AddText(ImGui::GetFont(), s, {p.x + s*.25f, p.y + s*.15f}, IM_COL32_WHITE, "主屏");
    }
};

} // namespace luojiamaster
