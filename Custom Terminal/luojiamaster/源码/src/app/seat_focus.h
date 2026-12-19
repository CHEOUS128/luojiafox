#pragma once

namespace luojiamaster {

// Local UI state shared by both windows. Never sent as a team ping.
// Use the full seat identity, not the changing order of available video frames.
struct SeatFocus {
    int viewer = 0;
    int selected = 0;

    void Reset(int seat) { viewer = seat; Clear(); }
    void Clear() { selected = 0; }
    bool Is(int seat) const { return selected != 0 && selected == seat; }
    bool CanSelect(int seat) const {
        const int role = seat % 100;
        return viewer > 0 && viewer != seat && seat / 100 == viewer / 100 &&
               (role == 1 || role == 3 || role == 4);
    }
    bool Select(int seat) {
        if (!CanSelect(seat) || Is(seat)) return false;
        selected = seat;
        return true;
    }
};

} // namespace luojiamaster
