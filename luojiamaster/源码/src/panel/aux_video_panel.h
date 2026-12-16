#pragma once

#include "panel/cup_map_panel.h"
#include "panel/commander_panel.h"
#include "panel/header_panel.h"
#include "panel/ping_ui.h"
#include "panel/cup_zone_marks.h"
#include "panel/replay_video_cards.h"
#include "app/seat_focus.h"
#include "app/ul_drawing.h"
#include "app/application_types.h"
#include "app/official_positions.h"
#include "net/teammate_link.h"

namespace RoboGo::app {

// Desktop information window. All video and map textures belong to the same match.
class AuxVideoPanel {
public:
    void Reset() {
        draw_data_.Clear();
        list_.reset();
        focused_ = -1;
        show_pings_ = false;
        log_page_ = 0;
        log_lines_.clear();
        log_sequence_ = 0;
    }

    ImDrawData* Build(ImVec2 size, bool commander, bool blue, const TextureView& map,
                      CupMapReplay* replay, const State& state, bool local_trial,
                      const TeammateViewState& teammates, std::optional<ImVec2> click = {},
                      bool identify = false,luojiamaster::PingUi* pings = nullptr,
                      luojiamaster::SeatFocus* focus = nullptr, float pulse = 0.f) {
        if (size.x < 1.f || size.y < 1.f) return nullptr;
        if (commander != commander_ || blue != blue_ || round_ != state.round_generation) Reset();
        commander_ = commander;
        blue_ = blue;
        round_ = state.round_generation;

        if (!list_) list_ = std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData());
        list_->_ResetForNewFrame();
        list_->PushClipRect({0,0}, size);
        list_->PushTexture(ImGui::GetIO().Fonts->TexRef);
        list_->AddRectFilled({0,0}, size, IM_COL32(15,23,30,255));

