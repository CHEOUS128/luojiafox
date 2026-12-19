#include "video/custom_byte_block_video_decoder.h"
#include "video/custom_byte_block_video_decoder_worker.h"
#include "platform/platform_util.h"

#include <cstdio>

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

namespace {
using namespace RoboGo::video;
using Clock = std::chrono::steady_clock;

void CheckTypedDecode(const std::vector<std::uint8_t> &packets) {
    std::vector<std::vector<std::uint8_t>> units;
    CustomByteBlockVideoDecoderConfig config;
    config.trace_observer = std::make_shared<CustomByteBlockTraceObserver>();
    config.trace_observer->on_access_unit = [&](auto, auto bytes, auto) {
        units.emplace_back(bytes.begin(), bytes.end());
    };
    CustomByteBlockVideoDecoder legacy(config);
    for (std::size_t i = 0; i < packets.size(); i += 300)
        legacy.push_packet_bytes(std::span(packets.data()+i,300));
    legacy.flush();
    CHECK(!units.empty());
    std::uint64_t epoch = 0;
    CustomByteBlockVideoDecoderConfig typed_config;
    typed_config.on_reference_reset = [&]() { return ++epoch; };
    CustomByteBlockVideoDecoder typed(typed_config);
    std::uint32_t sequence = 0;
    unsigned decoded = 0, submitted = 0;
    for (std::size_t index = 0; index < units.size(); ++index) {
        const auto &unit = units[index];
        if (unit.empty() || unit.size() > 16 * ::io::aim_wire::max_payload) { typed.reset_stream(); continue; }
        // Nonconsecutive capture IDs deliberately represent camera sampling.
        ::io::aim_wire::Header h;
        h.session = 1234567; h.frame_id = 3 * index + 1;
        h.capture_ns = 1000000000ULL + index * 50000000ULL;
        h.basis_ns = h.capture_ns + 1000000; h.generation = 7;
        h.flags = 15; h.reason = ::io::aim_wire::ready;
        h.source_age_us = 1000; h.score01 = float(index % 3) / 2.f;
        h.fragment_count = static_cast<std::uint16_t>((unit.size()+235)/236);
        ++submitted;
        for (unsigned fragment = 0; fragment < h.fragment_count; ++fragment) {
            h.fragment_index = static_cast<std::uint16_t>(fragment); h.sequence = sequence++;
            h.payload_bytes = static_cast<std::uint16_t>(std::min<std::size_t>(236,unit.size()-236*fragment));
            const auto packet = ::io::aim_wire::pack(h,unit.data()+236*fragment);
            for (const auto &frame : typed.push_packet_bytes(packet)) {
                const auto &r = frame.aim_reference;
                CHECK(r.valid && r.session == h.session && r.generation == 7);
                CHECK(r.frame_id % 3 == 1 && r.epoch == epoch);
                const auto origin = (r.frame_id-1)/3;
                CHECK(r.score01 == float(origin%3)/2.f);
                CHECK(frame.rgba.size() == std::size_t(frame.width)*frame.height*4);
                ++decoded;
            }
        }
    }
    CHECK(decoded > 0);
    ::io::aim_wire::Header clear;
    clear.type = ::io::aim_wire::clear; clear.session=1234567;
    clear.frame_id = units.size()*3+1; clear.generation=7;
    const auto before = epoch;
    CHECK(typed.push_packet_bytes(::io::aim_wire::pack(clear)).empty());
    CHECK(epoch > before);
    unsigned backwards_compatible = 0;
    for (std::size_t i=0;i<packets.size();i+=300)
        for (const auto &frame : typed.push_packet_bytes(std::span(packets.data()+i,300))) {
            CHECK(!frame.aim_reference.valid); ++backwards_compatible;
        }
    CHECK(backwards_compatible > 0);
    std::printf("PASS typed actual FFmpeg: submitted=%u decoded=%u; capture-ID/score bound by PTS; clear; legacy recovery=%u\n",
                submitted, decoded, backwards_compatible);
}

int RunTypedSender(const std::string &fixture) {
    auto file = RoboGo::platform_util::OpenBinaryInput(fixture);
    CHECK(file.is_open());
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)),{});
    CHECK(!bytes.empty() && bytes.size()%309==0);
    std::uint64_t epoch=0;
    CustomByteBlockVideoDecoderConfig config;
    config.on_reference_reset=[&] { return ++epoch; };
    CustomByteBlockVideoDecoder decoder(config);
    std::map<std::uint64_t,::io::aim_wire::Header> origins;
    unsigned decoded=0, valid_reference=0;
    for (std::size_t offset=0;offset<bytes.size();offset+=309) {
        const auto *outer=bytes.data()+offset;
        CHECK(outer[0]==0xA5 && outer[1]==0x2C && outer[2]==1 && outer[5]==0x10 && outer[6]==3);
        auto h=::io::aim_wire::unpack(outer+7,300); CHECK(h.has_value());
        origins[h->frame_id]=*h;
        for (const auto &frame:decoder.push_packet_bytes(std::span(outer+7,300))) {
            const auto &r=frame.aim_reference;
            CHECK(r.session==h->session && r.epoch==epoch);
            CHECK(origins.count(r.frame_id)==1);
            CHECK(r.score01==origins.at(r.frame_id).score01);
            CHECK(std::abs(r.score01-.73f)<1e-6f);
            if (r.valid) ++valid_reference;
            CHECK(frame.width>0 && frame.height>0 && !frame.rgba.empty());
            ++decoded;
        }
    }
    CHECK(decoded>0);
    // No flush or invented replacement for a trailing incomplete access unit.
    std::printf("PASS actual 2027 VideoSender -> CBB -> FFmpeg terminal: packets=%zu source_frames=%zu decoded=%u valid_reference=%u; reference=73%% PTS matched; no flush\n",bytes.size()/309,origins.size(),decoded,valid_reference);
    return 0;
}

