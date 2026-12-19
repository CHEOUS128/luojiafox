#ifndef _WIN32
#include "platform/platform_backend.h"
#include "app/imgui_setup.h"
#include "arena/arena_view.h"
#include <GL/glext.h>

namespace RoboGo::platform {
namespace {

struct Bounds { int x{}, y{}, w{}, h{}; };
struct Screen {
    GLFWmonitor* handle;
    std::string id;
    Bounds bounds;
};
std::vector<Screen> Screens() {
    int count{};
    auto monitors=glfwGetMonitors(&count);
    std::map<std::string,int> occurrences;
    std::vector<Screen> screens;
    for (int i=0;i<count;++i) {
        const auto mode=glfwGetVideoMode(monitors[i]);
        if (!mode) continue;
        int x{},y{};
        glfwGetMonitorPos(monitors[i],&x,&y);
        // Cloned X11 outputs share one desktop origin. Never put the desk over the match.
        if (std::any_of(screens.begin(),screens.end(),[x,y](const Screen& s) {
                return s.bounds.x==x && s.bounds.y==y;
            })) continue;
        const char* name=glfwGetMonitorName(monitors[i]);
        std::string id=name ? name : "显示器";
        const int n=++occurrences[id];
        if (n>1) id+=" #"+std::to_string(n);
        screens.push_back({monitors[i],id,{x,y,mode->width,mode->height}});
    }
    return screens;
}
Bounds Placement(GLFWwindow* window) {
    Bounds b;
    glfwGetWindowPos(window,&b.x,&b.y);
    glfwGetWindowSize(window,&b.w,&b.h);
    return b;
}
GLFWmonitor* ScreenOf(GLFWwindow* window,const std::vector<Screen>& screens) {
    if (auto* monitor=glfwGetWindowMonitor(window)) return monitor;
    auto b=Placement(window);
    int best=-1;
    GLFWmonitor* nearest=glfwGetPrimaryMonitor();
    for (const auto& s:screens) {
        const auto r=s.bounds;
        const int area=std::max(0,std::min(b.x+b.w,r.x+r.w)-std::max(b.x,r.x))*
                       std::max(0,std::min(b.y+b.h,r.y+r.h)-std::max(b.y,r.y));
        if (area>best) { best=area; nearest=s.handle; }
    }
    return nearest;
}
Bounds WindowOn(const Bounds& monitor, Bounds b) {
    b.w=std::clamp(b.w,1,monitor.w);
    b.h=std::clamp(b.h,1,monitor.h);
    b.x=std::clamp(b.x,monitor.x,monitor.x+monitor.w-b.w);
    b.y=std::clamp(b.y,monitor.y,monitor.y+monitor.h-b.h);
    return b;
}
struct Texture { GLuint id{}; int width{},height{}; };

class LinuxPlatformBackend final : public PlatformBackend {
public:
    const char* application_name() const override { return "luojiamaster-linux"; }
    void SetDesktopWindowKind(DesktopWindowKind kind) override { kind_=kind; }
    void RequestBenchmarkMonitor(bool enabled) override { select_1080_=enabled; }
    void EnableOfflineTestMode(bool enabled) override { test_mode_=enabled; }

