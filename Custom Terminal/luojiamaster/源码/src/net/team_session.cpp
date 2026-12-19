#include "net/team_session.h"
#include "net/teammate_link.h"
#include "app/scene_round_clock.h"
#include <bit>
#include <random>

namespace luojiamaster::field_ping {
namespace {
using namespace std::chrono_literals;
using namespace RoboGo::app;
using Udp = boost::asio::ip::udp;
using Ip = boost::asio::ip::address_v4;
using Error = boost::system::error_code;
using Time = Clock::time_point;
using Network = TeamSession::Network;
constexpr auto Interval = 120ms;
constexpr auto Timeout = 1800ms;
constexpr auto MaxAge = std::chrono::duration_cast<std::chrono::milliseconds>(Lifetime).count();
constexpr std::uint8_t Shown = 1, Accepted = 2, Leaving = 4;
constexpr std::uint32_t Magic = 0x4c4a5001; // LJP, protocol 1
using Packet = std::array<std::uint8_t,65>;

template<class Number>
void Write(Packet& p,int offset,Number x) {
    for (int i = int(sizeof(x))-1; i >= 0; --i) {
        p[offset+i] = static_cast<std::uint8_t>(x);
        x >>= 8;
    }
}
template<class Number = std::uint32_t>
Number Read(const Packet& p,int offset) {
    Number x = 0;
    for (size_t i = 0; i < sizeof(x); ++i) x = (x << 8) | p[offset+i];
    return x;
}

bool Allowed(Competition event,int id) {
    return SeatIndex(id) >= 0 && (event == Competition::Uc2027 ||
        (event == Competition::Ul2027 && (id%100 == 1 || id%100 == 3)));
}

bool TrialClock(Network network) {
    return network == Network::Rehearsal || network == Network::Regression;
}

std::uint16_t Port(Network network, Competition event, int seat) {
    return static_cast<std::uint16_t>(47800 + 16 * int(network) +
        (event == Competition::Uc2027 ? 8 : 0) + SeatIndex(seat));
}

std::uint64_t Ticket() {
    static std::mt19937_64 random(std::random_device{}());
    return random() | 1u;
}

std::uint32_t TrialRound(Competition event, Time start, Time now) {
    const int length = event == Competition::Ul2027 ? kTrialRoundSeconds : kCupTrialPeriod;
    return 1u + static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(now-start).count()/length);
}

std::uint64_t Stamp(Time start) {
    return std::chrono::duration_cast<std::chrono::microseconds>(start.time_since_epoch()).count();
}
Time FromStamp(std::uint64_t usec) {
    return Time{std::chrono::duration_cast<Clock::duration>(std::chrono::microseconds(usec))};
}

struct Peer {
    int id;
    Ip address{};
    std::uint64_t challenge = Ticket(), echo = 0;
    std::uint32_t seq = 0, remote_mark = 0;
    Time heard{};
    Time conflict_until{};
    bool online = false, ever_online = false, wrong_round = false;
    unsigned reconnects = 0;
    explicit Peer(int seat) : id(seat) {}
    bool Usable() const { return online && !wrong_round && conflict_until == Time{}; }
    void Disconnect() {
        Peer next(id);
        next.ever_online = ever_online;
        next.reconnects = reconnects;
        *this = next;
    }
};
}

struct TeamSession::Transport {
    boost::asio::io_context io;
    Udp::socket socket{io};
    std::vector<Ip> destinations;
    std::vector<Peer> peers;
    std::uint32_t serial = 0;
    Time due{}, announce_at{}, conflict_until{}, retry_at{};