        const float font = std::clamp(std::min(size.x / 63.f,size.y / 41.f),13.f,34.f);
        const auto display_now = std::chrono::steady_clock::now();
        if (MatchDisplayBlocked(state,display_now)) {
            const auto label = MatchDisplayBlockLabel(state,display_now);
            const auto width = ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0.f,label.c_str()).x;
            Text({(size.x-width)*.5f,(size.y-font)*.5f},label.c_str(),font,IM_COL32(255,207,99,255));
            return Finish(size);
        }
        const float pad = font*.65f;
        const float bar = std::min(size.y*.12f, font*2.5f);
        list_->AddRectFilledMultiColor({0,0},{size.x,bar},IM_COL32(27,44,55,255),
            IM_COL32(17,29,38,255),IM_COL32(17,29,38,255),IM_COL32(27,44,55,255));
        list_->AddRectFilled({pad,bar*.25f},{pad+font*.18f,bar*.75f},
                             blue ? IM_COL32(112,200,251,255) : IM_COL32(255,135,129,255));
        Text({pad+font*.54f,(bar-font*1.16f)*.5f},commander ? "指挥工作区" : "重装信息屏",font*1.16f);
        const char* source = local_trial ? (blue ? "蓝方 · 本地测试" : "红方 · 本地测试")
                                        : state.loopback_source ? (blue ? "蓝方 · 本机联调" : "红方 · 本机联调")
                                        : (blue ? "蓝方 · 正式比赛" : "红方 · 正式比赛");
        if (size.x>font*22.f) Text({pad+font*7.1f,(bar-font)*.5f},source,font,kMuted);
        list_->AddLine({pad,bar},{size.x-pad,bar},kLine);
        float top = bar+pad;
        float free_left = font*16.f, free_right = size.x-pad;
        if (pings) {
            const float button_width = font*6.4f;
            const ImRect summary_button{size.x-pad-button_width,pad*.4f,size.x-pad,bar-pad*.4f};
            const std::string button = std::string(show_pings_ ? "收起标点" : "标点")+" ("+std::to_string(pings->active.size())+")";
            if (Button(summary_button,button.c_str(),font,click)) show_pings_=!show_pings_;
            free_right=summary_button.Min.x-pad;
            if (free_right>free_left+font*6.f) {
                const auto* latest=luojiamaster::ping_ui::Latest(*pings);
                const auto summary=latest ? luojiamaster::ping_ui::Summary(*pings,*latest) :
                                            luojiamaster::ping_ui::Connection(*pings);
                const float width=ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0,summary.c_str()).x;
                list_->PushClipRect({free_left,0}, {free_right,bar},true);
                Text({free_left,(bar-font)*.5f},summary.c_str(),
                     font,latest ? luojiamaster::ping_ui::Color(latest->kind) : kMuted);
                if (latest && bar>=font && width<=free_right-free_left)
                    pings->RecordDraw(*latest,true);
                free_left+=width+pad;
                list_->PopClipRect();
            }
            if (show_pings_) top=DrawPingList(*pings,top,size.x-pad,font,pad,click);
        }
        const ImRect body{pad,top,size.x-pad,size.y-pad};
        if (body.GetWidth()>4*pad && body.GetHeight()>4*pad) {
            std::array<ImRect,3> tiles;
            ImRect info;
            const int count = commander ? 3 : 2;
            const auto seat = [blue,commander](int index) {
                constexpr std::array<int,3> seats{1,3,4};
                return (blue ? 100 : 0) + seats[index+(commander ? 0 : 1)];
            };
            // A change on the front map always reveals the newly selected tile.
            if (focused_>=0 && focus && !focus->Is(seat(focused_))) focused_=-1;
            Layout(body,pad,commander,tiles,info);
            const float detail_x=body.Min.x+(body.GetWidth()-pad)*.38f;
            if (click) {
                if (focused_>=0) {
                    if (body.Contains(*click) && (commander || click->x>=detail_x+pad)) {
                        focused_=-1;
                        click.reset(); // Shrink without clearing the shared selection.
                    }
                } else for (int i=0; i<count; ++i) {
                    if (!tiles[i].Contains(*click)) continue;
                    if (focus) focus->Select(seat(i));
                    focused_=i;
                    click.reset();
                    break;
                }
            }
            if (!commander) {
                // Even while inspecting a video, the driver can pick another teammate on the map.
                if (focused_>=0) {
                    info.Max.x=detail_x;
                    tiles[focused_]=ImRect{{detail_x+pad,body.Min.y},body.Max};
                }
                DrawHeavy(info,map,replay,state,blue,font,pad,click,pings,focus);
            } else if (focused_<0) {
                DrawStatus(info,state,font,pad,click);
            }
            DrawSelection(focus,free_left,free_right,bar,font);
            ImGui::PushFont(nullptr,ImGui::GetStyle().FontSizeBase*font / ImGui::GetFontSize());
            for (int i=0; i<count; ++i) {
                if (focused_ >= 0 && focused_ != i) continue;
                const int id = seat(i);
                const int slot = ReplaySlotFor(teammates,id);
                TeammatePeerView waiting{};
                waiting.label = net::TeamSeatName(Competition::Uc2027,id);
                const auto& peer = slot >= 0 ? teammates.peers[slot] : waiting;
                ImRect tile = commander && focused_ == i ? body : tiles[i];
                const bool selected=focus && focus->Is(id);
                const float radius=pad*.38f;
                list_->AddRectFilled(tile.Min,tile.Max,selected ? IM_COL32(12,31,34,255) : IM_COL32(8,13,17,255),radius);
                if (selected) luojiamaster::replay_cards::FocusBorder(list_.get(),tile);
                else list_->AddRect(tile.Min,tile.Max,kLine,radius);
                tile.Expand(-pad*.5f);
                DrawTeammateTile(list_.get(),peer,tile,1.f,true);
            }
            ImGui::PopFont();
        }
        if (pulse > 0.f)
            list_->AddRect({2,2},{size.x-2.f,size.y-2.f},IM_COL32(108,234,221,int(216*pulse)),4.f,3.f);
        if (identify) {
            list_->AddRectFilled({0,0},{font*11.f,font*2.25f},IM_COL32(18,38,47,250));
            Text({pad,pad*.4f},"桌边信息屏",font*1.6f);
        }
        return Finish(size);
    }

