#include "keyboard_mouse_state_manager.h"
#include "app/match_values.h"
#include "app/trial_match.h"
#include "main_window.h"
#include "net/teammate_link.h"
#include "panel/cup_map_replay.h"
#include "panel/ping_ui.h"
#include "panel/aux_video_panel.h"
#include "platform/aux_display.h"
#include "panel/mini_map.h"
#include "panel/start_panel.h"
#include "panel/header_panel.h"
#include <cstdio>
#include <stdexcept>
#include <tuple>

namespace {
using Competition = RoboGo::app::Competition;
enum class Source { Formal, Recording, Room };
enum class View { Driving, NoVideo, MissingPeer, Collapsed, Overview, Map };
enum Image { Main, Secondary, Field, Peer1, Peer2, Count };
using Pictures = std::array<std::vector<std::array<float,8>>, Count>;
constexpr ImTextureID first_texture = 501;
int scenario_count = 0;

void require(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}
bool equal_pixels(float a, float b) { return std::abs(a-b) < .01f; }
void check_ping_figures() {
    using namespace luojiamaster::ping_ui;
    for (bool cup : {false,true}) for (bool blue : {false,true}) {
        for (const ImVec2 sample : {ImVec2{.07f,.83f},ImVec2{.5f,.5f},ImVec2{.94f,.16f}}) {
            auto uv=ToFigure(sample.x,sample.y,cup,blue);
            auto expected=cup ? CupMapReplay::FigureUV(sample.x,sample.y,true,blue)
                              : (blue ? ImVec2{1.f-sample.x,1.f-sample.y} : sample);
            require(std::abs(uv.x-expected.x)<1e-5f && std::abs(uv.y-expected.y)<1e-5f,"wrong map orientation for a team ping");
            const auto restored=FromFigure(uv.x,uv.y,cup,blue);
            require(std::abs(sample.x-restored.x)<1e-5f && std::abs(sample.y-restored.y)<1e-5f,"picked and painted team ping disagree");
        }
    }
    const auto border=FromFigure(0,0,true,false);
    require(border.x<0.f && border.y<0.f,"printed margin is outside playable field");
}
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

Pictures render(Competition event, int seat, Source source, View view) {
    const bool league = event == Competition::Ul2027;
    const bool local = source != Source::Formal;
    const bool ready = view != View::NoVideo;
    State state{};
    state.competition = event;
    state.room_replay = source == Source::Room;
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
    cup.Reset(seat, CupMapReplay::Samples::Clock::now(), nullptr, local);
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

void check_operator_ping_input() {
    luojiamaster::PingUi ui;
    ui.connected=true;
    ui.seat=103;
    int sent=0;
    ImVec2 received{};
    ui.place=[&](luojiamaster::field_ping::Kind kind,float u,float v,float h) {
        require(kind==luojiamaster::field_ping::Kind::Mark && h==0.f,"incorrect operator ping");
        ++sent; received={u,v}; return true;
    };
    auto& io=ImGui::GetIO();
    auto frame=[&] {
        ImGui::NewFrame();
        ShowAllianceExpandedMap(texture(Field),field_size(Competition::Ul2027),true,true,&ui);
        ImGui::Render();
    };
    for (int i=0;i<3;++i) frame();
    const auto initial=pictures()[Field].at(0);
    const ImVec2 point{initial[0]+.26f*(initial[2]-initial[0]),initial[1]+.75f*(initial[3]-initial[1])};
    auto move=[&](ImVec2 p) {io.AddMousePosEvent(p.x,p.y); frame();};
    auto press=[&](bool down) {io.AddMouseButtonEvent(0,down); frame();};
    move(point); press(true); press(false);
    require(sent==0,"map click sent without selecting mark");
    ui.armed=luojiamaster::field_ping::Kind::Mark;
    frame();
    const auto field=pictures()[Field].at(0);
    press(true); move({point.x+40,point.y+15}); move(point); press(false);
    require(sent==0 && ui.armed,"drag must not issue a ping, even back at the origin");
    press(true); press(false); press(true); press(false);
    require(sent==1 && !ui.armed,"one field click must consume precisely one mark");
    require(std::abs(received.x-(1.f-(point.x-field[0])/(field[2]-field[0])))<.002f &&
            std::abs(received.y-(1.f-(point.y-field[1])/(field[3]-field[1])))<.002f,
            "blue seat picked wrong map location");
}

void check_dual_screen_pings() {
    namespace fp=luojiamaster::field_ping;
    const ImVec2 size{1200,800};
    ImGui::GetIO().DisplaySize=size;
    const RoboGo::app::TextureView map{texture(Field),{903,499}};
    const TeammateViewState peers{};
    State state{};
    state.competition=Competition::Uc2027;
    RoboGo::app::AuxVideoPanel desk;
    luojiamaster::PingUi ui;
    fp::Board board;
    ui.seat=101; ui.connected=true;
    ui.place=[&](fp::Kind k,float u,float v,float h){return board.Place(ui.seat,k,u,v,h);};
    ui.confirm=[&](int sender,std::uint32_t id){return board.Confirm(ui.seat,sender,id);};
    ui.withdraw=[&](std::uint32_t id){return board.Withdraw(ui.seat,id);};
    auto frame=[&](bool commander,std::optional<ImVec2> click={}) {
        ImGui::NewFrame();
        ui.active=board.Active();
        auto* data=desk.Build(size,commander,true,map,nullptr,state,true,peers,click,false,&ui);
        ImGui::Render();
        return data;
    };
    const float font=std::min(size.x/63.f,size.y/41.f);
    const float pad=font*.65f, bar=font*2.5f;
    const ImVec2 menu{size.x-3.f*font,bar*.5f}, action{size.x-3.f*font,bar+pad+font*.5f};
    const auto* first=frame(false);
    ImRect field{};
    for (const auto* list : first->CmdLists) for (const auto& cmd : list->CmdBuffer) {
        if (cmd.GetTexID()!=map.texture_ref.GetTexID()) continue;
        const auto* indices=list->IdxBuffer.Data+cmd.IdxOffset;
        const auto* vertices=list->VtxBuffer.Data+cmd.VtxOffset;
        field={vertices[indices[0]].pos,vertices[indices[2]].pos};
    }
    require(field.GetWidth()>200,"heavy auxiliary map not drawn");
    // The arm button is right aligned with the map panel; the map itself is fitted.
    const float infoRight=pad+(size.x-3*pad)*.54f;
    frame(false,ImVec2{infoRight-font*2.f,bar+pad+font*.5f});
    require(ui.armed==fp::Kind::Mark,"heavy desk could not arm ping");
    const ImVec2 point{.28f,.73f};
    const auto uv=luojiamaster::ping_ui::ToFigure(point.x,point.y,true,true);
    frame(false,ImVec2{field.Min.x+field.GetWidth()*uv.x,field.Min.y+field.GetHeight()*uv.y});
    frame(false);
    require(!ui.armed && ui.active.size()==1 && ui.active[0].sender==101 &&
            std::abs(ui.active[0].u-point.x)<.001f && std::abs(ui.active[0].v-point.y)<.001f,
            "auxiliary blue heavy posted a different map coordinate");
    const auto id=ui.active[0].id;
    // Switch the local viewer to the allied commander, including a focused video.
    ui.seat=109;
    frame(true);
    frame(true,ImVec2{100,150});
    frame(true,menu);
    frame(true,action);
    frame(true);
    require(ui.active.size()==1 && ui.active[0].id==id && ui.active[0].SeenBy(109),
            "commander desk could not confirm the heavy ping with a video enlarged");
    ui.seat=101;
    frame(false);
    require(luojiamaster::ping_ui::Summary(ui,ui.active.front()).find("已收到")!=std::string::npos,
            "heavy did not see the receipt");
    frame(false,menu);
    frame(false,action);
    frame(false);
    require(ui.active.empty(),"heavy desk withdraw did not clear the shared marker");

    RoboGo::platform::AuxTap tap;
    tap.Begin(20,20); tap.Move(40,20);
    require(!tap.End(20,20),"round-trip desk drag became a map click");
    tap.Begin(20,20);
    require(tap.End(21,21) && !tap.End(21,21),"a desk tap must be consumed exactly once");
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

void check(Competition event, int seat) {
    float small_width = 0;
    for (auto view : {View::Driving,View::NoVideo,View::MissingPeer,View::Collapsed,View::Overview,View::Map}) {
        const auto formal = render(event,seat,Source::Formal,view);
        expect_counts(formal,event,view);
        check_layout(formal,event,seat,view);
        if (view == View::Driving) small_width = formal[Field][0][2]-formal[Field][0][0];
        if (view == View::Map)
            require(formal[Field][0][2]-formal[Field][0][0] > small_width*2,"M did not enlarge the field");
        for (auto source : {Source::Recording, Source::Room}) {
            if (source == Source::Room && event == Competition::Uc2026) continue;
            const auto sample = render(event,seat,source,view);
            expect_counts(sample,event,view);
            check_layout(sample,event,seat,view);
            compare(formal,sample,view,event == Competition::Ul2027);
        }
    }
}

// Capture the labels submitted by the production Esc menu. Both entry modes
// use an in-process publisher so activating a real button remains local.
std::string league_menu_frame(const State &state, RoboGo::io::MqttClient &session, bool local) {
    ImGui::NewFrame();
    ImGui::LogToBuffer();
    PositionMatchMenu();
    StartPanel(state, session, local, true);
    std::string text = ImGui::GetCurrentContext()->LogBuffer.c_str();
    ImGui::LogFinish();
    ImGui::Render();
    return text;
}

void expect_text(const std::string &text, std::string_view part, bool visible = true) {
    if ((text.find(part) != std::string::npos) == visible) return;
    std::fprintf(stderr, "Expected menu text %s: %.*s\n%s\n", visible ? "present" : "absent",
                 static_cast<int>(part.size()), part.data(), text.c_str());
    throw std::runtime_error("unexpected league menu contents");
}

void check_scoreboard_continuity() {
    using namespace RoboGo::app;
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::time_point{} + 1000s;
    for (const auto event : {Competition::Ul2027, Competition::Uc2027}) {
        State state{};
        state.competition = event;
        RoboGo::io::MqttClient client;
        client.set_client_id("103");
        const auto subscription = client.subscription_epoch();
        UlTrialLoadout league;
        CupTrialSeat cup;
        const int start_second = event == Competition::Ul2027 ? LeagueMatchTimeline::start_second+57 :
                                                                FullMatchTimeline::start_second+54;
        const int round_length = event == Competition::Ul2027 ? LeagueMatchTimeline::round_length : FullMatchTimeline::round_length;
        auto tick = [&](int seat, int second, bool receive = true) {
            EmitSceneTick(event, seat, second, league, cup, [&](const auto &topic, const auto &bytes) {
                if (receive) HandleMqttMessage(state, client, topic, bytes, {}, start + std::chrono::seconds(second));
            });
        };
        const auto at = start + std::chrono::seconds(start_second);
        require(MatchClockFreshness(state, at) == MatchReception::Waiting, "cold start needs a scoreboard");
        tick(103, start_second);
        require(state.game_status->current_stage() == 4 && state.robot_static_status->robot_id() == 103 &&
                state.robot_dynamic_status->has_current_health() && state.global_unit_status->has_total_cp_ally() &&
                state.hud_changes.own_health.Strength(at) == 0.f, "mid-round login gets current snapshot without a loss cue");
        const int countdown = state.game_status->stage_countdown_sec();
        MarkMatchReceptionGap(state);
        for (int i=1; i<=6; ++i) tick(103, start_second+i, false);
        require(state.game_status->stage_countdown_sec() == countdown && state.units_received_at == at &&
                MatchClockFreshness(state, at+3999ms) == MatchReception::Current &&
                MatchClockFreshness(state, at+4s) == MatchReception::Stale, "lost scoreboard holds last reading and labels it stale");
        tick(103, start_second+7);
        require(state.game_status->stage_countdown_sec() == countdown-7 && state.units_received_at == at+7s &&
                !state.awaiting_clock_recovery && state.hud_changes.own_health.Strength(at+7s) == 0.f &&
                state.hud_changes.control[0].Strength(at+7s) == 0.f && state.hud_changes.control[1].Strength(at+7s) == 0.f,
                "resume goes straight to current time without replaying lost cues");
        state.match_notice = TimedMatchNotice{"previous", Clock::time_point::max()};
        state.official_image_at = at;
        tick(103, round_length);
        require(state.round_generation == 1 && !state.match_notice && state.robot_static_status->robot_id() == 103 &&
                state.game_status->current_round() == 2 && state.official_image_at == at,
                "next round resets scoreboard and leaves video alone");
        client.set_client_id("3");
        ResetMatchSnapshot(state, std::nullopt);
        require(client.subscription_epoch() != subscription && !state.game_status && !state.robot_static_status &&
                !state.global_unit_status && !state.robot_dynamic_status && state.units_received_at == Clock::time_point{},
                "changed team cannot see previous subscription values");
        tick(3, start_second);
        require(state.robot_static_status->robot_id() == 3 && state.game_status->current_round() == 1 &&
                state.hud_changes.own_health.Strength(at) == 0.f, "new team appears on its own first snapshot");
        GameStatus finish;
        finish.set_current_round(1);
        finish.set_current_stage(5);
        auto result_text = [&]() {
            HandleMqttMessage(state, client, "GameStatus", finish.SerializeAsString(), {}, at+8s);
            return event == Competition::Ul2027 ? LeaguePhaseText(&*state.game_status) : CupPhaseText(&*state.game_status);
        };
        finish.set_game_result(0);
        finish.set_end_reason(5);
        require(result_text() == "平局", "draw is an explicit referee result");
        finish.clear_game_result();
        finish.set_end_reason(6);
        const auto aborted = result_text();
        require(aborted.find("异常终止") != std::string::npos && aborted.find("平局") == std::string::npos,
                "aborted match with missing winner must not appear as a draw");
        finish.set_game_result(1);
        finish.set_end_reason(7);
        const auto referee = result_text();
        require(referee.find("裁判判定") != std::string::npos && referee.find("红方胜利") != std::string::npos,
                "referee decision identifies the declared winner");
    }
    std::puts("PASS UL/UC scoreboard: mid-round, four-second signal timeout, resume at current time, round and team reset");
    std::puts("PASS UL/UC referee results: draw, exceptional end without a winner, explicit winner");
}

ImGuiID chassis_button_id() {
    auto* panel = ImGui::FindWindowByName("StartPanel");
    for (auto *child : panel->DC.ChildWindows)
        if (child->ChildId == panel->GetID("比赛菜单内容"))
            return child->GetID("功率优先");
    throw std::runtime_error("league menu content window missing");
}

// Feed the same protobuf messages as the official/local paths. Look at the
// submitted vertices so a change to either message handling or HUD drawing is caught.
void check_score_cues() {
    State state{};
    state.competition = Competition::Ul2027;
    RoboGo::io::MqttClient session([](const auto&, const auto&){});
    session.set_client_id("3");
    TeammateViewState peers{};
    const auto receive = [&](const char* topic, const auto& message) {
        HandleMqttMessage(state, session, topic, message.SerializeAsString());
    };
    GameStatus clock;
    clock.set_current_round(1);
    clock.set_current_stage(4);
    clock.set_is_paused(false);
    RobotStaticStatus identity;
    identity.set_robot_id(3);
    RobotDynamicStatus own;
    GlobalUnitStatus scores;
    auto update = [&](unsigned hp, unsigned points) {
        own.set_current_health(hp);
        scores.set_total_cp_ally(points);
        receive("RobotDynamicStatus", own);
        receive("GlobalUnitStatus", scores);
    };
    auto expect_cues = [&](bool hurt, bool trail, bool menu = false) {
        ImGui::NewFrame();
        ShowMainWindow(state, session, texture(Main), {1280,720}, texture(Secondary), {640,360},
                       false,false,true,true,true,false,texture(Field),field_size(state.competition),
                       peers,true,menu);
        ImGui::Render();
        bool edges = false, points = false;
        const ImVec2 area = ImGui::GetIO().DisplaySize;
        for (const auto *list : ImGui::GetDrawData()->CmdLists) {
            for (const auto &vertex : list->VtxBuffer) {
                const ImU32 rgb = vertex.col & ~IM_COL32_A_MASK;
                if (!(vertex.col & IM_COL32_A_MASK)) continue;
                if (rgb == IM_COL32(170,26,28,0)) {
                    edges = true;
                    const auto pos = vertex.pos;
                    require(pos.x < area.x * .05f || pos.x > area.x * .95f ||
                            pos.y < area.y * .05f || pos.y > area.y * .95f,
                            "damage cue covered the center");
                }
                if (rgb == IM_COL32(255,232,198,0)) points = true;
            }
        }
        require(edges == hurt, "wrong damage cue");
        require(points == trail, "wrong control score trail");
    };
    receive("GameStatus", clock);
    receive("RobotStaticStatus", identity);
    update(150, 480);
    expect_cues(false,false);
    update(130, 473);
    expect_cues(true,true);
    update(130, 473);
    expect_cues(true,true);
    expect_cues(false,true,true);
    // The receiver can see the first packets of a new snapshot before its clock.
    state.cup_clock_received_at -= std::chrono::seconds(5);
    update(40, 400);
    expect_cues(false,false);
    receive("GameStatus", clock);
    update(40, 400);
    expect_cues(false,false);
    update(0, 0);
    expect_cues(true,true);
    clock.set_current_round(2);
    receive("GameStatus", clock);
    update(120, 320);
    expect_cues(false,false);
    clock.set_is_paused(true);
    receive("GameStatus", clock);
    update(90, 300);
    expect_cues(false,false);
}

void check_league_menu(int seat, bool local) {
    using Clock = std::chrono::steady_clock;
    int publications = 0;
    RoboGo::io::MqttClient session([&](const auto &topic, const auto &bytes) {
        RobotPerformanceSelectionCommand command;
        require(topic == "RobotPerformanceSelectionCommand" && command.ParseFromString(bytes) &&
                command.has_chassis() && command.chassis() == 2 && !command.has_shooter() &&
                !command.has_sentry_control(), "chassis button sent unexpected fields");
        ++publications;
    });
    session.set_client_id(std::to_string(seat));
    State state{};
    state.competition = Competition::Ul2027;
    ResetStartPanelSession(state.competition);
    const auto render = [&] { return league_menu_frame(state, session, local); };
    render(); // Let newly opened windows size their children.
    expect_text(render(), "等待裁判同步本席身份");
    const bool blue = seat >= 100;
    const bool heavy = seat % 100 == 1;
    const std::string title = std::string(blue ? "蓝方" : "红方") + (heavy ? "重装 1 号" : "步兵 3 号");
    auto &identity = state.robot_static_status.emplace();
    identity.set_robot_id(seat);
    const auto missing = render();
    expect_text(missing, "断开赛况接收", local);
    state.test_match_signal_paused = true;
    expect_text(render(), "恢复赛况接收", local);
    state.test_match_signal_paused = false;
    expect_text(missing, "2027 高校联盟赛");
    expect_text(missing, local ? "本地测试" : "正式登录");
    expect_text(missing, title + "  /  等待比赛阶段");
    for (const auto* label : {"本车血量", "血量上限", "红方控制度", "蓝方控制度"})
        expect_text(missing, std::string(label) + "  等待上报");
    expect_text(missing, "本车底盘  等待上报", !heavy);
    for (const auto* label : {"弹药兑换", "性能选择", "远程回血", "复活控制", "部署模式", "装配控制"})
        expect_text(missing, label, false);

    auto &scores = state.global_unit_status.emplace();
    scores.set_total_cp_ally(0);
    scores.set_total_cp_enemy(517);
    state.robot_dynamic_status.emplace().set_current_health(0);
    identity.set_max_health(heavy ? 450 : 300);
    auto &clock = state.game_status.emplace();
    auto phase = [&](int stage, std::optional<bool> paused, bool fresh = true) {
        clock.set_current_stage(stage);
        if (paused.has_value()) clock.set_is_paused(*paused);
        else clock.clear_is_paused();
        state.cup_clock_received_at = Clock::now() - std::chrono::seconds(fresh ? 0 : 5);
    };
    phase(1, false);
    const auto preparing = render();
    expect_text(preparing, title + "  /  准备阶段");
    expect_text(preparing, "本车血量  0");
    expect_text(preparing, heavy ? "血量上限  450" : "血量上限  300");
    expect_text(preparing, blue ? "蓝方控制度  0" : "红方控制度  0");
    expect_text(preparing, blue ? "红方控制度  517" : "蓝方控制度  517");
    expect_text(preparing, "功率优先", !heavy);
    const auto button = chassis_button_id();
    auto activate = [&] { ImGui::ActivateItemByID(button); return render(); };
    const auto request = activate();
    const int expected = local && !heavy ? 1 : 0;
    require(publications == expected, "league preparation controls: local seat vs read-only viewer");
    if (expected) {
        expect_text(request, "等待状态同步");
        state.chassis_return = ReturnedPreference{2, Clock::now() - std::chrono::seconds(1)};
        expect_text(render(), "等待状态同步");
        state.chassis_return = ReturnedPreference{1, Clock::now()};
        expect_text(render(), "回传值不同");
        state.chassis_return = ReturnedPreference{2, Clock::now()};
        expect_text(render(), "回传值一致");
    }

    for (const auto &[stage, paused, fresh, name] : {
             std::tuple<int, std::optional<bool>, bool, const char*>{4, false, true, "比赛中"},
             {1, true, true, "比赛暂停"}, {1, std::nullopt, true, "等待暂停状态"},
             {1, false, false, "等待比赛阶段"}}) {
        // Clear the request so the test also detects buttons unlocked during
        // a forbidden phase, independently of the short repeat-click guard.
        ResetStartPanelSession(state.competition);
        phase(stage, paused, fresh);
        expect_text(activate(), title + "  /  " + name);
    }
    require(publications == expected, "locked league menu published a command");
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
        for (auto screen : {ImVec2{1920,1080}, ImVec2{1366,768}}) {
            io.DisplaySize = screen;
            for (auto event : {Competition::Uc2026,Competition::Ul2027,Competition::Uc2027}) {
                for (int seat : {3,103}) {
                    try { check(event,seat); }
                    catch (...) {
                        std::fprintf(stderr,"event=%d seat=%d screen=%.0fx%.0f: ",int(event),seat,screen.x,screen.y);
                        throw;
                    }
                }
            }
        }
        std::printf("PASS %d official/local HUD comparisons, video loss, K/L, M and map orientation\n",scenario_count);
        check_ping_figures();
        check_operator_ping_input();
        check_dual_screen_pings();
        std::puts("PASS dual-screen blue heavy placement, focused commander receipt and heavy withdrawal");
        std::puts("PASS team ping coordinate round trips on both fields and teams, blue operator click, drag, one-shot and disarmed map");
        check_scoreboard_continuity();
        io.DisplaySize = {1920, 1080};
        check_score_cues();
        std::puts("PASS live HUD vertices: initial join, real drops to zero, duplicate, menu, stale, recovery, new round and pause");
        for (int seat : {1, 3, 101, 103})
            for (bool local : {false, true})
                check_league_menu(seat, local);
        std::puts("PASS league Esc menus: four seats x formal/local, missing data, zero, phases, command and acknowledgements");
    } catch (const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
        result = 1;
    }
    ImGui::DestroyContext();
    return result;
}