int Run(const std::string &fixture, bool sender=false) {
    try {
        if (sender) return RunTypedSender(fixture);
        std::atomic<unsigned> initialization_errors{0};
        CustomByteBlockVideoDecoderConfig invalid;
        invalid.max_assembly_bytes = 0;
        {
            CustomByteBlockVideoDecoderWorker worker({}, [&](int type, const std::string &) {
                if (type == 2) initialization_errors.fetch_add(1);
            }, invalid);
            const auto deadline = Clock::now() + std::chrono::seconds(2);
            while (initialization_errors.load() == 0 && Clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            worker.stop();
        }
        CHECK(initialization_errors.load() != 0);

        // Actual FFmpeg parser receives non-Annex-B chunks, across the assembly
        // limit, then an explicit stream reset. This must return, not grow forever.
        CustomByteBlockVideoDecoderConfig bounded;
        bounded.max_assembly_bytes = 1024;
        CustomByteBlockVideoDecoder decoder(bounded);
        std::array<std::uint8_t, 300> garbage;
        garbage.fill(0xFF);
        garbage[0] = 1; garbage[1] = 42;
        for (unsigned sequence = 0; sequence < 12; ++sequence) {
            garbage[2] = static_cast<std::uint8_t>(sequence >> 8);
            garbage[3] = static_cast<std::uint8_t>(sequence);
            decoder.push_packet_bytes(garbage);
        }
        decoder.reset_stream();

        if (fixture.empty()) {
            std::puts("PASS video worker: constructor failure logs safely; bounded malformed parser input; empty stop");
            return 0;
        }
        auto file = RoboGo::platform_util::OpenBinaryInput(fixture);
        CHECK(file.is_open());
        std::vector<std::uint8_t> packets((std::istreambuf_iterator<char>(file)), {});
        CHECK(!packets.empty() && packets.size() % 300 == 0 && packets.size() <= 32U * 1024U * 1024U);
        unsigned decoded = 0;
        for (std::size_t offset = 0; offset < packets.size(); offset += 300) {
            auto frames = decoder.push_packet_bytes(std::span(packets.data() + offset, 300));
            for (const auto &frame : frames) {
                CHECK(frame.width > 0 && frame.height > 0);
                CHECK(frame.rgba.size() == static_cast<std::size_t>(frame.width) * frame.height * 4);
                ++decoded;
            }
        }
        CHECK(decoded != 0); // recovery after malformed input; no flush needed
        CheckTypedDecode(packets);

        std::atomic<bool> first_frame{false};
        CustomByteBlockVideoDecoderWorker worker([&](CustomByteBlockDecodedFrame &&frame) {
            CHECK(!frame.rgba.empty());
            if (!first_frame.exchange(true)) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }, {});
        for (std::size_t offset = 0; offset < packets.size() && !first_frame.load(); offset += 300) {
            worker.enqueue_packet_bytes(std::span(packets.data() + offset, 300));
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        const auto frame_deadline = Clock::now() + std::chrono::seconds(2);
        while (!first_frame.load() && Clock::now() < frame_deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        CHECK(first_frame.load());
        for (unsigned index = 0; index < 2048; ++index)
            worker.enqueue_packet_bytes(std::span(packets.data(), 300));
        CHECK(worker.queued_packets() <= 128);
        CHECK(worker.packets_dropped() > 0);
        const auto stop_start = Clock::now();
        worker.stop();
        const auto stop_ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - stop_start).count();
        CHECK(stop_ms < 1000);
        CHECK(worker.queued_packets() == 0);
        std::printf("PASS video worker: recovered=%u frames; pending<=128; overflow=%llu; backlog-stop=%lldms; no shutdown flush\n",
                    decoded, static_cast<unsigned long long>(worker.packets_dropped()), static_cast<long long>(stop_ms));
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "FAIL video worker: %s\n", error.what());
        return 1;
    }
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t **argv) {
    return Run(argc > 1 ? RoboGo::platform_util::PathToUtf8(std::filesystem::path(argv[1])) : std::string{}, argc>2 && std::wstring_view(argv[2])==L"--typed-sender");
}
#else
int main(int argc, char **argv) { return Run(argc > 1 ? argv[1] : std::string{}, argc>2 && std::string_view(argv[2])=="--typed-sender"); }
#endif
