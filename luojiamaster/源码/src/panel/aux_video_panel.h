#pragma once

#include "app/application_types.h"
#include "panel/teammate_panel.h"

namespace RoboGo::app {

// Only references textures uploaded for the main window during this frame.
class AuxVideoPanel {
public:
    void Reset() {
        draw_data_.Clear();
        list_.reset();
        focused_ = -1;
        native_size_ = false;
    }

    ImDrawData* Build(ImVec2 size, bool commander, bool blue,
                      const TextureView& industrial, bool industrial_ready,
                      const TeammateViewState& teammates, std::optional<ImVec2> click = {},
                      bool identify = false) {
        if (size.x < 1.f || size.y < 1.f) return nullptr;
        if (commander_ != commander || blue_ != blue) Reset();
        commander_ = commander;
        blue_ = blue;
        if (!list_) list_ = std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData());
        list_->_ResetForNewFrame();
        list_->PushClipRect({0,0}, size);
        list_->PushTexture(ImGui::GetIO().Fonts->TexRef);
        list_->AddRectFilled({0,0}, size, IM_COL32(15,19,23,255));
        const float font = std::clamp(std::min(size.x,size.y) / 39.f, 13.f, 34.f);
        const ImRect screen{{0,0}, size};
        if (!commander) {
            if (click && screen.Contains(*click)) native_size_ = !native_size_;
            if (industrial_ready && industrial.IsReady()) {
                DrawImage(industrial,screen,false,native_size_);
                Label({font * .6f,font * .5f}, native_size_ ? "工业相机 · 原始像素" : "工业相机 · 适应窗口",font);
            } else {
                Center(screen,"等待工业相机画面",font);
            }
        } else {
            const auto tiles = Tiles(size,font);
            if (click && screen.Contains(*click)) {
                if (focused_ >= 0) focused_ = -1;
                else for (int i = 0; i < 3; ++i) {
                    if (tiles[i].Contains(*click)) { focused_ = i; break; }
                }
            }
            constexpr std::array<int,3> roles{1,3,4};
            constexpr std::array<const char*,3> red{"红方 重装 1 号","红方 步兵 3 号","红方 步兵 4 号"};
            constexpr std::array<const char*,3> blue_labels{"蓝方 重装 1 号","蓝方 步兵 3 号","蓝方 步兵 4 号"};
            for (int i = 0; i < 3; ++i) {
                if (focused_ >= 0 && focused_ != i) continue;
                const ImRect tile = focused_ == i ? screen : tiles[i];
                const int id = roles[i] + (blue ? 100 : 0);
                const auto end = teammates.peers.begin() + std::clamp(teammates.count,0,3);
                const auto peer = std::find_if(teammates.peers.begin(),end,
                    [id](const TeammatePeerView& view) { return view.robot_id == id; });
                list_->PushClipRect(tile.Min,tile.Max,true);
                list_->AddRectFilled(tile.Min,tile.Max,IM_COL32(7,10,13,255));
                TextureView image{};
                if (peer != end) image = {peer->texture_ref,peer->texture_size};
                if (peer != end && !peer->paused && peer->display_ready && image.IsReady()) {
                    DrawImage(image,tile,peer->frame_inverted,false);
                    if (!peer->live) Center(tile,"画面暂停",font);
                } else {
                    Center(tile,"等待队友画面",font);
                }
                Label({tile.Min.x + font * .55f,tile.Min.y + font * .45f},
                      (blue ? blue_labels : red)[i],font);
                list_->PopClipRect();
            }
        }
        if (identify) Label({font * .6f, font * 2.5f},"副屏",font * 1.6f);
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
    static std::array<ImRect,3> Tiles(ImVec2 size,float font) {
        const float gap = std::min({font * .36f,size.x * .015f,size.y * .015f});
        if (size.x >= size.y) {
            const float w = (size.x-gap)*.5f, h = (size.y-gap)*.5f;
            const float x = (size.x-w)*.5f;
            return {ImRect{0,0,w,h},ImRect{w+gap,0,size.x,h},ImRect{x,h+gap,x+w,size.y}};
        }
        const float h = (size.y-2.f*gap)/3.f;
        return {ImRect{0,0,size.x,h},ImRect{0,h+gap,size.x,2*h+gap},ImRect{0,2*h+2*gap,size.x,size.y}};
    }

    void DrawImage(const TextureView& image,const ImRect& tile,bool invert,bool native) {
        float scale = native ? 1.f : std::min(tile.GetWidth()/image.size.x,tile.GetHeight()/image.size.y);
        ImVec2 half{image.size.x * scale * .5f,image.size.y * scale * .5f};
        const ImVec2 center = tile.GetCenter();
        const ImVec2 a{std::floor(center.x-half.x),std::floor(center.y-half.y)};
        const ImVec2 b{a.x+2.f*half.x,a.y+2.f*half.y};
        list_->AddImage(image.texture_ref,a,b,invert ? ImVec2{1,1} : ImVec2{0,0},
                                            invert ? ImVec2{0,0} : ImVec2{1,1});
    }

    void Label(ImVec2 pos,const char* text,float font) {
        auto* face = ImGui::GetFont();
        const ImVec2 extent = face->CalcTextSizeA(font,FLT_MAX,0,text);
        const float pad = font * .22f;
        list_->AddRectFilled({pos.x-pad,pos.y-pad},{pos.x+extent.x+pad,pos.y+extent.y+pad},
                             IM_COL32(12,16,19,196),pad);
        list_->AddText(face,font,pos,IM_COL32(238,240,242,255),text);
    }

    void Center(const ImRect& tile,const char* text,float font) {
        const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(font,FLT_MAX,0,text);
        const ImVec2 center = tile.GetCenter();
        Label({center.x - extent.x * .5f,center.y - extent.y * .5f},text,font);
    }

    ImDrawData draw_data_;
    std::unique_ptr<ImDrawList> list_;
    int focused_ = -1;
    bool native_size_ = false, commander_ = false, blue_ = false;
};

} // namespace RoboGo::app
