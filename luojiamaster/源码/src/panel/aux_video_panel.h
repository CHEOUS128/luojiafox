#pragma once

#include "panel/cup_map_panel.h"
#include "panel/ping_ui.h"
#include "panel/cup_zone_marks.h"
#include "app/ul_drawing.h"
#include "app/application_types.h"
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
                      bool identify = false,luojiamaster::PingUi* pings = nullptr) {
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
        const float pad = font*.65f;
        const float bar = std::min(size.y*.12f, font*2.5f);
        Text({pad,(bar-font*1.16f)*.5f},commander ? "指挥工作区" : "重装信息屏",font*1.16f);
        const char* source = local_trial ? (blue ? "蓝方 · 本地测试" : "红方 · 本地测试")
                                        : (blue ? "蓝方 · 正式比赛" : "红方 · 正式比赛");
        Text({pad+font*7.f,(bar-font)*.5f}, source, font, kMuted);
        list_->AddLine({pad,bar},{size.x-pad,bar},kLine);
        float top = bar+pad;
        if (pings) {
            const float button_width = font*5.4f;
            const ImRect summary_button{size.x-pad-button_width,pad*.4f,size.x-pad,bar-pad*.4f};
            const std::string button = std::string(show_pings_ ? "收起标点" : "标点")+" ("+std::to_string(pings->active.size())+")";
            if (Button(summary_button,button.c_str(),font,click)) show_pings_=!show_pings_;
            const float summary_x=font*16.f;
            if (const auto* latest=luojiamaster::ping_ui::Latest(*pings); latest && summary_button.Min.x>summary_x+font*6.f) {
                list_->PushClipRect({summary_x,0}, {summary_button.Min.x-pad,bar},true);
                Text({summary_x,(bar-font)*.5f},luojiamaster::ping_ui::Summary(*pings,*latest).c_str(),
                     font,luojiamaster::ping_ui::Color(latest->kind));
                list_->PopClipRect();
            }
            if (show_pings_) top=DrawPingList(*pings,top,size.x-pad,font,pad,click);
        }
        const ImRect body{pad,top,size.x-pad,size.y-pad};
        if (body.GetWidth()>4*pad && body.GetHeight()>4*pad) {
            std::array<ImRect,3> tiles;
            ImRect info;
            Layout(body,pad,commander,tiles,info);
            const int count = commander ? 3 : 2;
            const int first = commander ? 0 : 1;
            if (click) {
                if (focused_ >= 0 && body.Contains(*click)) {
                    focused_ = -1;
                    click.reset();  // Returning to the overview consumes the video click.
                }
                else for (int i=0; i<count; ++i) {
                    if (tiles[i].Contains(*click)) { focused_ = i; break; }
                }
            }
            if (focused_ < 0) {
                if (commander) DrawStatus(info,state,font,pad,click);
                else DrawHeavy(info,map,replay,state,blue,font,pad,click,pings);
            }
            ImGui::PushFont(nullptr,ImGui::GetStyle().FontSizeBase*font / ImGui::GetFontSize());
            constexpr std::array<int,3> seats{1,3,4};
            for (int i=0; i<count; ++i) {
                if (focused_ >= 0 && focused_ != i) continue;
                const int id = (blue ? 100 : 0) + seats[first+i];
                const int slot = ReplaySlotFor(teammates,id);
                TeammatePeerView waiting{};
                waiting.label = net::TeamSeatName(Competition::Uc2027,id);
                const auto& peer = slot >= 0 ? teammates.peers[slot] : waiting;
                ImRect tile = focused_ == i ? body : tiles[i];
                list_->AddRectFilled(tile.Min,tile.Max,IM_COL32(8,13,17,255),pad*.38f);
                tile.Expand(-pad*.5f);
                DrawTeammateTile(list_.get(),peer,tile,1.f,true);
            }
            ImGui::PopFont();
        }
        if (identify) {
            list_->AddRectFilled({0,0},{font*11.f,font*2.25f},IM_COL32(18,38,47,250));
            Text({pad,pad*.4f},"桌边信息屏",font*1.6f);
        }
        list_->PopTexture();
        list_->PopClipRect();
        draw_data_.Clear();
        draw_data_.DisplaySize = size;
        draw_data_.FramebufferScale = {1,1};
        draw_data_.AddDrawList(list_.get());
        draw_data_.Valid = true;
        return &draw_data_;
    }

