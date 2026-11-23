#include "keyboard_mouse_state_manager.h"
#include "main_window.h"
#include "net/teammate_link.h"
#include "panel/cup_map_replay.h"
#include <cstdio>
#include <stdexcept>

namespace {
using Competition = RoboGo::app::Competition;
enum class Source { Formal, Recording, Venue };
enum class View { Driving, NoVideo, MissingPeer, Collapsed, Overview, Map };
enum Image { Main, Secondary, Field, Peer1, Peer2, Count };
using Pictures = std::array<std::vector<std::array<float,8>>, Count>;
constexpr ImTextureID first_texture = 501;
int scenario_count = 0;

void require(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}
bool equal_pixels(float a, float b) { return std::abs(a-b) < .01f; }
ImTextureRef texture(Image image) { return ImTextureRef(first_texture + image); }

// Read the geometry that ImGui would submit for our input textures. Labels and
// controls may differ with the source. Video placement, crop and orientation may not.
Pictures pictures() {
    Pictures result;
    for (const auto* list : ImGui::GetDrawData()->CmdLists) {
        for (const auto& cmd : list->CmdBuffer) {
            const ImTextureID id = cmd.GetTexID();
            if (id < first_texture || id >= first_texture+Count) continue;
            require(cmd.ElemCount == 6,"expected one image quad");
            const auto* index = list->IdxBuffer.Data + cmd.IdxOffset;
            const auto* vertices = list->VtxBuffer.Data + cmd.VtxOffset;
            const auto &a = vertices[index[0]], &b = vertices[index[2]];
            require(b.pos.x > a.pos.x && b.pos.y > a.pos.y,"empty image");
            result[id-first_texture].push_back({a.pos.x,a.pos.y,b.pos.x,b.pos.y,
                                               a.uv.x,a.uv.y,b.uv.x,b.uv.y});
        }
    }
    return result;
}

ImVec2 field_size(Competition event) {
    if (event == Competition::Ul2027) return {1060.f,723.f};
    if (event == Competition::Uc2027) return {903.f,499.f};
    return {1285.f,711.f};
}

Pictures render(Competition event, int seat, Source source, View view, const RoboGo::app::MatchSceneRoute& route) {
    const bool league = event == Competition::Ul2027;
    const bool local = source != Source::Formal;
    const bool ready = view != View::NoVideo;
    const bool venue = source == Source::Venue;
    State state{};
    state.competition = event;
    state.match_scene = venue;
    state.robot_static_status.emplace().set_robot_id(seat);
    // This in-process client gives both UI branches the same signed-in status.
    // It opens no socket, starts no platform backend and sends nothing to hardware.
    RoboGo::io::MqttClient session([](const auto&, const auto&){});
    session.set_client_id(std::to_string(seat));
    TeammateViewState peers;
    const auto ids = RoboGo::net::TeamSeatIds(event,seat);
    peers.count = static_cast<int>(ids.size());
    peers.collapsed = view == View::Collapsed;
    peers.take_main_screen = view == View::Overview;
    for (int i=0; i<peers.count; ++i) {
        auto& peer = peers.peers[i];
        peer.robot_id = ids[i];
        peer.label = RoboGo::net::TeamSeatName(event,ids[i]);
        peer.display_ready = peer.live = peer.peer_served = ready && !(view == View::MissingPeer && i == 0);
        peer.texture_ref = texture(i == 0 ? Peer1 : Peer2);
        peer.texture_size = {640,360};
    }
    CupMapReplay cup;
    cup.Reset(seat, CupMapReplay::Samples::Clock::now(), venue && !league ? &route : nullptr, local);
    // Repeated frames let windows that have just become visible finish auto-sizing.
    for (int i=0; i<3; ++i) {
        ImGui::NewFrame();
        ShowMainWindow(state,session,texture(Main),{1280,720},texture(Secondary),{640,360},
                       false,false,ready,ready,ready,false,texture(Field),field_size(event),
                       peers,local,false,view == View::Map,league ? nullptr : &cup);
        ImGui::Render();
    }
    return pictures();
}

void expect_counts(const Pictures& p, Competition event, View v) {
    const bool league = event == Competition::Ul2027;
    const bool map = v == View::Map;
    const bool own = v != View::Overview && v != View::NoVideo && (!map || league);
    require(p[Main].size() == own, "unexpected main video count");
    require(p[Secondary].size() == (own && !map), "unexpected secondary video count");
    require(p[Field].size() == (v != View::Overview), "missing or repeated field texture");
    const bool peers = v != View::NoVideo && v != View::Collapsed && (!map || !league);
    require(p[Peer1].size() == (peers && v != View::MissingPeer), "first peer missing or repeated");
    require(p[Peer2].size() == (peers && !league), "second peer missing or repeated");
}

void check_layout(const Pictures& p, Competition event, int seat, View view) {
    if (p[Field].empty()) return;
    const auto& field = p[Field].front();
    if (event != Competition::Uc2026) {
        const ImVec2 size = field_size(event);
        require(equal_pixels((field[2]-field[0])/(field[3]-field[1]), size.x/size.y), "distorted field");
        const float first = seat > 100 ? 1.f : 0.f;
        require(equal_pixels(field[4],first) && equal_pixels(field[5],first) && equal_pixels(field[6],1-first) &&
                equal_pixels(field[7],1-first), "incorrect map crop or team orientation");
    }
    if (event == Competition::Uc2027 && view == View::Driving) {
        const auto &a = p[Peer1].front(), &b = p[Peer2].front();
        require(equal_pixels(a[1],b[1]) && a[2] <= b[0] && a[3] <= field[1] &&
                a[0] > ImGui::GetIO().DisplaySize.x*.70f, "UC peer strip must sit above the minimap");
    }
}

void compare(const Pictures& formal, const Pictures& other, View view, bool league) {
    for (int image=Main; image<Count; ++image) {
        require(formal[image].size() == other[image].size(), "view count differs by data source");
        // On a cup map local positions can move the cards. Formal cards stay docked.
        if (view == View::Map && !league && image >= Peer1) continue;
        for (size_t n=0; n<formal[image].size(); ++n)
            for (size_t k=0; k<8; ++k)
                require(equal_pixels(formal[image][n][k], other[image][n][k]), "image geometry or crop differs by source");
    }
    ++scenario_count;
}

void check(Competition event, int seat, const RoboGo::app::MatchSceneRoute& route) {
    float small_width = 0;
    for (auto view : {View::Driving,View::NoVideo,View::MissingPeer,View::Collapsed,View::Overview,View::Map}) {
        const auto formal = render(event,seat,Source::Formal,view,route);
        expect_counts(formal,event,view);
        check_layout(formal,event,seat,view);
        if (view == View::Driving) small_width = formal[Field][0][2]-formal[Field][0][0];
        if (view == View::Map)
            require(formal[Field][0][2]-formal[Field][0][0] > small_width*2,"M did not enlarge the field");
        for (auto source : {Source::Recording, Source::Venue}) {
            if (source == Source::Venue && event == Competition::Uc2026) continue;
            const auto sample = render(event,seat,source,view,route);
            expect_counts(sample,event,view);
            check_layout(sample,event,seat,view);
            compare(formal,sample,view,event == Competition::Ul2027);
        }
    }
}
} // namespace

int main() {
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    int result = 0;
    try {
        require(io.Fonts->AddFontFromFileTTF("zcool.ttf",14.f) != nullptr,"client font missing");
        enter_game_mode();
        const auto route = RoboGo::app::MatchSceneRoute::FullMatch();
        for (auto screen : {ImVec2{1920,1080}, ImVec2{1366,768}}) {
            io.DisplaySize = screen;
            for (auto event : {Competition::Uc2026,Competition::Ul2027,Competition::Uc2027}) {
                for (int seat : {3,103}) {
                    try { check(event,seat,route); }
                    catch (...) {
                        std::fprintf(stderr,"event=%d seat=%d screen=%.0fx%.0f: ",int(event),seat,screen.x,screen.y);
                        throw;
                    }
                }
            }
        }
        std::printf("PASS %d official/local HUD comparisons, video loss, K/L, M and map orientation\n",scenario_count);
    } catch (const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
        result = 1;
    }
    ImGui::DestroyContext();
    return result;
}