    bool Initialize() override {
        glfwSetErrorCallback([](int code,const char* message){ SPDLOG_ERROR("GLFW {} {}",code,message); });
        if (!glfwInit()) return false;
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
        glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_AUTO_ICONIFY,GLFW_FALSE);
        const auto screens=Screens();
        if (screens.empty()) { glfwTerminate(); return false; }
        const auto &initial=screens.front().bounds;
        window_=glfwCreateWindow(std::min(1280,initial.w),std::min(800,initial.h),"luojiamaster",nullptr,nullptr);
        if (!window_) { glfwTerminate(); return false; }
        if (select_1080_) {
            for (const auto& s:screens) if (s.bounds.w==1920 && s.bounds.h==1080) {
                glfwSetWindowPos(window_,s.bounds.x+24,s.bounds.y+24); break;
            }
        }
        glfwMakeContextCurrent(window_);
        glfwSwapInterval(1);
        glfwSetWindowUserPointer(window_,this);
        float scale=1.f,sy=1.f;
        glfwGetWindowContentScale(window_,&scale,&sy);
        app::InitializeCommonImGui(scale);
        const bool glfw_ready=ImGui_ImplGlfw_InitForOpenGL(window_,true);
        if (!glfw_ready || !ImGui_ImplOpenGL3_Init("#version 330 core")) {
            if (glfw_ready) ImGui_ImplGlfw_Shutdown();
            ImGui::DestroyContext();
            glfwDestroyWindow(window_); window_=nullptr; glfwTerminate(); return false;
        }
        // F11 belongs to the desktop window, including release and repeat.
        imgui_key_callback_=glfwSetKeyCallback(window_,[](GLFWwindow* w,int key,int scancode,int action,int mods){
            auto* self=static_cast<LinuxPlatformBackend*>(glfwGetWindowUserPointer(w));
            if (key==GLFW_KEY_F11 && self->kind_!=DesktopWindowKind::EventPicker) {
                if (action==GLFW_PRESS) self->ToggleFullscreen();
                return;
            }
            // A preview can be under the mouse while the main window still has keyboard
            // focus. Ignore new display shortcuts there, but always forward key releases.
            if (action!=GLFW_RELEASE && self->display_shortcuts_ && self->desk_ &&
                (key==GLFW_KEY_H || key==GLFW_KEY_I || key==GLFW_KEY_K || key==GLFW_KEY_L ||
                 (key==GLFW_KEY_M && self->map_key_)) && self->AuxOwnsFocus()) return;
            if (self->imgui_key_callback_) self->imgui_key_callback_(w,key,scancode,action,mods);
        });
        glGetIntegerv(GL_MAX_TEXTURE_SIZE,&max_texture_size_);
        SPDLOG_INFO("Linux renderer: {} / {}",reinterpret_cast<const char*>(glGetString(GL_RENDERER)),
                    reinterpret_cast<const char*>(glGetString(GL_VERSION)));
        app::LoadEmbeddedImGuiFont();
        return true;
    }
    void Shutdown() override {
        if (!window_) return;
        CloseAuxDisplay();
        glfwMakeContextCurrent(window_);
        arena::ReleaseLinuxArena();
        for (auto& t:textures_) { glDeleteTextures(1,&t.id); t={}; }
        ImGui_ImplOpenGL3_Shutdown();
        glfwSetKeyCallback(window_,imgui_key_callback_);
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        glfwDestroyWindow(window_);
        window_=nullptr;
        glfwTerminate();
    }
    bool ProcessEvents() override {
        glfwPollEvents();
        if (desk_ && glfwWindowShouldClose(desk_)) CloseAuxDisplay();
        if (desk_ && status_.preview) {
            // Keep the single-screen preview above the match, not above other applications.
            const bool floating=IsMainWindowFocused() || glfwGetWindowAttrib(desk_,GLFW_FOCUSED);
            if (floating!=static_cast<bool>(glfwGetWindowAttrib(desk_,GLFW_FLOATING)))
                glfwSetWindowAttrib(desk_,GLFW_FLOATING,floating ? GLFW_TRUE : GLFW_FALSE);
        }
        if (desk_ && !status_.preview) {
            const auto screens=Screens();
            auto live=[&](GLFWmonitor* m){return std::any_of(screens.begin(),screens.end(),
                [m](const Screen& s){return s.handle==m;});};
            if (!live(front_monitor_) || !live(desk_monitor_)) {
                CloseAuxDisplay();
                if (!screens.empty()) MoveMain(screens.front());
                status_.message="显示器已断开，已回到单屏";
            }
        }
        return !glfwWindowShouldClose(window_);
    }
    bool BeginFrame() override {
        if (glfwGetWindowAttrib(window_,GLFW_ICONIFIED)) {
            glfwWaitEventsTimeout(.02); return false;
        }
        glfwMakeContextCurrent(window_);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        return true;
    }
    bool RenderFrame(ImDrawData* data) override {
        int w{},h{};
        glfwGetFramebufferSize(window_,&w,&h);
        if (w<1 || h<1) { desk_data_=nullptr; return false; }
        Paint(data,w,h);
        glfwSwapBuffers(window_);
        if (desk_ && desk_data_) {
            // A shared video/font texture may still be in the other context's command queue.
            const GLsync main_done=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
            glFlush();
            glfwMakeContextCurrent(desk_);
            glWaitSync(main_done,0,GL_TIMEOUT_IGNORED); glDeleteSync(main_done);
            int dw{},dh{}; glfwGetFramebufferSize(desk_,&dw,&dh);
            if (dw>0 && dh>0 && desk_data_->DisplaySize.x>0 && desk_data_->DisplaySize.y>0) {
                desk_data_->FramebufferScale={dw/desk_data_->DisplaySize.x,dh/desk_data_->DisplaySize.y};
                Paint(desk_data_,dw,dh);
                glfwSwapBuffers(desk_);
                ++status_.present_count;
                status_.last_frame_id=desk_frame_;
            }
            const GLsync desk_done=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
            glFlush();
            glfwMakeContextCurrent(window_);
            glWaitSync(desk_done,0,GL_TIMEOUT_IGNORED); glDeleteSync(desk_done);
        }
        desk_data_=nullptr; ++diagnostics_.frames_submitted;
        return true;
    }

