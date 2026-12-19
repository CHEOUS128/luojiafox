#include "keyboard_mouse_state_manager.h"
#include "app/match_values.h"
#include "app/official_positions.h"
#include "panel/hud_text.h"
#include "app/cup_zones.h"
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
enum class Source { Formal, Recording };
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
    PinLabels labels;
    std::array<ImRect,4> placed{};
    for (size_t i=0; i<placed.size(); ++i) {
        placed[i]=labels.Place({400,320},{120,20},12,{0,0,900,600});
        for (size_t j=0; j<i; ++j) require(!placed[i].Overlaps(placed[j]),"overlapping labels at same team point");
    }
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
        ui.BeginFrame();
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
    luojiamaster::field_ping::Board marks;
    marks.Place(101,luojiamaster::field_ping::Kind::Mark,.24f,.37f);
    ui.active=marks.Active();
    frame();
    require(ui.drawn.size()==1 && ui.aux_drawn.empty() && !ui.active[0].SeenBy(ui.seat),
            "a painted mark belongs to its actual display, never a manual reply");
    ui.ExcludeCoveredPins([](ImVec2){return true;});
    require(ui.drawn.empty(),"hidden pin counted as displayed");
    ui.active[0].sample=true;
    frame();
    require(ui.drawn.empty(),"sample must not produce a receipt");
    ui.duplicate=true;
    ui.armed=luojiamaster::field_ping::Kind::Mark;
    frame();
    require(!ui.armed && !ui.Place(.1f,.4f) && sent==1,"duplicate seat could send");
}