    Status Bind(Network network, Competition event, int seat, Time now) {
        retry_at = now + 1s;
        Error ec;
        if (socket.is_open()) socket.close(ec);
        socket.open(Udp::v4(),ec);
        if (ec) return Status::Unavailable;
        socket.non_blocking(true,ec);
        if (ec) return Status::Unavailable;
        for (std::size_t i = 0; i < destinations.size(); ++i) {
            socket.bind({destinations[i],Port(network,event,seat)},ec);
            if (!ec) {
                if (network == Network::TeamCable) destinations.erase(destinations.begin()+i);
                return Status::Ready;
            }
            if (ec == boost::asio::error::address_in_use) return Status::Duplicate;
        }
        return Status::Unavailable;
    }
};

TeamSession::TeamSession(Competition event, int seat, Network network, Time start)
    : event_(event), seat_(seat), network_(network), origin_(FromStamp(Stamp(start))),
      transport_(std::make_unique<Transport>()) {
    if (!Allowed(event,seat)) return;
    auto& t = *transport_;
    const bool local = network != Network::TeamCable;
    if (local) {
        t.destinations.push_back(Ip::loopback());
        if (TrialClock(network)) round_ = 1;
    } else {
        for (const auto* host : RoboGo::net::kTeamHosts)
            t.destinations.push_back(boost::asio::ip::make_address_v4(host));
    }
    for (int other : Seats)
        if (other/100 == seat/100 && other != seat && Allowed(event,other))
            t.peers.emplace_back(other);
    status_ = t.Bind(network,event,seat,start);
}

TeamSession::~TeamSession() {
    if (status_ == Status::Ready) Send(Clock::now(),true);
}

void TeamSession::ChangeRound(Time origin,std::uint32_t next) {
    if (next == round_ && origin == origin_) return;
    origin_ = origin;
    round_ = next;
    board_.Clear();
    for (auto& peer : transport_->peers) {
        peer.remote_mark = 0;
        if (peer.online && !TrialClock(network_)) peer.wrong_round = true;
    }
    transport_->due = {};
}

void TeamSession::Send(Time now, bool goodbye) {
    auto& t = *transport_;
    if (status_ != Status::Ready || (!goodbye && now < t.due)) return;
    t.due = now + Interval;
    // Only the other dedicated addresses receive the empty seat announcement.
    // A second computer using this seat must not receive points or receipts.
    if (network_ == Network::TeamCable && !goodbye && now >= t.announce_at) {
        Packet claim{};
        Write(claim,0,Magic);
        claim[4] = event_ == Competition::Ul2027 ? 1 : 2;
        claim[5] = claim[6] = static_cast<std::uint8_t>(seat_);
        for (auto address : t.destinations) {
            Error ec;
            t.socket.send_to(boost::asio::buffer(claim),{address,Port(network_,event_,seat_)},0,ec);
        }
        t.announce_at = now + 500ms;
    }
    if (seat_conflict_) return;
    auto* mine = board_.Current(seat_,now);
    for (const auto& peer : t.peers) {
        Packet p{};
        Write(p,0,Magic);
        p[4] = event_ == Competition::Ul2027 ? 1 : 2;
        p[5] = static_cast<std::uint8_t>(seat_);
        p[6] = static_cast<std::uint8_t>(peer.id);
        p[7] = goodbye ? Leaving : 0;
        Write(p,8,peer.challenge);
        Write(p,16,peer.echo);
        Write(p,24,++t.serial);
        Write(p,28,round_);
        if (TrialClock(network_)) Write(p,32,Stamp(origin_));
        if (peer.Usable() && !goodbye) {
            if (mine) {
                Write(p,40,mine->id);
                Write(p,44,static_cast<std::uint32_t>(std::max<std::int64_t>(0,
                    std::chrono::duration_cast<std::chrono::milliseconds>(now-mine->created).count())));
                Write(p,48,std::bit_cast<std::uint32_t>(mine->u));
                Write(p,52,std::bit_cast<std::uint32_t>(mine->v));
                Write(p,56,std::bit_cast<std::uint32_t>(mine->height));
                p[60] = static_cast<std::uint8_t>(mine->kind);
            }
            if (const auto* point = board_.Current(peer.id,now); point && !point->sample) {
                if (point->DisplayedBy(seat_)) p[7] |= Shown;
                if (point->SeenBy(seat_)) p[7] |= Accepted;
                Write(p,61,peer.remote_mark);
            }
        }
        for (auto address : t.destinations) {
            if (peer.online && peer.address != address) continue;
            Error ec;
            auto n = t.socket.send_to(boost::asio::buffer(p),{address,Port(network_,event_,peer.id)},0,ec);
            if (!ec && n == p.size() && peer.Usable() && mine && !goodbye) mine->sent = true;
        }
    }
}