private:
    static constexpr ImU32 kMuted = IM_COL32(169,187,197,255);
    static constexpr ImU32 kLine = IM_COL32(62,80,90,255);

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
            Text({pad,top},ui.connected ? "暂无队内标点" : "等待房间连接",font,kMuted);
            return top+step;
        }
        for (const auto& ping : ui.active) {
            const ImRect action{right-5.f*font,top,right,top+step-pad*.3f};
            list_->PushClipRect({pad,top},{action.Min.x-pad,top+step},true);
            Text({pad,top+font*.25f},luojiamaster::ping_ui::Summary(ui,ping).c_str(),
                 font,luojiamaster::ping_ui::Color(ping.kind));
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
                   const State& state,bool blue,float font,float gap,std::optional<ImVec2> click,luojiamaster::PingUi* pings) {
        const char* legend = replay && replay->Local() ?
            "位置 · 本地样例" : "正式位置待接入";
        Text(info.Min,blue ? "全场地图 · 蓝方" : "全场地图 · 红方",font);
        Text({info.Min.x,info.Min.y+font*1.28f},legend,font*.84f,kMuted);
        if (pings && pings->connected && map.IsReady()) {
            const ImRect mark{info.Max.x-4.5f*font,info.Min.y,info.Max.x,info.Min.y+1.65f*font};
            if (Button(mark,pings->armed ? "取消" : "标点",font,click)) {
                if (pings->armed) pings->Cancel();
                else pings->armed=luojiamaster::field_ping::Kind::Mark;
            }
        }
        const ImRect map_area{{info.Min.x,info.Min.y+font*2.45f},
                              {info.Max.x,info.Min.y+info.GetHeight()*.63f}};
        if (map_area.GetHeight()>1.f) {
            if (map.IsReady()) {
                const auto box = ul_drawing::Fit(map_area.Min,map_area.Max,map.size.x/map.size.y);
                const ImVec2 uv0 = blue ? ImVec2{1,1} : ImVec2{0,0};
                const ImVec2 uv1{1.f-uv0.x,1.f-uv0.y};
                list_->AddImage(map.texture_ref,box.a,box.b,uv0,uv1);
                if (replay && replay->Local()) DrawCupReplayMini(*replay,{box.a,box.b},true,list_.get(),font);
                luojiamaster::cup_sites::Map(list_.get(),{box.a,box.b},blue,ReadCupZones(state),true,font*.86f);
                if (pings) {
                    const ImRect field{box.a,box.b};
                    luojiamaster::ping_ui::DrawMap(list_.get(),field,true,blue,*pings,false);
                    if (pings->armed && click && field.Contains(*click)) {
                        const auto uv=luojiamaster::ping_ui::FromFigure((click->x-box.a.x)/field.GetWidth(),
                            (click->y-box.a.y)/field.GetHeight(),true,blue);
                        pings->Place(uv.x,uv.y);
                    }
                }
            } else Text(map_area.Min,"等待场馆地图",font,kMuted);
        }
        DrawLogs({{info.Min.x,map_area.Max.y+gap},info.Max},state,font,gap,click);
    }

    void DrawStatus(const ImRect& info,const State& state,float font,float gap,std::optional<ImVec2> click) {
        list_->PushClipRect(info.Min,info.Max,true);
        float y = info.Min.y;
        Text({info.Min.x,y},"岗位状态",font);
        y += font*1.65f;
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