void check_official_positions() {
    using namespace RoboGo::app;
    using namespace std::chrono_literals;
    const auto start = std::chrono::steady_clock::now();
    RadarInfoToClient report;
    for (unsigned i=0; i<8; ++i) {
        auto* p=report.add_robots_info();
        p->set_target_pos_x(700 + 150*i);
        p->set_target_pos_y(375 + 80*i);
        p->set_is_high_light(i%3);
    }
    for (const int seat : {1,103,4,104,6,106,9,109}) {
        State state{};
        state.competition = Competition::Uc2027;
        RoboGo::io::MqttClient client;
        client.set_client_id(std::to_string(seat));
        const int team = seat>=100 ? 1 : 0;
        const auto receive=[&](const char* topic, const auto& msg, auto offset) {
            HandleMqttMessage(state,client,topic,msg.SerializeAsString(),{},start+offset);
        };
        GameStatus game;
        game.set_current_round(1);
        game.set_current_stage(4);
        receive("GameStatus",game,0s);
        receive("RadarInfoToClient",report,0s);
        RobotStaticStatus identity;
        identity.set_robot_id(seat);
        receive("RobotStaticStatus",identity,0s);
        require(OfficialMarkers(state,team,start).empty(),"unconfirmed seat inherited positions");
        client.set_client_id(std::to_string(team ? 1 : 101));
        receive("RadarInfoToClient",report,0s);
        require(OfficialMarkers(state,team,start).empty(),"seat mismatch showed radar positions");
        client.set_client_id(std::to_string(seat));
        receive("RadarInfoToClient",report,0s);
        const auto all=OfficialMarkers(state,team,start);
        if (seat%100==9) {
            require(all.empty(),"internal commander IDs were accepted as official login sources");
            continue;
        }
        require(all.size()==8 && all[0].team==1-team && all[0].number==1 &&
                all[1].number==3 && all[2].special==2 && all[4].team==team && all[7].number==7,
                "2027 radar enemy/own order or special marks");
        require(equal_pixels(all[0].u,.25f) && equal_pixels(all[0].v,.75f) &&
                OfficialMarkers(state,1-team,start).empty(),"radar coordinate or perspective mismatch");
        CupMapReplay replay;
        replay.Reset(seat,start,nullptr,false);
        replay.SyncOfficial(state,start+2900ms);
        require(replay.Visible(start+2900ms).size()==8 && !replay.Local(),"official projection had no points");
        replay.SyncOfficial(state,start+3s);
        require(replay.Visible(start+3s).empty(),"old radar report retained");
        replay.Reset(seat,start,nullptr,true);
        replay.SyncOfficial(state,start);
        require(replay.Local() && replay.official.empty(),"local trial imported a live position");
        auto partial=report;
        partial.mutable_robots_info(0)->clear_target_pos_y();
        partial.mutable_robots_info(2)->set_target_pos_x(2801);
        partial.mutable_robots_info(3)->set_is_high_light(3);
        partial.mutable_robots_info(5)->set_target_pos_y(1501);
        partial.mutable_robots_info(6)->Clear();
        receive("RadarInfoToClient",partial,20ms);
        const auto remaining=OfficialMarkers(state,team,start+20ms);
        require(remaining.size()==3 && remaining[0].number==3 && remaining[1].number==1 &&
                remaining[1].team==team && remaining[2].number==7,"empty or invalid slots shifted IDs");
        for (int i=0; i<4; ++i) partial.add_robots_info();
        receive("RadarInfoToClient",partial,30ms);
        receive("RadarInfoToClient",report,25ms);
        require(OfficialMarkers(state,team,start+30ms).empty(),"old 12-car layout or delayed report accepted");
        receive("RadarInfoToClient",report,40ms);
        HandleMqttMessage(state,client,"RadarInfoToClient",std::string(1,'\x0a'),{},start+45ms);
        require(OfficialMarkers(state,team,start+45ms).empty(),"broken report retained old positions");
        receive("RadarInfoToClient",report,50ms);
        MarkMatchReceptionGap(state);
        receive("GameStatus",game,60ms);
        require(OfficialMarkers(state,team,start+60ms).empty(),"position survived a match gap");
        receive("RadarInfoToClient",report,70ms);
        PenaltyInfo card;
        card.set_penalty_type(1);
        card.set_penalty_effect_sec(2);
        card.set_total_penalty_num(1);
        receive("PenaltyInfo",card,80ms);
        receive("PenaltyInfo",card,85ms);
        receive("RadarInfoToClient",report,90ms);
        const bool operator_seat=seat%100<=4;
        require(MatchDisplayBlocked(state,start+90ms)==operator_seat &&
                !MatchDisplayBlocked(state,start+2080ms) &&
                OfficialMarkers(state,team,start+2080ms).empty()==operator_seat,
                "wrong seat, duplicate card, or blocked positions leaked after recovery");
        receive("RadarInfoToClient",report,2090ms);
        require(OfficialMarkers(state,team,start+2090ms).size()==8,"new positions did not recover");
        game.set_current_round(2);
        receive("GameStatus",game,2100ms);
        require(OfficialMarkers(state,team,start+2100ms).empty(),"round carried over radar positions");
        state.competition=Competition::Ul2027;
        receive("RobotStaticStatus",identity,2200ms);
        receive("RadarInfoToClient",report,2200ms);
        require(OfficialMarkers(state,team,start+2200ms).empty(),"league used UC coordinates");
    }
}

