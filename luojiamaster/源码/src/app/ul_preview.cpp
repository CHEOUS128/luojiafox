#include "app/ul_preview.h"
#include "app/ul_drawing.h"
#include "panel/brand_mark.h"
#include "platform/platform_backend.h"
#include <algorithm>

namespace RoboGo::app {
namespace {
// Keep the original keyboard navigation and use the entire row as one hit target.
bool ChoiceRow(const char* title, const char* sub, const char* badge, float width, bool primary) {
    const float em = ImGui::GetFontSize();
    if (width < em*19.f) return ul_drawing::Button(title,primary,width);
    const float h = std::clamp(em*4.2f,56.f,88.f);
    const auto a = ImGui::GetCursorScreenPos();
    const ImVec2 b{a.x+width,a.y+h};
    const bool clicked=ImGui::InvisibleButton(title,{width,h},ImGuiButtonFlags_EnableNav);
    const bool hot=ImGui::IsItemHovered() || ImGui::IsItemFocused();
    auto* d=ImGui::GetWindowDrawList();
    const auto accent=primary ? IM_COL32(104,231,211,255) : IM_COL32(255,179,109,255);
    d->AddRectFilled(a,b,hot ? IM_COL32(39,62,72,255) : IM_COL32(28,43,52,255),6.f);
    d->AddRect(a,b,hot ? accent : IM_COL32(58,79,86,255),6.f);
    d->AddLine({a.x+2.f,a.y+h*.27f},{a.x+2.f,b.y-h*.27f},accent,3.f);
    const float mark=std::min(em*1.46f,width*.052f);
    d->AddText(ImGui::GetFont(),mark,{a.x+em,a.y+(h-mark)*.5f},accent,badge);
    const float label_x=a.x+5.25f*em;
    const float font=std::min(em*1.16f,(b.x-label_x-2.f*em)/10.f);
    const float sub_size=std::min(em*.93f,(b.x-label_x-2.f*em)/std::max(1.f,ImGui::CalcTextSize(sub).x/em));
    d->AddText(ImGui::GetFont(),font,{label_x,a.y+h*.17f},IM_COL32_WHITE,title);
    d->AddText(ImGui::GetFont(),sub_size,{label_x,a.y+h*.59f},IM_COL32(180,200,206,255),sub);
    const float y=a.y+h*.5f, x=b.x-em*1.1f;
    d->AddLine({x-5.f,y-6.f},{x,y},accent,1.75f);
    d->AddLine({x,y},{x-5.f,y+6.f},accent,1.75f);
    return clicked;
}
} // namespace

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
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.049f,.082f,.106f,1));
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
        Gap(std::clamp((vp->WorkSize.y-365.f)*.32f, 3.f, 105.f));
        luojiamaster::brand::Masthead(!competition);
        Gap(competition ? 6.f : 12.f);
        Title(competition ? CompetitionName(*competition) : "选择赛事", std::clamp(width*.05f,20.f,30.f));
        Gap(14);
        if (!competition) {
            for (Competition event : {Competition::Ul2027, Competition::Uc2027}) {
                const bool league = event == Competition::Ul2027;
                if (ChoiceRow(CompetitionName(event), league ? "重装 1  ·  步兵 3" : "重装 1  ·  步兵 3 / 4  ·  指挥手",
                              league ? "3V3" : "7V7", width,league)) competition = event;
                Gap(4);
            }
        } else {
            if (ChoiceRow("正式登录", "连接官方端，接收比赛数据和视频", "接收", width,true))
                choice = SessionChoice{*competition, false};
            Gap(5);
            if (ChoiceRow("本地测试 · 实车实录", "使用内置录像和样例赛况", "体验", width,false))
                choice = SessionChoice{*competition, true};
            Gap(10);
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