    void SetGameInputCapture(bool enabled) override {
        if (window_ && captured_!=enabled) {
            glfwSetInputMode(window_,GLFW_CURSOR,enabled?GLFW_CURSOR_DISABLED:GLFW_CURSOR_NORMAL);
            captured_=enabled;
        }
    }
    bool IsFullscreen() const override { return window_ && glfwGetWindowMonitor(window_); }
    bool IsMainWindowFocused() const override { return window_ && glfwGetWindowAttrib(window_,GLFW_FOCUSED); }
    int PointerDisplay() const override {
        if (!desk_ || (!IsMainWindowFocused() && !glfwGetWindowAttrib(desk_,GLFW_FOCUSED))) return 0;
        if (glfwGetWindowAttrib(desk_,GLFW_HOVERED)) return 2;
        return glfwGetWindowAttrib(window_,GLFW_HOVERED) ? 1 : 0;
    }
    bool AuxOwnsFocus() const override {
        return desk_ && (glfwGetWindowAttrib(desk_,GLFW_FOCUSED) ||
            (IsMainWindowFocused() && glfwGetWindowAttrib(desk_,GLFW_HOVERED)));
    }
    void SetMatchDisplayShortcuts(bool enabled,bool map_key) override {
        display_shortcuts_=enabled && ImGui::GetCurrentContext() && !ImGui::GetIO().WantTextInput;
        map_key_=map_key;
    }
    RenderDiagnostics GetRenderDiagnostics() const override { return diagnostics_; }
    void RequestTestWindowAction(int a) override {
        if (!test_mode_ || !window_) return;
        if (a==1) glfwMaximizeWindow(window_); else if (a==2) glfwIconifyWindow(window_); else glfwRestoreWindow(window_);
    }
    std::vector<AuxMonitor> AuxMonitors() const override {
        const auto screens=Screens(); const auto here=ScreenOf(window_,screens);
        std::vector<AuxMonitor> result;
        for (const auto& s:screens) result.push_back({s.id,s.id+"  "+std::to_string(s.bounds.w)+"×"+
                                                      std::to_string(s.bounds.h),s.handle==here});
        return result;
    }
    bool OpenAuxDisplay(const std::string& id,bool preview) override {
        const auto screens=Screens();
        const auto here=ScreenOf(window_,screens);
        const Screen* front=nullptr;
        const Screen* side=nullptr;
        for (const auto& s:screens) if (preview ? s.handle==here : s.id==id) front=&s;
        if (!front || (!preview && screens.size()<2)) {
            status_.message="未找到两块屏，请在 Ubuntu 显示设置里选择扩展显示"; return false;
        }
        if (preview) side=front;
        else {
            for (const auto& s:screens) if (s.handle!=front->handle) {
                if (!side || s.handle==here || s.handle==desk_monitor_) side=&s;
            }
        }
        if (!side) return false;
        if (!desk_) {
            glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
            glfwWindowHint(GLFW_FOCUS_ON_SHOW,GLFW_FALSE);
            desk_=glfwCreateWindow(720,440,"luojiamaster · 桌边信息屏",nullptr,window_);
            glfwWindowHint(GLFW_VISIBLE,GLFW_TRUE);
            if (!desk_) { status_.message="桌边窗口创建失败"; return false; }
            glfwSetWindowUserPointer(desk_,this);
            glfwSetWindowFocusCallback(desk_,[](GLFWwindow* win,int focused){
                // GLFW synthesizes mouse releases on focus loss. They must not place a ping.
                if (!focused) static_cast<LinuxPlatformBackend*>(glfwGetWindowUserPointer(win))->desk_tap_={};
            });
            glfwSetKeyCallback(desk_,[](GLFWwindow* win,int key,int,int action,int){
                if (key==GLFW_KEY_ESCAPE && action==GLFW_PRESS)
                    static_cast<LinuxPlatformBackend*>(glfwGetWindowUserPointer(win))->desk_cancel_=true;
            });
            glfwSetCursorPosCallback(desk_,[](GLFWwindow* win,double x,double y){
                static_cast<LinuxPlatformBackend*>(glfwGetWindowUserPointer(win))->desk_tap_.Move(x,y);
            });
            glfwSetMouseButtonCallback(desk_,[](GLFWwindow* win,int button,int action,int){
                if (button!=GLFW_MOUSE_BUTTON_LEFT) return;
                auto* self=static_cast<LinuxPlatformBackend*>(glfwGetWindowUserPointer(win));
                double x{},y{}; glfwGetCursorPos(win,&x,&y);
                if (action==GLFW_PRESS) self->desk_tap_.Begin(x,y);
                if (action==GLFW_RELEASE && self->desk_tap_.End(x,y)) {
                    const auto size=self->AuxDisplaySize();
                    if (x>=0 && y>=0 && x<size.x && y<size.y)
                        self->click_=ImVec2(static_cast<float>(x),static_cast<float>(y));
                }
            });
            glfwMakeContextCurrent(desk_); glfwSwapInterval(0); glfwMakeContextCurrent(window_);
        }
        const Bounds b=side->bounds;
        int w=b.w,h=b.h,x=b.x,y=b.y;
        if (preview) {
            Bounds area{};
            glfwGetMonitorWorkarea(side->handle,&area.x,&area.y,&area.w,&area.h);
            if (area.w<1 || area.h<1) area=b;
            w=std::clamp(area.w*2/5,std::min(300,area.w),std::min(900,area.w));
            h=std::clamp(w*9/16,1,area.h);
            x=area.x+std::max(0,area.w-w-16);
            y=area.y+std::min(48,area.h-h); // leave room for the draggable title bar
        }
        glfwSetWindowAttrib(desk_,GLFW_FLOATING,preview?GLFW_TRUE:GLFW_FALSE);
        glfwSetWindowAttrib(desk_,GLFW_DECORATED,preview?GLFW_TRUE:GLFW_FALSE);
        glfwSetWindowSize(desk_,w,h); glfwSetWindowPos(desk_,x,y);
        if (!preview && front->handle!=here) MoveMain(*front);
        glfwShowWindow(desk_);
        front_monitor_=front->handle; desk_monitor_=side->handle; desk_id_=side->id;
        status_={true,preview,front->id,{}};
        click_.reset(); desk_tap_={}; desk_cancel_=false;
        return true;
    }
    void CloseAuxDisplay() override {
        if (desk_) { glfwMakeContextCurrent(window_); glfwDestroyWindow(desk_); desk_=nullptr; }
        front_monitor_=desk_monitor_=nullptr; desk_data_=nullptr;
        status_={}; click_.reset(); desk_tap_={}; desk_cancel_=false;
    }
    bool SwapAuxMonitors() override { return desk_ && !status_.preview && OpenAuxDisplay(desk_id_,false); }
    AuxDisplayStatus GetAuxDisplayStatus() const override { return status_; }
    ImVec2 AuxDisplaySize() const override {
        if (!desk_ || glfwGetWindowAttrib(desk_,GLFW_ICONIFIED)) return {};
        int w{},h{}; glfwGetWindowSize(desk_,&w,&h);
        return {static_cast<float>(w),static_cast<float>(h)};
    }
    std::optional<ImVec2> TakeAuxClick() override { return std::exchange(click_,std::nullopt); }
    bool TakeAuxCancel() override { return std::exchange(desk_cancel_,false); }
    void SetAuxDrawData(ImDrawData* data,std::uint64_t id) override { desk_data_=data; desk_frame_=id; }
    bool UploadTexture(app::TextureSlot slot,const app::VideoFrame& frame) override {
        return Upload(slot,frame.Pixels(),frame.ByteSize(),frame.width,frame.height,frame.RowPitch());
    }
    bool UploadTexture(app::TextureSlot slot,const resource::DecodedImage& image) override {
        return Upload(slot,image.pixels.data(),image.pixels.size(),image.width,image.height,
                      image.width>0 ? static_cast<size_t>(image.width)*4 : 0);
    }
    app::TextureView GetTextureView(app::TextureSlot slot) const override {
        const auto& t=textures_.at(static_cast<size_t>(slot));
        return {ImTextureRef(static_cast<ImTextureID>(t.id)),{static_cast<float>(t.width),static_cast<float>(t.height)}};
    }

private:
    static void Paint(ImDrawData* data,int w,int h) {
        glBindFramebuffer(GL_FRAMEBUFFER,0); glViewport(0,0,w,h);
        glDisable(GL_SCISSOR_TEST); glClearColor(.035f,.044f,.055f,1.f); glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(data);
    }
    void ToggleFullscreen() {
        const auto screens=Screens(); const auto here=ScreenOf(window_,screens);
        for (const auto& s:screens) if (s.handle==here) {
            if (IsFullscreen()) {
                const auto p=WindowOn(s.bounds,restore_);
                glfwSetWindowMonitor(window_,nullptr,p.x,p.y,p.w,p.h,GLFW_DONT_CARE);
                if (restore_maximized_) glfwMaximizeWindow(window_);
            } else {
                restore_maximized_=glfwGetWindowAttrib(window_,GLFW_MAXIMIZED);
                if (restore_maximized_) glfwRestoreWindow(window_);
                restore_=Placement(window_);
                glfwSetWindowMonitor(window_,here,0,0,s.bounds.w,s.bounds.h,GLFW_DONT_CARE);
            }
            break;
        }
    }
    void MoveMain(const Screen& dest) {
        if (IsFullscreen()) {
            restore_=WindowOn(dest.bounds,restore_);
            glfwSetWindowMonitor(window_,dest.handle,0,0,dest.bounds.w,dest.bounds.h,GLFW_DONT_CARE);
        } else {
            bool maximized=glfwGetWindowAttrib(window_,GLFW_MAXIMIZED);
            if (maximized) glfwRestoreWindow(window_);
            const auto p=WindowOn(dest.bounds,Placement(window_));
            glfwSetWindowSize(window_,p.w,p.h); glfwSetWindowPos(window_,p.x,p.y);
            if (maximized) glfwMaximizeWindow(window_);
        }
    }
    bool Upload(app::TextureSlot slot,const void* pixels,size_t bytes,int w,int h,size_t pitch) {
        if (!pixels || w<1 || h<1 || w>max_texture_size_ || h>max_texture_size_ || pitch%4 ||
            pitch<static_cast<size_t>(w)*4 || pitch/4>static_cast<size_t>(std::numeric_limits<GLint>::max()) ||
            bytes<static_cast<size_t>(w)*4 || (h>1 && pitch>(bytes-static_cast<size_t>(w)*4)/(h-1))) {
            ++diagnostics_.upload_failures; return false;
        }
        auto& t=textures_.at(static_cast<size_t>(slot));
        const bool resize=t.width!=w || t.height!=h;
        GLuint id=t.id;
        if (resize) glGenTextures(1,&id);
        glBindTexture(GL_TEXTURE_2D,id);
        if (resize) {
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        }
        glPixelStorei(GL_UNPACK_ROW_LENGTH,static_cast<GLint>(pitch/4));
        if (resize) glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        else glTexSubImage2D(GL_TEXTURE_2D,0,0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        const GLenum err=glGetError();
        if (err!=GL_NO_ERROR) {
            if (resize) glDeleteTextures(1,&id);
            SPDLOG_WARN("显示纹理上传失败 {}x{} GL={}",w,h,err);
            ++diagnostics_.upload_failures; return false;
        }
        if (resize) {
            glDeleteTextures(1,&t.id); t={id,w,h}; ++diagnostics_.resource_creations;
        }
        ++diagnostics_.uploads_succeeded; return true;
    }

    GLFWwindow *window_{}, *desk_{};
    GLFWkeyfun imgui_key_callback_{};
    GLFWmonitor *front_monitor_{}, *desk_monitor_{};
    std::string desk_id_;
    AuxDisplayStatus status_;
    std::optional<ImVec2> click_;
    ImDrawData* desk_data_{};
    std::uint64_t desk_frame_{};
    AuxTap desk_tap_;
    bool desk_cancel_{};
    bool display_shortcuts_{},map_key_{};
    bool captured_{},select_1080_{},test_mode_{},restore_maximized_{};
    Bounds restore_{};
    DesktopWindowKind kind_=DesktopWindowKind::Classic;
    int max_texture_size_{};
    RenderDiagnostics diagnostics_;
    std::array<Texture,static_cast<size_t>(app::TextureSlot::UcCommanderFlat)+1> textures_{};
};
}
std::unique_ptr<PlatformBackend> CreatePlatformBackend() { return std::make_unique<LinuxPlatformBackend>(); }
} // namespace RoboGo::platform
#endif
