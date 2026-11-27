#include "app/trial_room.h"
#include <boost/asio.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>

namespace luojiamaster::trial_room {
namespace {
using boost::asio::ip::udp;
using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;
using namespace std::chrono_literals;
constexpr std::size_t header = 24, chunk = 1400, max_frame = 128 * 1024;
constexpr auto lease = 1800ms;
enum Kind : std::uint8_t { Hello = 1, Ack, Busy, Mismatch, Leave, Media, Roster };
// Eight seats, zero broadcasts. Route exclusively to test computers on the same side.
constexpr std::array seats{1,3,4,9,101,103,104,109};
constexpr std::size_t roster_size=header+8+4*seats.size();
int Index(int id) {
    const auto iter = std::find(seats.begin(), seats.end(), id);
    return iter == seats.end() ? -1 : static_cast<int>(iter - seats.begin());
}
bool ValidSeat(bool league, int id) {
    return Index(id) >= 0 && (!league || id % 100 == 1 || id % 100 == 3);
}
bool Private(const boost::asio::ip::address_v4& address) {
    auto a = address.to_bytes();
    return a[0] == 127 || a[0] == 10 || (a[0] == 192 && a[1] == 168)
        || (a[0] == 172 && a[1] >= 16 && a[1] <= 31) || (a[0] == 169 && a[1] == 254);
}
std::uint32_t Get(View b, std::size_t p) {
    return (std::uint32_t(b[p]) << 24) | (std::uint32_t(b[p+1]) << 16)
         | (std::uint32_t(b[p+2]) << 8) | b[p+3];
}
void Put(Bytes& b, std::size_t p, std::uint32_t v) {
    for (unsigned i=0;i<4;++i) b[p+i] = static_cast<std::uint8_t>(v >> (24 - 8*i));
}
std::uint32_t Nonce() {
    std::random_device random;
    std::uint32_t v = random();
    return v ? v : 1;
}
bool ValidShard(View b) {
    if (b.size() <= 8 || b.size() > chunk+8) return false;
    const auto frame_size = Get(b,4);
    const auto offset = std::size_t((unsigned(b[2])<<8) | b[3]) * chunk;
    return frame_size > offset && frame_size <= max_frame &&
           b.size() == 8 + std::min<std::size_t>(chunk,frame_size-offset);
}
struct Partial {
    int frame = -1;
    std::size_t received = 0;
    std::array<bool, (max_frame+chunk-1)/chunk> got{};
    Bytes bytes;
    void Add(int seat, View wire, const Room::Receive& sink, std::uint64_t& count) {
        const int id = (int(wire[0])<<8) | wire[1];
        const unsigned part = (unsigned(wire[2])<<8) | wire[3];
        const auto size = Get(wire,4);
        if (id != frame) {
            frame = id;
            got.fill(false);
            received = 0;
            bytes.resize(size);
        }
        if (!sink || got[part] || size != bytes.size()) return;
        got[part] = true;
        std::copy(wire.begin()+8,wire.end(),bytes.begin()+part*chunk);
        received += wire.size()-8;
        if (received == size) { ++count; sink(seat,std::move(bytes)); }
    }
};
}

struct Room::Impl {
    Config config;
    boost::asio::io_context io;
    udp::socket socket{io};
    udp::endpoint host;
    const std::uint32_t me = Nonce();
    std::uint32_t session = 0, sequence = 0, revision = 0;
    std::uint64_t sent_video_datagrams = 0;
    Status status = Status::Waiting;
    Clock::time_point epoch{}, last_ack{}, last_hello{};
    std::uint8_t mask = 0;
    struct Member {
        udp::endpoint address;
        std::uint32_t token = 0;
        Clock::time_point seen{};
    };
    std::array<Member,8> members;
    std::array<Partial,8> partial;
    std::array<std::uint64_t,8> frames{};
    std::array<std::uint32_t,8> sources{};
    std::mutex mutex;
    std::deque<Bytes> outgoing;