private:
    ImDrawData* Finish(ImVec2 size) {
        list_->PopTexture();
        list_->PopClipRect();
        draw_data_.Clear();
        draw_data_.DisplaySize = size;
        draw_data_.FramebufferScale = {1,1};
        draw_data_.AddDrawList(list_.get());
        draw_data_.Valid = true;
        return &draw_data_;
    }

    static constexpr ImU32 kMuted = IM_COL32(169,187,197,255);
    static constexpr ImU32 kLine = IM_COL32(62,80,90,255);

    void DrawSelection(const luojiamaster::SeatFocus* focus,float left,float right,float bar,float font) {
        if (!focus || right-left<4.f*font || bar<1.45f*font) return;
        const bool selected=focus->selected!=0;
        const std::string label=selected ? luojiamaster::ping_ui::SeatName(focus->selected)
            + (focused_>=0 ? " · 再点还原" : " · 已选中") : "点视频放大";
        const float width=ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0,label.c_str()).x;
        if (right-left < width+font) return; // Never shorten a ping receipt for a hint.
        if (selected)
            list_->AddRectFilled({right-width-font,bar*.5f-font*.72f},{right,bar*.5f+font*.72f},
                                 IM_COL32(29,72,72,255),font*.18f);
        Text({right-width-font*.5f,(bar-font)*.5f},label.c_str(),font,
             selected ? luojiamaster::replay_cards::focus_color : kMuted);
    }

    static void Layout(const ImRect& body,float gap,bool commander,
                       std::array<ImRect,3>& tiles,ImRect& info) {
        const float middle_x = body.Min.x + (body.GetWidth()-gap)*(commander ? .5f : .54f);
        const float middle_y = body.Min.y + (body.GetHeight()-gap)*.5f;
        const ImRect tl{body.Min,{middle_x,middle_y}};
        const ImRect tr{{middle_x+gap,body.Min.y},{body.Max.x,middle_y}};
        const ImRect bl{{body.Min.x,middle_y+gap},{middle_x,body.Max.y}};
        const ImRect br{{middle_x+gap,middle_y+gap},body.Max};
        if (commander) {
            tiles = {tl,tr,bl};
            info = br;
        } else {
            tiles[0] = tr;
            tiles[1] = br;
            info = {body.Min,{middle_x,body.Max.y}};
        }
    }

    void Text(ImVec2 pos,const char* text,float font,ImU32 color=IM_COL32_WHITE) {
        list_->AddText(ImGui::GetFont(),font,pos,color,text);
    }

    bool Button(const ImRect& box,const char* label,float font,std::optional<ImVec2>& click) {
        list_->AddRectFilled(box.Min,box.Max,IM_COL32(42,66,76,255),font*.2f);
        const auto extent=ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0,label);
        Text({box.GetCenter().x-extent.x*.5f,box.GetCenter().y-font*.5f},label,font);
        if (!click || !box.Contains(*click)) return false;
        click.reset();
        return true;
    }

    float DrawPingList(luojiamaster::PingUi& ui,float top,float right,float font,float pad,
                       std::optional<ImVec2>& click) {
        const float step=font*1.65f+pad*.3f;
        if (ui.active.empty()) {
            Text({pad,top},ui.Available() ? "暂无队内标点" : luojiamaster::ping_ui::BlockReason(ui),font,kMuted);
            return top+step;
        }
        for (const auto& ping : ui.active) {
            const ImRect action{right-5.f*font,top,right,top+step-pad*.3f};
            list_->PushClipRect({pad,top},{action.Min.x-pad,top+step},true);
            const auto summary=luojiamaster::ping_ui::Summary(ui,ping);
            Text({pad,top+font*.25f},summary.c_str(),font,luojiamaster::ping_ui::Color(ping.kind));
            const auto clip=list_->GetClipRectMax();
            if (top+font*1.25f<=clip.y && ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0,summary.c_str()).x<=clip.x-pad)
                ui.RecordDraw(ping,true);
            list_->PopClipRect();
            if (ping.sender==ui.seat) {
                if (Button(action,"撤回",font,click) && ui.withdraw) ui.withdraw(ping.id);
            } else if (!ping.SeenBy(ui.seat)) {
                if (Button(action,"收到",font,click) && ui.confirm) ui.confirm(ping.sender,ping.id);
            }
            top+=step;
        }
        return top+pad*.3f;
    }

    void DrawHeavy(const ImRect& info,const TextureView& map,CupMapReplay* replay,
                   const State& state,bool blue,float font,float gap,std::optional<ImVec2> click,
                   luojiamaster::PingUi* pings,luojiamaster::SeatFocus* focus) {
        list_->PushClipRect(info.Min,info.Max,true);
        Text(info.Min,"全场地图",font);
        if (info.GetWidth()>font*14.5f)
            Text({info.Min.x+font*4.6f,info.Min.y+font*.08f},
                 replay && replay->Local() ? "位置样例" :
                 replay && !replay->official.empty() ? "裁判位置" : "等待位置",font*.84f,kMuted);
        const auto& tech=state.global_logistics_status;
        const auto& role=state.robot_static_status;
        const auto& body=state.robot_dynamic_status;
        const std::string stats="科技 "+(tech && tech->has_tech_level() ? std::to_string(tech->tech_level()) : "—")+
            "  ·  等级 "+(role && role->has_level() ? std::to_string(role->level()) : "—")+
            "  ·  经验 "+(body && body->has_current_experience() ? std::to_string(body->current_experience()) : "—");
        const float stats_width=ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0,stats.c_str()).x;
        const float stats_font=font*std::min(.90f,info.GetWidth()/std::max(1.f,stats_width));
        Text({info.Min.x,info.Min.y+1.30f*font},stats.c_str(),stats_font,kMuted);
        if (pings && pings->Available() && map.IsReady()) {
            const ImRect mark{info.Max.x-3.6f*font,info.Min.y,info.Max.x,info.Min.y+1.22f*font};
            if (Button(mark,pings->armed ? "取消" : "标点",font,click)) {
                if (pings->armed) pings->Cancel();
                else pings->armed=luojiamaster::field_ping::Kind::Mark;
            }
        }
        const float map_top=info.Min.y+font*2.45f;
        const float aspect=map.IsReady() ? map.size.x/map.size.y : 903.f/499.f;
        const ImRect map_area{{info.Min.x,map_top},
                              {info.Max.x,std::min(info.Min.y+info.GetHeight()*.68f,map_top+info.GetWidth()/aspect)}};
        if (map_area.GetHeight()>1.f) {
            if (map.IsReady()) {
                const auto box = ul_drawing::Fit(map_area.Min,map_area.Max,aspect);
                const ImVec2 uv0 = blue ? ImVec2{1,1} : ImVec2{0,0};
                const ImVec2 uv1{1.f-uv0.x,1.f-uv0.y};
                list_->AddImage(map.texture_ref,box.a,box.b,uv0,uv1);
                if (replay) {
                    const auto pick=pings && pings->armed ? std::nullopt : click;
                    DrawCupReplayMini(*replay,{box.a,box.b},true,list_.get(),font,focus,pick);
                }
                luojiamaster::cup_sites::Map(list_.get(),{box.a,box.b},blue,ReadCupZones(state),true,font*.86f);
                if (pings) {
                    const ImRect field{box.a,box.b};
                    luojiamaster::ping_ui::DrawMap(list_.get(),field,true,blue,*pings,false,true);
                    if (pings->armed && click && field.Contains(*click)) {
                        const auto uv=luojiamaster::ping_ui::FromFigure((click->x-box.a.x)/field.GetWidth(),
                            (click->y-box.a.y)/field.GetHeight(),true,blue);
                        pings->Place(uv.x,uv.y);
                    }
                }
            } else Text(map_area.Min,"等待场馆地图",font,kMuted);
        }
        DrawLogs({{info.Min.x,map_area.Max.y+gap},info.Max},state,font,gap,click);
        list_->PopClipRect();
    }

    void DrawStatus(const ImRect& info,const State& state,float font,float gap,std::optional<ImVec2> click) {
        list_->PushClipRect(info.Min,info.Max,true);
        float y = info.Min.y;
        const auto scores = DrawCommanderScores(list_.get(), info.Min, info.GetWidth(), font,
                                                state.game_status ? &*state.game_status : nullptr, &state, blue_);
        y += scores.y + font*.65f;
        const auto& dart = state.dart_select_target_status_sync;
        const char* gate = "等待回传";
        if (dart && dart->has_open()) {
            constexpr const char* names[]{"已关闭","开启中","已开启"};
            gate = dart->open()<3 ? names[dart->open()] : "未知状态";
        }
        const std::string line = std::string("飞镖站闸门   ")+gate;
        Text({info.Min.x,y},line.c_str(),font,kMuted);
        y += font*1.4f;
        Text({info.Min.x,y},"空中系统   本席状态待联调",font,kMuted);
        y += font*1.8f;
        if (y < info.Max.y) DrawLogs({{info.Min.x,y},info.Max},state,font,gap,click);
        list_->PopClipRect();
    }

    void WrapLogs(const State& state,float width,float font) {
        if (log_sequence_ == state.next_log_sequence && log_width_ == width && log_font_ == font) return;
        log_sequence_ = state.next_log_sequence;
        log_width_ = width;
        log_font_ = font;
        log_lines_.clear();
        // Merge by arrival sequence. Wrap once on a new message or size change.
        auto vehicle = state.vehicle_logs.rbegin();
        auto system = state.system_logs.rbegin();
        while (vehicle != state.vehicle_logs.rend() || system != state.system_logs.rend()) {
            const bool from_vehicle = vehicle != state.vehicle_logs.rend() &&
                (system == state.system_logs.rend() || vehicle->sequence > system->sequence);
            const auto& entry = from_vehicle ? *vehicle++ : *system++;
            const std::string message = std::string(entry.time)+(from_vehicle ? "  本车  " : "  系统  ")+entry.text;
            const char* p = message.data();
            const char* end = p + message.size();
            while (p < end) {
                const char* line_end = std::find(p,end,'\n');
                const char* wrap = ImGui::GetFont()->CalcWordWrapPosition(font,p,line_end,width);
                log_lines_.push_back({std::string(p,wrap),entry.type});
                p = wrap;
                if (p < end && *p == '\n') ++p;
            }
        }
    }

    void DrawLogs(const ImRect& box,const State& state,float font,float gap,std::optional<ImVec2> click) {
        if (box.GetHeight() < font || box.GetWidth() < font) return;
        list_->PushClipRect(box.Min,box.Max,true);
        list_->AddLine(box.Min,{box.Max.x,box.Min.y},kLine);
        float y = box.Min.y+gap*.45f;
        Text({box.Min.x,y},"比赛日志",font);
        const float step = font*1.42f;
        const int rows = std::max(1,static_cast<int>((box.Max.y-y-step)/step));
        WrapLogs(state,box.GetWidth(),font*.89f);
        const int total = static_cast<int>(log_lines_.size());
        const int max_page = std::max(0,(total-1)/rows);
        log_page_ = std::min(log_page_,max_page);
        if (max_page > 0 && box.GetWidth()>font*14.f) {
            const ImRect newer{box.Max.x-font*5.2f,y,box.Max.x-font*2.7f,y+step};
            const ImRect older{box.Max.x-font*2.4f,y,box.Max.x,y+step};
            if (click && newer.Contains(*click) && log_page_>0) --log_page_;
            if (click && older.Contains(*click) && log_page_<max_page) ++log_page_;
            Text(newer.Min,"较新",font*.9f,log_page_>0 ? IM_COL32_WHITE : kLine);
            Text(older.Min,"较早",font*.9f,log_page_<max_page ? IM_COL32_WHITE : kLine);
        }
        y += step;
        if (!total) Text({box.Min.x,y},"暂无日志",font*.94f,kMuted);
        const int first = log_page_*rows;
        for (int i=first; i<std::min(total,first+rows); ++i) {
            const auto& entry = log_lines_[i];
            const auto ink = entry.type==2 ? IM_COL32(255,161,149,255) :
                             entry.type==1 ? IM_COL32(244,202,130,255) : kMuted;
            Text({box.Min.x,y},entry.text.c_str(),font*.89f,ink);
            y += step;
        }
        list_->PopClipRect();
    }

    ImDrawData draw_data_;
    std::unique_ptr<ImDrawList> list_;
    struct LogLine { std::string text; int type; };
    std::vector<LogLine> log_lines_;
    uint64_t log_sequence_ = 0;
    float log_width_ = 0.f, log_font_ = 0.f;
    uint64_t round_ = 0;
    int focused_ = -1, log_page_ = 0;
    bool commander_ = false, blue_ = false;
    bool show_pings_ = false;
};

} // namespace RoboGo::app
