#include "app/seat_focus.h"
#include "app/match_access.h"
#include "app/seat_layout.h"

#include <chrono>
#include <iostream>

int main() {
    using namespace luojiamaster;
    static_assert(SourceSeat(9)==6 && SourceSeat(109)==106 && SourceSeat(103)==103);
    static_assert(SeatGate(true,109,109,true)==Gate::Mismatch && SeatGate(true,109,6,true)==Gate::Mismatch);
    static_assert(SeatGate(true,109,106,true)==Gate::Ready && SeatGate(true,3,3,true)==Gate::Ready);
    static_assert(SeatGate(true,3,0,true)==Gate::NoIdentity && SeatGate(false,3,3,true)==Gate::Offline);
    static_assert(SeatGate(true,3,3,false)==Gate::NoRound && SeatGate(true,4,104,true)==Gate::Mismatch);
    static_assert(LocalEndpoint("127.0.0.1") && LocalEndpoint("::1") && !LocalEndpoint("192.168.12.3"));
    PointerPulse pulse;
    const auto enter = PointerPulse::Clock::now();
    if (pulse.Update(1,enter)>0.f || pulse.Update(2,enter)!=1.f ||
        pulse.Update(2,enter+std::chrono::milliseconds(420))>0.f ||
        pulse.Update(0,enter)>0.f || pulse.Update(1,enter)>0.f) return 21;
    MapPeek peek;
    const auto press=MapPeek::Clock::now();
    const auto later=press+std::chrono::milliseconds(300);
    if (peek.Release(true,false,false,false,press) || peek.Release(false,true,true,false,press) ||
        peek.Release(true,false,false,false,press) || !peek.Release(false,true,true,false,later) ||
        peek.Release(true,false,false,false,press) || peek.Release(false,false,true,true,press) ||
        peek.Release(false,true,true,false,later)) return 20;
    std::cout<<"Seat gate: both sides, no radar alias, disconnected, wrong ID, round wait and map hold OK\n";
    using namespace luojiamaster;
    namespace util=RoboGo::platform_util;
    namespace fs=std::filesystem;
    SeatFocus focus;
    for (int team : {0,100}) for (int role : {1,3,4,9}) {
        focus.Reset(team+role);
        if (focus.selected || focus.Select(team+role) || focus.Select(100-team+4) ||
            focus.Select(team+7) || focus.Select(team+9)) return 1;
        const int other=team+(role==4 ? 3 : 4);
        if (!focus.Select(other) || !focus.Is(other) || focus.Select(other) ||
            focus.Select(0) || !focus.Is(other)) return 2;
        focus.Clear();
        if (focus.Is(other) || focus.Is(0)) return 3;
        focus.Select(other);
    }
    std::cout << "Seat focus: both teams, identity, selection and reset OK\n";

    SeatLayout layout{true, false, true, "Front", "Side"};
    if (!layout.Matches({{"Side"},{"Front"}}) || layout.Matches({{"Front"}}) ||
        layout.Matches({{"Front"},{"Other"}}) || layout.Matches({{"X"},{"Side"},{"Front"}}) ||
        SeatLayout{}.Matches({{""},{""}})) return 4;
    auto dir=fs::temp_directory_path()/util::PathFromUtf8("屏幕布局-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    auto file=dir/"layout";
    const auto path=util::PathToUtf8(file);
    if (!layout.Write(path)) return 5;
    auto saved=SeatLayout::Read(path);
    if (!saved.split || saved.panorama || !saved.compact || saved.front!="Front" || saved.side!="Side") return 6;
    { auto out=util::OpenUtf8Output(path); out << "111\nFront\n"; }
    if (SeatLayout::Read(path).split) return 7;
    fs::remove(file);
    fs::remove(dir);
    std::cout << "Seat layout: paired displays, missing display, changed display, UTF8 path and bad file OK\n";
}