    Impl(Config c, unsigned short port) : config(std::move(c)) {
        if (!ValidSeat(config.league,config.seat) || config.start_second < 0 || config.start_second > 700)
            throw std::invalid_argument("岗位或起点有误");
        if (config.host && config.seat % 100 == 9)
            throw std::invalid_argument("请由一个操作席建房，指挥手可以随时加入或退出");
        boost::system::error_code ec;
        const auto ip = boost::asio::ip::make_address_v4(config.address,ec);
        if (ec || !Private(ip) || !port)
            throw std::invalid_argument("请输入测试电脑的局域网 IPv4 地址，同机测试填 127.0.0.1");
        host = {ip,port};
        socket.open(udp::v4(),ec);
        if (!ec) socket.bind(config.host ? host : udp::endpoint(udp::v4(),0),ec);
        if (!ec) socket.non_blocking(true,ec);
        if (ec) throw std::runtime_error("无法打开测试地址或端口，请检查本机 IP 和是否重复建房：" + ec.message());
        if (config.host) {
            session = me;
            epoch = Clock::now()-std::chrono::seconds(config.start_second);
            status = Status::Ready;
            SetOccupant(Index(config.seat),me);
            revision=1;
        }
    }
    Bytes Packet(Kind kind, int seat, std::uint32_t token, std::uint32_t value = 0) const {
        Bytes b(header);
        std::memcpy(b.data(),"LJROOM2",7);
        b[7]=kind; b[8]=config.league ? 3 : 7; b[9]=static_cast<std::uint8_t>(seat); b[10]=mask; b[11]=config.recorded_vehicle;
        Put(b,12,session); Put(b,16,token); Put(b,20,value);
        return b;
    }
    void Send(const udp::endpoint& to, View b) {
        boost::system::error_code ec;
        const auto n=socket.send_to(boost::asio::buffer(b.data(),b.size()),to,0,ec);
        if (!ec && n==b.size() && b[7]==Media) ++sent_video_datagrams;
    }
    void SetOccupant(int i, std::uint32_t token) {
        if (sources[i]==token) return;
        sources[i]=token;
        partial[i]={};
        if (token) mask |= static_cast<std::uint8_t>(1u<<i);
        else mask &= static_cast<std::uint8_t>(~(1u<<i));
    }
    void ClearRoster() {
        for (int i=0;i<8;++i) SetOccupant(i,0);
        revision=0;
    }
    void WriteRoster(Bytes& b, Clock::time_point now) const {
        b.resize(roster_size);
        b[10]=mask;
        Put(b,header,static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now-epoch).count()));
        Put(b,header+4,revision);
        for (unsigned i=0;i<seats.size();++i) Put(b,header+8+4*i,sources[i]);
    }
    bool ValidRoster(View b) const {
        for (unsigned i=0;i<seats.size();++i) {
            const auto token=Get(b,header+8+4*i);
            if ((token!=0)!=bool(b[10] & (1u<<i))) return false;
        }
        return Get(b,header+4)!=0 && Get(b,header+8+4*Index(config.seat))==me;
    }
    void ReadRoster(View b) {
        const auto newer=Get(b,header+4);
        if (newer<=revision) return;
        for (int i=0;i<8;++i) SetOccupant(i,Get(b,header+8+4*i));
        revision=newer;
    }
    void AnnounceRoster() {
        ++revision;
        const auto now=Clock::now();
        for (int i=0;i<8;++i) if (members[i].token) {
            auto b=Packet(Roster,seats[i],members[i].token);
            WriteRoster(b,now);
            Send(members[i].address,b);
        }
    }
    void Remove(int idx) {
        members[idx]={};
        SetOccupant(idx,0);
        AnnounceRoster();
    }
    void Relay(View packet, int sender) {
        for (std::size_t i=0;i<seats.size();++i)
            if (members[i].token && seats[i]!=sender && seats[i]/100==sender/100)
                Send(members[i].address,packet);
    }
    void Collect(int seat, std::uint32_t incarnation, View body, const Receive& sink) {
        const auto i=Index(seat);
        if (seat==config.seat || seat/100 != config.seat/100 || !ValidShard(body)) return;
        if (!incarnation || sources[i]!=incarnation) return;
        partial[i].Add(seat,body,sink,frames[i]);
    }
    void OnPacket(const udp::endpoint& from, View b, Clock::time_point now, const Receive& sink) {
        if (b.size()<header || std::memcmp(b.data(),"LJROOM2",7)!=0 || !Private(from.address().to_v4())) return;
        const auto kind=b[7];
        const int seat=b[9], idx=Index(seat);
        const auto room=Get(b,12), token=Get(b,16), value=Get(b,20);
        if (idx<0 || !token || (kind!=Media && b.size()!=header) ||
            (kind==Media && !ValidShard(b.subspan(header)))) return;
        if (config.host) {
            if (kind==Hello) {
                auto response=Packet(Ack,seat,token,value);
                if (b[8]!=(config.league?3:7) || b[11]!=config.recorded_vehicle || !ValidSeat(config.league,seat)) response[7]=Mismatch;
                else if (room && room!=session) {
                    // Let the returning client detect a restarted host without reserving the old seat.
                    response.resize(roster_size);
                }
                else if (seat==config.seat || (members[idx].token &&
                    (members[idx].token!=token || members[idx].address!=from))) response[7]=Busy;
                else {
                    const bool joined=members[idx].token!=token;
                    members[idx]={from,token,now};
                    if (joined) { SetOccupant(idx,token); AnnounceRoster(); }
                    WriteRoster(response,now);
                }
                Send(from,response);
                return;
            }
            if (room!=session || token!=members[idx].token || from!=members[idx].address ||
                b[8]!=(config.league?3:7) || b[11]!=config.recorded_vehicle) return;
            if (kind==Leave) { Remove(idx); return; }
            if (kind==Media && seat%100!=9) {
                Relay(b,seat);
                Collect(seat,token,b.subspan(header),sink);
            }
        } else if (from==host && kind==Media && status==Status::Ready && session==room &&
                   b[8]==(config.league?3:7) && b[11]==config.recorded_vehicle && (mask & (1u<<idx)) && seat%100!=9) {
            Collect(seat,token,b.subspan(header),sink);
        } else if (from==host && seat==config.seat && token==me && value==sequence) {
            if (kind==Busy) status=Status::Occupied;
            if (kind==Mismatch) status=Status::WrongEvent;
        }
    }
    void Poll(const Receive& sink) {
        const auto now=Clock::now();
        if (!config.host && status==Status::RoomChanged) return;
        if (config.host) {
            for (int i=0;i<8;++i) if (members[i].token && now-members[i].seen>lease) Remove(i);
        } else if (now-last_hello>=250ms) {
            if (status==Status::Ready && now-last_ack>lease) { status=Status::HostOffline; ClearRoster(); }
            last_hello=now;
            Send(host,Packet(Hello,config.seat,me,++sequence));
        }
        for (unsigned i=0;i<192;++i) {
            std::array<std::uint8_t, header+8+chunk+1> b{};
            udp::endpoint from;
            boost::system::error_code ec;
            const auto n=socket.receive_from(boost::asio::buffer(b),from,0,ec);
            if (ec==boost::asio::error::message_size || ec==boost::asio::error::connection_reset) continue;
            if (ec) break;
            const View packet(b.data(),n);
            if (!config.host && n==roster_size && from==host && std::memcmp(b.data(),"LJROOM2",7)==0 &&
                (b[7]==Ack || b[7]==Roster) && b[8]==(config.league?3:7) && b[11]==config.recorded_vehicle &&
                b[9]==config.seat && Get(packet,16)==me) {
                const auto room=Get(packet,12), elapsed=Get(packet,header);
                if (!room || elapsed>604800000u) continue;
                if (b[7]==Roster) {
                    if (status==Status::Ready && session==room && ValidRoster(packet)) ReadRoster(packet);
                    continue;
                }
                if (Get(packet,20)!=sequence) continue;
                if (session && room!=session) { status=Status::RoomChanged; ClearRoster(); return; }
                if (!ValidRoster(packet)) continue;
                const auto sample=now-std::chrono::milliseconds(elapsed)-(now-last_hello)/2;
                if (!session) epoch=sample;
                session=room;
                status=Status::Ready;
                last_ack=now;
                ReadRoster(packet);
            } else OnPacket(from,packet,now,sink);
        }
        std::deque<Bytes> pending;
        { std::lock_guard lock(mutex); pending.swap(outgoing); }
        if (status!=Status::Ready) return;
        for (auto& shard:pending) {
            auto packet=Packet(Media,config.seat,me);
            packet.insert(packet.end(),shard.begin(),shard.end());
            if (config.host) Relay(packet,config.seat);
            else Send(host,packet);
        }
    }
};