void TeamSession::Receive(Time now) {
    auto& t = *transport_;
    // Fixed work budget. An unavailable or noisy teammate must not stall rendering.
    for (int count=0; count<32; ++count) {
        Packet p{};
        Udp::endpoint from;
        Error ec;
        const auto n=t.socket.receive_from(boost::asio::buffer(p),from,0,ec);
        if (ec == boost::asio::error::would_block || ec == boost::asio::error::try_again) break;
        if (ec || n!=p.size() || Read(p,0)!=Magic || p[4]!=(event_==Competition::Ul2027?1:2) ||
            p[6]!=seat_ || p[7]>Leaving || !from.address().is_v4() ||
            !std::ranges::count(t.destinations,from.address().to_v4())) continue;
        if (network_ == Network::TeamCable && p[5] == seat_ && from.port() == Port(network_,event_,seat_)) {
            if (!seat_conflict_) {
                board_.Clear();
                for (auto& peer : t.peers) peer.Disconnect();
            }
            seat_conflict_ = true;
            t.conflict_until = now + Timeout;
            continue;
        }
        if (seat_conflict_) continue;
        auto it=std::ranges::find(t.peers,p[5],&Peer::id);
        if (it==t.peers.end() || from.port()!=Port(network_,event_,it->id)) continue;
        auto& peer=*it;
        const auto challenge=Read<std::uint64_t>(p,8);
        const auto echo=Read<std::uint64_t>(p,16);
        const auto seq=Read(p,24);
        if (!challenge) continue;
        if (peer.online && from.address()!=peer.address) {
            peer.conflict_until = now + Timeout;
            peer.remote_mark = 0;
            board_.ForgetSeat(peer.id);
            continue;
        }
        if (peer.online && peer.echo!=challenge) continue;
        if (peer.echo!=challenge) {
            peer.echo=challenge;
            peer.seq=0;
            t.due={};
        }
        if (echo!=peer.challenge || seq<=peer.seq) continue;
        peer.seq=seq;
        if (p[7]==Leaving) {
            board_.ForgetSeat(peer.id);
            peer.Disconnect();
            continue;
        }
        const auto round=Read(p,28);
        const auto stamp=Read<std::uint64_t>(p,32);
        if (TrialClock(network_)) {
            // steady_clock has the same origin across processes on this machine.
            // Never compare clocks from different computers.
            if (!stamp || stamp>Stamp(now) || Stamp(now)-stamp>86'400'000'000ULL) continue;
            if (stamp<Stamp(origin_)) {
                const auto start=FromStamp(stamp);
                ChangeRound(start,TrialRound(event_,start,now));
            }
            if (stamp!=Stamp(origin_)) continue;
        } else if (stamp) continue;
        if (!round || !round_ || round!=round_) {
            peer.wrong_round = true;
            peer.heard = now;
            peer.remote_mark = 0;
            board_.ForgetSeat(peer.id);
            continue;
        }
        const auto wire_id=Read(p,40), age=Read(p,44);
        const auto u=std::bit_cast<float>(Read(p,48)), v=std::bit_cast<float>(Read(p,52));
        const auto height=std::bit_cast<float>(Read(p,56));
        const Kind kind=static_cast<Kind>(p[60]);
        if (wire_id && (age>=MaxAge || !Valid(kind,u,v,height) ||
             ((peer.id%100==9) == (kind==Kind::Mark)))) continue;
        if (!peer.online) {
            peer.address=from.address().to_v4();
            peer.online=true;
            if (peer.ever_online) ++peer.reconnects;
            peer.ever_online=true;
            if (!paired_) {
                for (const auto& mark : board_.Active(now))
                    if (mark.sample) board_.ForgetSeat(mark.sender);
                paired_=true;
            }
            t.due={};
        }
        peer.heard=now;
        peer.wrong_round=false;
        if (!peer.Usable()) continue;
        // Only the author can replace or withdraw their point. Local IDs never
        // repeat on reconnect, even when the remote program restarts at ID 1.
        if (wire_id!=peer.remote_mark) {
            peer.remote_mark=wire_id;
            if (wire_id) board_.Place(peer.id,kind,u,v,height,now-std::chrono::milliseconds(age));
            else if (auto* old=board_.Current(peer.id,now)) board_.Withdraw(peer.id,old->id,now);
        }
        const auto receipt=Read(p,61);
        if (p[7]&Shown) board_.Display(peer.id,seat_,receipt,now);
        if (p[7]&Accepted) board_.Confirm(peer.id,seat_,receipt,now);
    }
}

void TeamSession::Poll(Time now,std::uint32_t official_round) {
    if (TrialClock(network_)) ChangeRound(origin_,TrialRound(event_,origin_,now));
    else ChangeRound(origin_,official_round);
    // Only retry a seat that has never held this port. A blocked window has
    // never sent a mark, received a packet, or borrowed another seat's clock.
    if (status_!=Status::Ready && !transport_->destinations.empty() && now>=transport_->retry_at)
        status_ = transport_->Bind(network_,event_,seat_,now);
    if (status_!=Status::Ready) return;
    Receive(now);
    if (seat_conflict_ && now >= transport_->conflict_until) seat_conflict_ = false;
    for (auto& peer: transport_->peers) {
        if (now >= peer.conflict_until) peer.conflict_until = {};
        if ((peer.online || peer.wrong_round) && now-peer.heard>Timeout) {
            board_.ForgetSeat(peer.id);
            peer.Disconnect();
        }
    }
    Send(now);
}

std::vector<int> TeamSession::Online() const {
    std::vector<int> result;
    for (const auto& peer: transport_->peers) if (peer.Usable()) result.push_back(peer.id);
    return result;
}

std::vector<TeamSession::PeerInfo> TeamSession::Roster() const {
    std::vector<PeerInfo> result;
    for (const auto& peer : transport_->peers)
        result.push_back({peer.id,peer.Usable(),peer.ever_online,peer.reconnects,
                          peer.wrong_round,peer.conflict_until!=Time{}});
    return result;
}

bool TeamSession::Place(Kind kind,float u,float v,float height,Time now) {
    if (!round_ || State()!=Status::Ready || ((seat_%100==9)==(kind==Kind::Mark)) ||
        !board_.Place(seat_,kind,u,v,height,now)) return false;
    transport_->due={};
    return true;
}

bool TeamSession::Sample(int sender,Time now) {
    if (!TrialClock(network_) || status_!=Status::Ready || paired_ || sender==seat_ ||
        sender/100!=seat_/100 || !Allowed(event_,sender) || !board_.Place(sender,Kind::Mark,.54f,.42f,0,now)) return false;
    board_.Current(sender,now)->sample=true;
    return true;
}

bool TeamSession::Displayed(int sender,std::uint32_t id,Time now) {
    if (!board_.Display(seat_,sender,id,now)) return false;
    transport_->due={};
    return true;
}

bool TeamSession::Confirm(int sender,std::uint32_t id,Time now) {
    if (!board_.Confirm(seat_,sender,id,now)) return false;
    transport_->due={};
    return true;
}

bool TeamSession::Withdraw(std::uint32_t id,Time now) {
    if (!board_.Withdraw(seat_,id,now)) return false;
    transport_->due={};
    return true;
}
} // namespace luojiamaster::field_ping