void check_penalty_screens() {
    using namespace RoboGo::app;
    using namespace std::chrono_literals;
    const ImVec2 size{1200,800};
    ImGui::GetIO().DisplaySize=size;
    const TextureView map{texture(Field),{903,499}};
    TeammateViewState peers{};
    RoboGo::io::MqttClient session([](const auto&, const auto&){});
    session.set_client_id("1");
    for (const auto event : {Competition::Uc2027,Competition::Ul2027}) {
        State state{};
        state.competition=event;
        state.seat_confirmed=true;
        state.robot_static_status.emplace().set_robot_id(1);
        state.game_status.emplace().set_current_round(1);
        state.game_status->set_current_stage(4);
        const auto now=std::chrono::steady_clock::now();
        state.cup_clock_received_at=now;
        PenaltyInfo card;
        card.set_penalty_type(4);
        card.set_penalty_effect_sec(5);
        ApplySeatPenalty(state,card,now);
        require(!MatchDisplayBlocked(state,now),"unrelated penalty blocked UI");
        card.set_penalty_type(2);
        ApplySeatPenalty(state,card,now);
        ApplySeatPenalty(state,card,now+1s);
        require(MatchDisplayBlocked(state,now+9s) && !MatchDisplayBlocked(state,now+10s),
                "two consecutive yellow cards did not stack");
        AuxVideoPanel desk;
        for (int i=0;i<3;++i) {
            if (i == 2) {
                state.display_blocked_until={};
                state.requested_seat=1;
                state.mismatched_seat=101;
                require(MatchDisplayBlockLabel(state, now).find("101")!=std::string::npos,
                        "wrong seat should be reported to the user");
            }
            ImGui::NewFrame();
            ShowMainWindow(state,session,texture(Main),{1280,720},texture(Secondary),{640,360},
                           false,false,true,true,true,false,texture(Field),field_size(event),peers,false,false,true);
            auto* side=desk.Build(size,false,false,map,nullptr,state,false,peers);
            ImGui::Render();
            for (const auto& layer : pictures()) require(layer.empty(),"blocked main screen retained a match texture");
            for (const auto* list : side->CmdLists) for (const auto& cmd : list->CmdBuffer)
                require(cmd.GetTexID()<first_texture || cmd.GetTexID()>=first_texture+Count,
                        "blocked auxiliary screen retained a match texture");
        }
    }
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
        ui.BeginFrame();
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
    require(ui.drawn.empty() && ui.aux_drawn.size()==1,"auxiliary receipt leaked to primary display");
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
    {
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
        for (auto source : {Source::Recording}) {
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

void check_match_brief() {
    using namespace RoboGo::app;
    using namespace std::chrono_literals;
    const auto start = std::chrono::steady_clock::now();
    for (int seat : {3, 103}) {
        State state{};
        RoboGo::io::MqttClient client;
        client.set_client_id(std::to_string(seat));
        const auto step = [&](int second) {
            EmitTrialMatch(Competition::Ul2027, seat, second, [&](const auto &topic, const auto &bytes) {
                HandleMqttMessage(state, client, topic, bytes, {}, start + second*1s);
            }, DefaultUlChassis(seat));
        };
        auto &history = state.hud_changes.history;
        for (int i=0; i<=17; ++i) {
            step(i);
            if (i == 3) require(state.robot_dynamic_status->has_current_heat() &&
                    state.robot_dynamic_status->current_heat() == 0.f, "zero is a real reading");
            if (i == 8) require(state.hud_changes.own_health.Strength(start+8s) > 0, "loss near pause");
            if (i >= 9 && i < 14) require(history.count == 7, "paused clock consumed history");
            require(!history.Delta(true, state.game_status->stage_countdown_sec()), "premature 10s comparison");
        }
        step(18);
        require(history.Delta(false,15)==0 && history.Delta(true,15)==-5, "first complete interval");
        step(19);
        step(19);
        require(history.Delta(seat>=100,14)==(seat>=100 ? -15 : 0), "independent of login colour");
        require(state.system_logs.back().repeats == 2 && state.match_notice, "repeat announcements coalesced");
        require(!history.Delta(true,13), "old sample shown for new clock");
        MarkMatchReceptionGap(state);
        step(20);
        require(history.count == 1 && !history.Delta(true,13), "gap must clear trend");
        step(22);
        require(history.count == 1, "skipped game second was invented");
        ExpireHudTimers(state,start+26s);
        require(!state.robot_dynamic_status && !state.global_unit_status && !history.count,
                "stale status left on screen");
        step(kTrialRoundSeconds);
        require(!history.count && state.system_logs.empty(), "round retained prior cues");
    }
    for (bool blue : {false,true}) {
        State desk{};
        desk.competition = Competition::Uc2027;
        RoboGo::io::MqttClient client;
        EmitCommanderScore(blue, kCupTrialPreparationSeconds+33, false, [&](const auto &topic, const auto &bytes) {
            HandleMqttMessage(desk, client, topic, bytes, {}, start);
        });
        require(!desk.robot_static_status && ControlForTeam2027(blue, desk, false) == 41 &&
                ControlForTeam2027(blue, desk, true) == 15, "commander score or orientation");
        TeammateViewState feeds{};
        feeds.count = 1;
        auto &peer = feeds.peers[0];
        peer.robot_id = blue ? 103 : 3;
        peer.label = RoboGo::net::TeamSeatName(desk.competition, peer.robot_id);
        CommanderMarkerReplay markers;
        markers.Start(start);
        PrepareTeammateCards(feeds, desk, &markers, blue, false, start+500ms);
        require(peer.health == (blue ? 0u : 103u) && peer.position == PeerPosition::Current,
                "teammate HP or position mismatch");
        markers.TogglePosition(peer.robot_id, start+500ms);
        PrepareTeammateCards(feeds, desk, &markers, blue, true, start+4s);
        require(!peer.health && peer.video_only && peer.position == PeerPosition::Stale, "expired teammate state");
        peer.label = "手工地址";
        PrepareTeammateCards(feeds, desk, &markers, blue, false, start+1s);
        require(!peer.health && peer.position == PeerPosition::Unavailable, "unverified peer got roster data");
    }
}

void check_cup_sites() {
    using namespace RoboGo::app;
    using namespace std::chrono_literals;
    const auto start = std::chrono::steady_clock::time_point{} + 1000s;
    for (bool blue : {false,true}) for (bool commander : {false,true}) {
        State state{};
        state.competition = Competition::Uc2027;
        RoboGo::io::MqttClient client;
        CupTrialSeat fixture;
        for (int tick=3; tick<=28; ++tick) {
            const auto at = start + std::chrono::seconds(tick);
            const auto consume = [&](const auto& topic, const auto& data) {
                HandleMqttMessage(state,client,topic,data,{},at);
            };
            const int second = kCupTrialPreparationSeconds+tick;
            if (commander) EmitCommanderScore(blue,second,false,consume);
            else fixture.Tick(blue ? 101 : 1,second,consume);
            const auto sites = ReadCupZones(state,blue,at).site;
            require(commander == !state.robot_static_status,"commander must not require a robot identity");
            require(sites[0].blue == false && sites[0].temporary == (tick >= 6) && !sites[0].pulse,
                    "same-owner temporary control triggered an ownership pulse");
            const int changed = tick==15 || tick==28 ? 3 : tick==16 ? 1 : tick==23 ? 2 : -1;
            for (int i=0; i<4; ++i)
                require((sites[i].pulse>0.f)==(i==changed),"wrong initial, repeated or mirrored ownership pulse");
            if (changed >= 0) {
                require(!sites[changed].activation,"timer persisted after handover");
                HandleMqttMessage(state,client,"GlobalUnitStatus",state.global_unit_status->SerializeAsString(),{},at+400ms);
                const auto next = ReadCupZones(state,blue,at+450ms);
                require(equal_pixels(next.site[changed].pulse,.5f) &&
                        !ReadCupZones(state,blue,at+900ms).site[changed].pulse,
                        "repeat packet reset the 900 ms handover pulse");
            }
            if (tick >= 6 && tick < 15)
                require(sites[3].activation && !sites[3].activation->blue &&
                        sites[3].activation->seconds==std::min(tick-5,4) && sites[3].blue==true,
                        "B base: red activation is separate from blue ownership and holds during pause");
            if (tick >= 19 && tick < 23)
                require(sites[2].activation && sites[2].activation->blue && sites[2].activation->seconds==tick-18,
                        "R base: blue activation inconsistent across seats");
        }
        const auto now = start+29s;
        GlobalSpecialMechanism packet;
        for (const auto& [id,seconds] : {std::pair{3,1},{4,-2},{5,0},{6,6},{3,2}}) {
            packet.add_mechanism_id(id);
            packet.add_mechanism_time_sec(seconds);
        }
        HandleMqttMessage(state,client,"GlobalSpecialMechanism",packet.SerializeAsString(),{},now);
        const auto partial = ReadCupZones(state,blue,now);
        require(!partial.site[0].activation && partial.site[1].activation &&
                partial.site[1].activation->blue==!blue && !partial.site[2].activation && !partial.site[3].activation,
                "duplicate, stopped and out-of-range activations must not fabricate progress");
        state.cup_mechanism_at -= kMatchClockTimeout;
        require(!ReadCupZones(state,blue,now).site[1].activation,"stale mechanism timer");
        packet.add_mechanism_id(4);
        HandleMqttMessage(state,client,"GlobalSpecialMechanism",packet.SerializeAsString(),{},now);
        require(!ReadCupZones(state,blue,now).site[1].activation,"misaligned timer arrays");
        GlobalUnitStatus next;
        FillCupTrialScore(next,blue,3);
        HandleMqttMessage(state,client,"GlobalUnitStatus",next.SerializeAsString(),{},now+4s);
        const auto recovered = ReadCupZones(state,blue,now+4s);
        require(!recovered.site[1].pulse && !recovered.site[2].pulse,"signal gap replayed missed handovers");
        ResetMatchSnapshot(state,{});
        require(!ReadCupZones(state,blue,now+4s).site[3].blue && !state.global_special_mechanism,
                "next round inherited ownership or activation");
    }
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
    hud::score_trail=false;
    expect_cues(true,false);
    hud::score_trail=true;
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
    RobotStaticStatus reported_seat;
    reported_seat.set_robot_id(seat);
    // A cached ID is insufficient after reconnect. Confirm it through the actual message route.
    state.robot_static_status = reported_seat;
    if (!local) expect_text(render(), "等待裁判同步本席身份");
    HandleMqttMessage(state,session,"RobotStaticStatus",reported_seat.SerializeAsString());
    require(state.seat_confirmed,"seat not confirmed after static status");
    auto &identity = *state.robot_static_status;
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

void check_aim_reference_hud() {
    // Exercise the real UI draw path without a platform window. This is not F11 acceptance.
    for (auto screen : {ImVec2{1920,1080}, ImVec2{1366,768}})
    for (auto event : {Competition::Ul2027, Competition::Uc2027})
    for (int mask=0;mask<8;++mask) {
        ImGui::GetIO().DisplaySize=screen;
        State state{}; state.competition=event;
        state.robot_static_status.emplace().set_robot_id(3);
        state.aim_reference_percent=73.f;
        RoboGo::io::MqttClient session([](const auto&,const auto&){});
        session.set_client_id("3");
        TeammateViewState peers;
        const bool industrial=!(mask&1), map=mask&2, blocked=mask&4;
        if (blocked) state.display_blocked_until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        for (int frame=0;frame<3;++frame) {
            ImGui::NewFrame();
            ShowMainWindow(state,session,texture(Main),{1280,720},texture(Secondary),{640,360},
                industrial,industrial,true,true,true,false,texture(Field),field_size(event),
                peers,false,false,map);
            ImGui::Render();
        }
        bool panel=false, filled=false;
        for (const auto* list:ImGui::GetDrawData()->CmdLists)
        for (const auto &vertex:list->VtxBuffer) {
            if (vertex.col==IM_COL32(9,18,26,155)) {
                panel=true;
                require(vertex.pos.x>=0 && vertex.pos.x<=screen.x && vertex.pos.y>=0 && vertex.pos.y<=screen.y,"reference outside viewport");
                require(vertex.pos.y>screen.y*.5f+45.f,"reference overlaps heat ring");
            }
            if (vertex.col==IM_COL32(82,216,195,220)) filled=true;
        }
        require(panel==(industrial&&!map&&!blocked),"reference panel visible on wrong view");
        require(filled==panel,"reference progress missing");
    }
    std::puts("PASS reference HUD draw: 32 3v3/7v7/resolution/source/map/penalty cases; viewport/heat separation");
}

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
            for (auto event : {Competition::Ul2027,Competition::Uc2027}) {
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
        check_official_positions();
        check_penalty_screens();
        std::puts("PASS UC 8-slot MQTT reports, role/team, age, recovery, invalid packets and both penalty screens");
        check_operator_ping_input();
        check_dual_screen_pings();
        std::puts("PASS dual-screen blue heavy placement, focused commander receipt and heavy withdrawal");
        std::puts("PASS team ping coordinate round trips on both fields and teams, blue operator click, drag, one-shot and disarmed map");
        check_cup_sites();
        std::puts("PASS 7v7 site ownership, single handover pulse, signed activation, pause, recovery and reset");
        check_scoreboard_continuity();
        check_match_brief();
        std::puts("PASS 10s red/blue history, pause, repeated notices, expiry, missing seconds, recovery, new round");
        io.DisplaySize = {1920, 1080};
        check_score_cues();
        std::puts("PASS live HUD vertices: initial join, real drops to zero, duplicate, menu, stale, recovery, new round and pause");
        for (int seat : {1, 3, 101, 103})
            for (bool local : {false, true})
                check_league_menu(seat, local);
        std::puts("PASS league Esc menus: four seats x formal/local, missing data, zero, phases, command and acknowledgements");
        check_aim_reference_hud();
    } catch (const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
        result = 1;
    }
    ImGui::DestroyContext();
    return result;
}