Room::Room(Config c, unsigned short port) : impl_(std::make_unique<Impl>(std::move(c),port)) {}
Room::~Room() {
    if (!impl_->config.host && impl_->session) {
        try { impl_->Send(impl_->host,impl_->Packet(Leave,impl_->config.seat,impl_->me)); }
        catch (...) {} // Lease expiry also removes a client that disappears abruptly.
    }
}
const Config& Room::Settings() const { return impl_->config; }
Status Room::State() const { return impl_->status; }
Clock::time_point Room::Epoch() const { return impl_->epoch; }
bool Room::Online(int id) const {
    const int i=Index(id);
    return i>=0 && impl_->status==Status::Ready && (impl_->mask & (1u<<i));
}
std::uint64_t Room::SentVideoDatagrams() const { return impl_->sent_video_datagrams; }
std::uint32_t Room::SourceToken(int id) const {
    const auto i=Index(id);
    return i>=0 ? impl_->sources[i] : 0;
}
std::uint64_t Room::ReceivedFrames(int id) const {
    const auto i=Index(id);
    return i>=0 ? impl_->frames[i] : 0;
}
void Room::Poll(const Receive& receive) { impl_->Poll(receive); }
void Room::PublishRecording(View shard) {
    if (!ValidShard(shard) || impl_->config.seat%100==9) return;
    std::lock_guard lock(impl_->mutex);
    if (impl_->outgoing.size()>=128) impl_->outgoing.pop_front();
    impl_->outgoing.emplace_back(shard.begin(),shard.end());
}
const char* Describe(Status state) {
    switch (state) {
        case Status::Waiting: return "等房主回应，请核对房主 IP 和同一局域网";
        case Status::Ready: return "已加入同一局";
        case Status::Occupied: return "这个岗位已经有人，请返回换一个岗位";
        case Status::WrongEvent: return "两台电脑的赛事或录像来源不同，请返回重新选择";
        case Status::HostOffline: return "房主已离线，等待重新连接";
        case Status::RoomChanged: return "房主已开新局，请返回重新加入";
    }
    return "";
}
}

