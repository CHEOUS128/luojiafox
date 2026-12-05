#include "app/ul_preview.h"
#include "app/ul_drawing.h"
#include "panel/brand_mark.h"
#include "platform/platform_backend.h"
#include <algorithm>

namespace RoboGo::app {
std::optional<SessionChoice> RunCompetitionLauncher(platform::PlatformBackend &backend) {
    using namespace ul_drawing;
    backend.EnableOfflineTestMode(true);
    backend.SetDesktopWindowKind(platform::DesktopWindowKind::EventPicker);
    if (!backend.Initialize()) throw std::runtime_error("赛事选择窗口初始化失败");
    struct Cleanup {
        platform::PlatformBackend &backend;
        bool active = true;
        ~Cleanup() { if (active) backend.Shutdown(); }
    } cleanup{backend};
    std::optional<Competition> competition;
    std::optional<SessionChoice> choice;
    while (!choice && backend.ProcessEvents()) {
        if (!backend.BeginFrame()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
            continue;
        }
        const auto *vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.073f,.105f,.118f,1));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.16f,.22f,.24f,1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.21f,.31f,.32f,1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(.17f,.26f,.27f,1));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16,16));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12,9));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.f);
        ImGui::Begin("选择赛事###competition-home", nullptr, ImGuiWindowFlags_NoTitleBar |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
        const float avail = ImGui::GetContentRegionAvail().x;
        const float width = std::min(560.f, avail);
        const float indent = std::max(1.f, (avail-width)*.5f);
        ImGui::Indent(indent);
        Gap(std::clamp(vp->WorkSize.y*.09f, 4.f, 78.f));
        luojiamaster::brand::Masthead(!competition);
        Gap(competition ? 6.f : 12.f);
        Title(competition ? CompetitionName(*competition) : "选择赛事", std::clamp(width*.05f,20.f,30.f));
        Gap(14);
        if (!competition) {
            for (Competition event : {Competition::Ul2027, Competition::Uc2027}) {
                if (Button(CompetitionName(event), event == Competition::Ul2027, width)) competition = event;
                Gap(4);
            }
        } else {
            if (Button("正式登录", true, width)) choice = SessionChoice{*competition, false};
            ImGui::TextDisabled("接收比赛画面和赛况（只读）");
            Gap(9);
            if (Button("本地测试 · 实车实录", false, width)) choice = SessionChoice{*competition, true};
            ImGui::TextDisabled("选择岗位后播放本车及队友的实车录像");
            Gap(13);
            if (Button("返回选择赛事")) competition.reset();
        }
        ImGui::Unindent(indent);
        ImGui::End();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(4);
        ImGui::Render();
        (void)backend.RenderFrame(ImGui::GetDrawData());
    }
    const auto timeouts = backend.GetRenderDiagnostics().wait_timeouts;
    backend.Shutdown();
    cleanup.active = false;
    if (choice) {
        if (backend.GetRenderDiagnostics().wait_timeouts != timeouts)
            throw std::runtime_error("显卡尚未完成回收，请重启客户端");
#ifdef _WIN32
        // Deliberate destruction of the launcher HWND posts WM_QUIT to this thread.
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE)) {}
#endif
    }
    return choice;
}

} // namespace RoboGo::app
