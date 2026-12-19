#pragma once
#include "app/field_ping.h"
#include "app/application_types.h"

namespace luojiamaster::field_ping {
// One socket per seat, driven by the UI thread. A snapshot names only its
// author's current point and the receipt for its *recipient's* current point.
class TeamSession {
public:
    using Time = Clock::time_point;
    using Competition = RoboGo::app::Competition;
    enum class Status { Ready, Duplicate, Unavailable };
    enum class Network { Rehearsal, TeamCable, Regression, OfficialLoopback };
    struct PeerInfo {
        int seat;
        bool online, ever_online;
        unsigned reconnects;
        bool wrong_round, duplicate;
        // A teammate can remain connected while the two clocks cross a round boundary.
        bool Connected() const { return online || (ever_online && wrong_round && !duplicate); }
    };
    TeamSession(Competition event, int seat, Network network, Time start);
    ~TeamSession();
    TeamSession(const TeamSession&) = delete;
    TeamSession& operator=(const TeamSession&) = delete;
    void Poll(Time now, std::uint32_t official_round = 0);
    bool Place(Kind kind,float u,float v,float height,Time now = Clock::now());
    bool Sample(int sender, Time now = Clock::now());
    bool Displayed(int sender,std::uint32_t id,Time now = Clock::now());
    bool Confirm(int sender,std::uint32_t id,Time now = Clock::now());
    bool Withdraw(std::uint32_t id,Time now = Clock::now());
    std::vector<Ping> Active(Time now = Clock::now()) const { return board_.Active(now); }
    std::vector<int> Online() const;
    std::vector<PeerInfo> Roster() const;
    Time Origin() const { return origin_; }
    std::uint32_t Round() const { return round_; }
    int Seat() const { return seat_; }
    Status State() const { return seat_conflict_ ? Status::Duplicate : status_; }
    bool Paired() const { return paired_; }
private:
    struct Transport;
    Competition event_;
    int seat_;
    Network network_;
    Time origin_;
    std::uint32_t round_ = 0;
    bool paired_ = false;
    bool seat_conflict_ = false;
    Status status_ = Status::Unavailable;
    Board board_;
    std::unique_ptr<Transport> transport_;
    void ChangeRound(Time origin, std::uint32_t round);
    void Send(Time now, bool goodbye = false);
    void Receive(Time now);
};
}
