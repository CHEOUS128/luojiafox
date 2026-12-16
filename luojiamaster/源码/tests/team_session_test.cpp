#include "net/team_session.h"
#include "app/scene_round_clock.h"
#include <iostream>
#include <thread>

namespace {
using namespace std::chrono_literals;
using namespace luojiamaster::field_ping;
using Event = TeamSession::Competition;
using Status = TeamSession::Status;
using Time = TeamSession::Time;
constexpr auto Loopback = TeamSession::Network::Regression;

// Keep checks enabled in Release. The line number also identifies which
// exchange failed when the same seat sends more than one point.
#define REQUIRE(expr) do { if (!(expr)) throw std::runtime_error( \
    "line " + std::to_string(__LINE__) + ": " #expr); } while (false)

// All participants use real, independent loopback sockets. Advance protocol
// time explicitly, leaving a little wall time for the OS to deliver packets.
void Pump(Time& now, std::initializer_list<TeamSession*> seats, int steps = 6,
          std::uint32_t round = 0) {
    for (int step = 0; step < steps; ++step) {
        for (auto* seat : seats) seat->Poll(now, round);
        std::this_thread::sleep_for(2ms);
        now += 130ms;
    }
}

Ping Point(const TeamSession& receiver, int sender, Time now) {
    for (auto point : receiver.Active(now)) if (point.sender == sender) return point;
    throw std::runtime_error("seat " + std::to_string(receiver.Seat()) +
                             " missing point from " + std::to_string(sender));
}

void League() {
    const auto start = std::chrono::floor<std::chrono::milliseconds>(Clock::now());
    Time now = start;
    TeamSession heavy(Event::Ul2027, 1, Loopback, now);
    TeamSession other_team(Event::Ul2027, 103, Loopback, now);
    TeamSession other_event(Event::Uc2027, 3, Loopback, now);
    REQUIRE(heavy.State() == Status::Ready && other_team.State() == Status::Ready &&
            other_event.State() == Status::Ready);
    TeamSession duplicate(Event::Ul2027, 1, Loopback, now);
    REQUIRE(duplicate.State() == Status::Duplicate);
    REQUIRE(!duplicate.Place(Kind::Mark, .4f, .5f, 0, now));
    TeamSession invalid(Event::Ul2027, 9, Loopback, now);
    REQUIRE(invalid.State() == Status::Unavailable);
    REQUIRE(!heavy.Place(Kind::Gather, .3f, .2f, 0, now));
    REQUIRE(!heavy.Place(Kind::Mark, -1, .2f, 0, now));
    REQUIRE(heavy.Sample(3, now));
    REQUIRE(Point(heavy, 3, now).sample);
    Pump(now, {&heavy, &other_team, &other_event});
    REQUIRE(heavy.Online().empty() && !heavy.Paired());

    now = start + 5s;
    TeamSession infantry(Event::Ul2027, 3, Loopback, now);
    REQUIRE(infantry.State() == Status::Ready);
    Pump(now, {&infantry, &heavy, &other_team, &other_event}, 10);
    REQUIRE(heavy.Online() == std::vector<int>{3} && infantry.Online() == std::vector<int>{1});
    REQUIRE(infantry.Origin() == start && heavy.Paired() && infantry.Paired());
    REQUIRE(heavy.Active(now).empty() && !heavy.Sample(3, now));
    REQUIRE(heavy.Place(Kind::Mark, .31f, .78f, 0, now));
    const auto original = Point(heavy, 1, now).id;
    Pump(now, {&heavy, &infantry, &other_team, &other_event});
    REQUIRE(other_team.Active(now).empty() && other_team.Online().empty());
    REQUIRE(other_event.Active(now).empty() && other_event.Online().empty());
    const auto remote = Point(infantry, 1, now);
    REQUIRE(!remote.sample && remote.u == .31f && remote.v == .78f);
    REQUIRE(Point(heavy, 1, now).sent && !Point(heavy, 1, now).DisplayedBy(3));
    REQUIRE(infantry.Displayed(1, remote.id, now));
    REQUIRE(!infantry.Displayed(1, remote.id, now));
    Pump(now, {&infantry, &heavy});
    REQUIRE(Point(heavy, 1, now).DisplayedBy(3) && !Point(heavy, 1, now).SeenBy(3));
    REQUIRE(infantry.Confirm(1, remote.id, now));
    REQUIRE(!infantry.Confirm(1, remote.id, now));
    Pump(now, {&infantry, &heavy});
    REQUIRE(Point(heavy, 1, now).SeenBy(3));

    // Queue an old receipt before replacing the point. The remote board uses
    // its own local ID, so a delayed button press must also be rejected there.
    infantry.Poll(now);
    REQUIRE(heavy.Place(Kind::Mark, .68f, .11f, 0, now));
    Pump(now, {&heavy, &infantry});
    auto current = Point(heavy, 1, now);
    REQUIRE(current.id != original && !current.SeenBy(3) && !current.DisplayedBy(3));
    REQUIRE(!heavy.Withdraw(original, now) && !infantry.Confirm(1, remote.id, now));
    REQUIRE(infantry.Active(now).size() == 1 && Point(infantry, 1, now).u == .68f);
    REQUIRE(heavy.Withdraw(current.id, now));
    Pump(now, {&heavy, &infantry});
    REQUIRE(infantry.Active(now).empty() && heavy.Active(now).empty());
    REQUIRE(infantry.Place(Kind::Mark, .8f, .4f, 0, now));
    Pump(now, {&infantry, &heavy});
    REQUIRE(heavy.Active(now).size() == 1);
    Pump(now, {&infantry, &heavy}, 97);
    REQUIRE(heavy.Active(now).empty() && infantry.Active(now).empty());
    REQUIRE(heavy.Online().size() == 1);
    std::cout << "UL two seats: isolation, sample, sent/displayed/confirmed, replacement, withdrawal, expiry OK\n";
}

void Cup() {
    const auto start = std::chrono::floor<std::chrono::milliseconds>(Clock::now());
    Time now = start;
    TeamSession commander(Event::Uc2027, 109, Loopback, now);
    TeamSession heavy(Event::Uc2027, 101, Loopback, now);
    TeamSession third(Event::Uc2027, 103, Loopback, now);
    auto fourth = std::make_unique<TeamSession>(Event::Uc2027, 104, Loopback, now);
    for (auto* seat : {&commander, &heavy, &third, fourth.get()}) REQUIRE(seat->State() == Status::Ready);
    Pump(now, {&commander, &heavy, &third, fourth.get()}, 10);
    for (auto* seat : {&commander, &heavy, &third, fourth.get()}) REQUIRE(seat->Online().size() == 3);
    REQUIRE(!commander.Place(Kind::Mark, .8f, .4f, 0, now));
    REQUIRE(commander.Place(Kind::Gather, .8f, .4f, 1.25f, now));
    REQUIRE(fourth->Place(Kind::Mark, .05f, .48f, 0, now));
    Pump(now, {&commander, &heavy, &third, fourth.get()});
    const auto before = Point(heavy, 104, now).id;
    for (auto* seat : {&heavy, &third, fourth.get()}) {
        auto p = Point(*seat, 109, now);
        REQUIRE(p.kind == Kind::Gather && p.u == .8f && p.v == .4f && p.height == 1.25f);
        REQUIRE(seat->Displayed(109, p.id, now));
        if (seat != &third) REQUIRE(seat->Confirm(109, p.id, now));
    }
    Pump(now, {&heavy, &third, fourth.get(), &commander});
    auto result = Point(commander, 109, now);
    REQUIRE(result.DisplayedBy(103) && !result.SeenBy(103) && result.SeenBy(101) && result.SeenBy(104));
    fourth.reset();
    Pump(now, {&heavy, &third, &commander}, 17);
    REQUIRE(commander.Online().size() == 2 && heavy.Active(now).size() == 1);
    result = Point(commander, 109, now);
    REQUIRE(result.SeenBy(101) && !result.SeenBy(104) && !result.DisplayedBy(104));
    fourth = std::make_unique<TeamSession>(Event::Uc2027, 104, Loopback, now);
    Pump(now, {&heavy, &third, fourth.get(), &commander}, 10);
    REQUIRE(fourth->Origin() == start && fourth->Online().size() == 3);
    REQUIRE(fourth->Place(Kind::Mark, .58f, .74f, 0, now));
    Pump(now, {&heavy, &third, fourth.get(), &commander});
    REQUIRE(Point(heavy, 104, now).id != before && !heavy.Confirm(104, before, now));

    // Leave the socket open but stop its heartbeat. Other points must survive.
    Pump(now, {&heavy, &third, &commander}, 18);
    REQUIRE(commander.Online().size() == 2 && heavy.Active(now).size() == 1);
    REQUIRE(Point(heavy, 109, now).kind == Kind::Gather);
    fourth.reset();
    now = start + std::chrono::seconds(RoboGo::app::kCupTrialPeriod) - 3s;
    Pump(now, {&heavy, &third, &commander}, 12);
    REQUIRE(third.Place(Kind::Mark, .35f, .61f, 0, now));
    Pump(now, {&heavy, &third, &commander});
    REQUIRE(commander.Active(now).size() == 1 && commander.Round() == 1);
    Pump(now, {&heavy, &third, &commander}, 10);
    REQUIRE(commander.Round() == 2 && third.Round() == 2 && heavy.Round() == 2);
    REQUIRE(commander.Active(now).empty() && heavy.Active(now).empty() && third.Active(now).empty());
    fourth = std::make_unique<TeamSession>(Event::Uc2027, 104, Loopback, now);
    Pump(now, {&heavy, &third, fourth.get(), &commander}, 10);
    REQUIRE(fourth->Round() == 2 && fourth->Origin() == start && fourth->Active(now).empty());
    REQUIRE(fourth->Online().size() == 3);
    std::cout << "UC blue four seats: command, independent receipts, exit, rejoin, timeout, next round, late join OK\n";
}

void DuplicateSeatHandoff() {
    constexpr auto net = TeamSession::Network::OfficialLoopback;
    auto now = Clock::now();
    auto first = std::make_unique<TeamSession>(Event::Uc2027, 109, net, now);
    TeamSession second(Event::Uc2027, 109, net, now);
    TeamSession operator3(Event::Uc2027, 103, net, now);
    Pump(now,{first.get(),&second,&operator3},12,4);
    REQUIRE(second.State() == Status::Duplicate && second.Online().empty());
    REQUIRE(!second.Place(Kind::Gather,.2f,.4f,0,now));
    REQUIRE(first->Place(Kind::Gather,.7f,.6f,0,now));
    Pump(now,{first.get(),&second,&operator3},5,4);
    REQUIRE(operator3.Active(now).size() == 1);
    first.reset();
    Pump(now,{&second,&operator3},28,5);
    REQUIRE(second.State() == Status::Ready && second.Round() == 5);
    REQUIRE(second.Online() == std::vector<int>{103} && operator3.Online() == std::vector<int>{109});
    REQUIRE(second.Active(now).empty() && operator3.Active(now).empty());
    REQUIRE(second.Place(Kind::Gather,.3f,.8f,0,now));
    Pump(now,{&second,&operator3},4,5);
    REQUIRE(operator3.Active(now).size() == 1 && Point(operator3,109,now).u == .3f);
    std::cout << "UC duplicate seat waits, joins new round after release, no stale command OK\n";
}

void OfficialCup() {
    // No connection to any external host. This path uses referee round numbers
    // and the same team packet format, never the timers or data of local playback.
    constexpr auto net = TeamSession::Network::OfficialLoopback;
    auto now = Clock::now();
    TeamSession commander(Event::Uc2027, 9, net, now);
    TeamSession heavy(Event::Uc2027, 1, net, now);
    TeamSession third(Event::Uc2027, 3, net, now);
    auto fourth = std::make_unique<TeamSession>(Event::Uc2027, 4, net, now);
    TeamSession duplicate(Event::Uc2027, 9, net, now);
    TeamSession playback(Event::Uc2027, 9, Loopback, now);
    REQUIRE(duplicate.State() == Status::Duplicate);
    REQUIRE(!commander.Sample(3,now));
    REQUIRE(!commander.Place(Kind::Gather,.1f,.8f,0,now));
    Pump(now,{&commander,&heavy,&third,fourth.get(),&playback});
    REQUIRE(commander.Round() == 0 && commander.Online().empty());
    Pump(now,{&commander,&heavy,&third,fourth.get(),&playback},8,5);
    REQUIRE(commander.Round() == 5 && commander.Online() == std::vector<int>({1,3,4}));
    REQUIRE(playback.Online().empty() && playback.Round() == 1);
    REQUIRE(third.Place(Kind::Mark,.36f,.18f,0,now));
    REQUIRE(commander.Place(Kind::Gather,.6f,.82f,1,now));
    Pump(now,{&commander,&heavy,&third,fourth.get()},5,5);
    for (auto* peer : {&heavy,&third,fourth.get()}) {
        const auto command = Point(*peer,9,now);
        REQUIRE(peer->Displayed(9,command.id,now));
        REQUIRE(peer->Confirm(9,command.id,now));
    }
    auto mark = Point(commander,3,now);
    REQUIRE(commander.Displayed(3,mark.id,now) && commander.Confirm(3,mark.id,now));
    Pump(now,{&commander,&heavy,&third,fourth.get()},5,5);
    for (int seat : {1,3,4}) REQUIRE(Point(commander,9,now).SeenBy(seat));
    REQUIRE(Point(third,3,now).SeenBy(9));
    for (int i=0;i<6;++i) {
        third.Poll(now,6);
        Pump(now,{&commander,&heavy,fourth.get()},1,5);
    }
    REQUIRE(commander.Online() == std::vector<int>({1,4}));
    REQUIRE(commander.Roster()[1].wrong_round && commander.Active(now).size() == 1);
    REQUIRE(commander.Roster()[1].Connected() && !commander.Roster()[1].online);
    REQUIRE(!Point(commander,9,now).SeenBy(3));
    Pump(now,{&commander,&heavy,&third,fourth.get()},7,6);
    REQUIRE(commander.Online().size() == 3 && !commander.Roster()[1].wrong_round);
    REQUIRE(commander.Active(now).empty() && third.Active(now).empty());
    fourth.reset();
    Pump(now,{&commander,&heavy,&third},19,6);
    REQUIRE(commander.Roster()[2].ever_online && !commander.Roster()[2].online);
    REQUIRE(!commander.Roster()[2].Connected());
    fourth = std::make_unique<TeamSession>(Event::Uc2027,4,net,now);
    Pump(now,{&commander,&heavy,&third,fourth.get()},10,6);
    const auto info = commander.Roster()[2];
    REQUIRE(info.seat == 4 && info.online && info.reconnects == 1 && !info.duplicate);
    std::cout << "UC referee loopback: roster, duplicate, receipts both ways, round mismatch, recovery OK\n";
}
}

int main() {
    try {
        League();
        Cup();
        DuplicateSeatHandoff();
        OfficialCup();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "team_session_test: " << e.what() << '\n';
        return 1;
    }
}
