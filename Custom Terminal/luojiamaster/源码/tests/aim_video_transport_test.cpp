// Standard C++20 transport/display contracts. No decoder, images or network.
#include "video/aim_video_transport.h"
#include "video/aim_reference_display.h"
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace w = io::aim_wire;
using RoboGo::video::AimVideoAssembler;
using RoboGo::video::AimVideoReference;
using RoboGo::video::AimReferenceDisplay;
using RoboGo::video::ReferenceLocallyFresh;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(std::string(#condition) + " at line " + std::to_string(__LINE__)); } while (false)

static Clock::time_point at(std::int64_t milliseconds) {
    return Clock::time_point(std::chrono::milliseconds(milliseconds));
}
static w::Header header(std::uint64_t frame = 1, std::uint32_t sequence = 1,
                        std::uint16_t index = 0, std::uint16_t count = 1,
                        std::uint64_t session = 101, std::uint32_t generation = 2) {
    w::Header h;
    h.session = session; h.frame_id = frame; h.sequence = sequence;
    h.generation = generation; h.fragment_index = index; h.fragment_count = count;
    h.capture_ns = 1000000000; h.basis_ns = 1020000000; h.source_age_us = 20000;
    h.flags = w::valid | w::tracking | w::matched | w::control_eligible;
    h.reason = w::ready; h.score01 = .75f; h.payload_bytes = 3;
    return h;
}
static auto packet(w::Header h, std::uint8_t fill = 7) {
    std::array<std::uint8_t, w::max_payload> payload{};
    payload.fill(fill); return w::pack(h, payload.data());
}
static AimVideoReference reference(float score = .75f, Clock::time_point now = at(1000)) {
    return {true, 101, 1, 42, 2, 0, score, now};
}
static void near(float actual, double expected, double tolerance = 1e-4) {
    CHECK(std::abs(actual - expected) < tolerance);
}

class Suite {
public:
    void run(const std::string &name, const std::function<void()> &body) {
        ++cases;
        try { body(); }
        catch (const std::exception &error) {
            ++failed; std::cerr << "FAIL " << name << ": " << error.what() << '\n';
        }
    }
    int cases = 0, failed = 0;
};

int main() {
    Suite suite;
    suite.run("wire_big_endian_and_roundtrip", [] {
        auto h = header(0x1122334455667788ULL, 0x12345678, 1, 2,
                        0x0102030405060708ULL, 0x87654321);
        h.score01 = 1;
        const auto p = packet(h, 91);
        CHECK(p.size() == 300 && p[0] == 255 && p[2] == 1);
        CHECK(p[8] == 1 && p[15] == 8 && p[16] == 0x11 && p[23] == 0x88);
        CHECK(p[44] == 0x12 && p[47] == 0x78 && p[60] == 0x3f && p[61] == 0x80);
        CHECK(p[64] == 91 && p[66] == 91 && p[67] == 0);
        auto decoded = w::unpack(p.data(), p.size()); CHECK(decoded);
        CHECK(decoded->session == h.session && decoded->frame_id == h.frame_id);
        CHECK(decoded->sequence == h.sequence && decoded->generation == h.generation);
        CHECK(decoded->capture_ns == h.capture_ns && decoded->basis_ns == h.basis_ns);
        CHECK(decoded->source_age_us == h.source_age_us && decoded->score01 == 1);
    });
    suite.run("wire_size_and_null", [] {
        const auto p = packet(header());
        CHECK(!w::unpack(nullptr, 300));
        CHECK(!w::unpack(p.data(), 299)); CHECK(!w::unpack(p.data(), 301));
    });
    for (const auto [offset, value] : std::vector<std::pair<int, int>>{
             {0, 0}, {1, 0}, {2, 2}, {3, 99}, {4, 2}, {7, 63}, {55, 2}}) {
        suite.run("wire_reject_mutation_" + std::to_string(offset), [=] {
            auto p = packet(header()); p[offset] = static_cast<std::uint8_t>(value);
            CHECK(!w::unpack(p.data(), p.size()));
        });
    }
    suite.run("wire_reject_invalid_fields", [] {
        auto reject = [](w::Header h) { auto p = packet(h); CHECK(!w::unpack(p.data(), p.size())); };
        auto h = header(); h.session = 0; reject(h);
        h = header(); h.frame_id = 0; reject(h);
        h = header(); h.fragment_count = 0; reject(h);
        h = header(); h.fragment_count = 17; reject(h);
        h = header(); h.fragment_index = 1; reject(h);
        h = header(); h.payload_bytes = 237; reject(h);
        for (float score : {-0.01f, 1.01f, std::numeric_limits<float>::infinity(),
                            std::numeric_limits<float>::quiet_NaN()}) {
            h = header(); h.score01 = score; reject(h);
        }
        h = header(); h.type = w::clear; reject(h);
        h.payload_bytes = 0; auto p = packet(h); CHECK(w::unpack(p.data(), p.size()));
    });
    suite.run("wire_refresh_age_boundary_saturation", [] {
        auto p = packet(header());
        w::refresh_age(p.data(), p.size(), 1200000000);
        auto h = w::unpack(p.data(), p.size()); CHECK(h && h->source_age_us == 200000);
        CHECK(h->flags & w::valid);
        w::refresh_age(p.data(), p.size(), 1200001000);
        h = w::unpack(p.data(), p.size()); CHECK(h && h->source_age_us == 200001);
        CHECK(!(h->flags & w::valid) && h->reason == w::stale);
        p = packet(header()); w::refresh_age(p.data(), p.size(), 1);
        h = w::unpack(p.data(), p.size()); CHECK(h && h->source_age_us == UINT32_MAX);
        CHECK(!(h->flags & w::valid));
    });
    suite.run("assembler_in_order_exact_payload", [] {
        AimVideoAssembler a; std::vector<std::uint8_t> expected;
        for (std::uint16_t i = 0; i < 3; ++i) {
            auto h = header(1, 10 + i, i, 3); h.payload_bytes = i == 2 ? 10 : 236;
            expected.insert(expected.end(), h.payload_bytes, static_cast<std::uint8_t>(i + 1));
            const auto result = a.Push(packet(h, static_cast<std::uint8_t>(i + 1)), at(1000 + i * 10));
            CHECK(result.complete == (i == 2));
            if (i == 2) {
                CHECK(result.reference.valid && result.access_unit == expected);
                CHECK(result.reference.received_at == at(1000));
                CHECK(result.reference.session == 101 && result.reference.frame_id == 1);
                near(result.reference.score01, .75);
            }
        }
    });
    suite.run("assembler_sampling_capture_id_gaps_are_normal", [] {
        AimVideoAssembler a;
        CHECK(a.Push(packet(header(1, 10)), at(1000)).complete);
        auto next = a.Push(packet(header(400, 11)), at(1010));
        CHECK(next.complete && !next.reset && next.reference.valid);
    });
    suite.run("assembler_sequence_gap_and_generation_change_reset", [] {
        AimVideoAssembler a;
        CHECK(a.Push(packet(header(1, 10)), at(1000)).complete);
        auto gap = a.Push(packet(header(2, 12)), at(1010)); CHECK(gap.complete && gap.reset);
        auto generation = a.Push(packet(header(3, 13, 0, 1, 101, 3)), at(1020));
        CHECK(generation.complete && generation.reset && generation.reference.generation == 3);
    });
    suite.run("assembler_reject_out_of_order_and_missing", [] {
        AimVideoAssembler a;
        CHECK(!a.Push(packet(header(1, 11, 1, 3)), at(1000)).complete);
        CHECK(!a.Push(packet(header(2, 20, 0, 3)), at(1001)).complete);
        auto skip = a.Push(packet(header(2, 22, 2, 3)), at(1002));
        CHECK(skip.reset && !skip.complete);
        CHECK(!a.Push(packet(header(2, 21, 1, 3)), at(1003)).complete);
    });
    suite.run("assembler_duplicate_start_does_not_break_active_unit", [] {
        AimVideoAssembler a;
        auto first = packet(header(1, 10, 0, 2));
        CHECK(!a.Push(first, at(1000)).complete);
        auto duplicate = a.Push(first, at(1001)); CHECK(!duplicate.complete && !duplicate.reset);
        CHECK(a.Push(packet(header(1, 11, 1, 2)), at(1002)).complete);
        auto replay = a.Push(first, at(1003)); CHECK(!replay.complete && !replay.reset);
    });
    suite.run("assembler_duplicate_middle_fails_closed", [] {
        AimVideoAssembler a;
        a.Push(packet(header(1, 10, 0, 3)), at(1000));
        auto middle = packet(header(1, 11, 1, 3)); a.Push(middle, at(1001));
        auto duplicate = a.Push(middle, at(1002)); CHECK(duplicate.reset && !duplicate.complete);
        CHECK(!a.Push(packet(header(1, 12, 2, 3)), at(1003)).complete);
    });
    suite.run("assembler_clear_and_invalid_packet", [] {
        AimVideoAssembler a;
        a.Push(packet(header(1, 10, 0, 2)), at(1000));
        auto h = header(2, 11); h.type = w::clear; h.payload_bytes = 0;
        auto clear = a.Push(packet(h), at(1001)); CHECK(clear.reset && !clear.complete);
        auto bad = packet(header(3, 12)); bad[2] = 9;
        auto invalid = a.Push(bad, at(1002)); CHECK(invalid.reset && !invalid.complete);
        auto empty = header(4, 13); empty.payload_bytes = 0;
        auto result = a.Push(packet(empty), at(1003)); CHECK(result.reset && !result.complete);
    });
    suite.run("assembler_fragment_identity_must_match", [] {
        const std::vector<std::function<void(w::Header &)>> changes = {
            [](auto &h) { ++h.capture_ns; }, [](auto &h) { ++h.basis_ns; },
            [](auto &h) { ++h.fragment_count; }, [](auto &h) { h.score01 = .5f; }};
        for (const auto &change : changes) {
            AimVideoAssembler a; a.Push(packet(header(1, 10, 0, 2)), at(1000));
            auto h = header(1, 11, 1, 2); change(h);
            auto r = a.Push(packet(h), at(1001)); CHECK(r.reset && !r.complete);
        }
    });
    suite.run("assembler_flags_and_source_age_merge_conservatively", [] {
        AimVideoAssembler a;
        auto h = header(1, 10, 0, 2); h.source_age_us = 190000;
        a.Push(packet(h), at(1000)); h = header(1, 11, 1, 2); h.source_age_us = 180000;
        h.flags &= static_cast<std::uint8_t>(~w::tracking);
        auto r = a.Push(packet(h), at(1010));
        CHECK(r.complete && !r.reference.valid && r.reference.source_age_us == 190000);
        CHECK(r.reference.received_at == at(1000));
    });
    suite.run("assembler_any_nonready_fragment_invalidates_reference", [] {
        AimVideoAssembler a; a.Push(packet(header(1, 10, 0, 2)), at(1000));
        auto h = header(1, 11, 1, 2); h.reason = w::invalid_basis;
        auto r = a.Push(packet(h), at(1001)); CHECK(r.complete && !r.reference.valid);
    });
    suite.run("assembler_retired_session_start_is_ignored", [] {
        AimVideoAssembler a; a.Push(packet(header(1, 1)), at(1000));
        CHECK(a.Push(packet(header(1, 1, 0, 1, 202)), at(1001)).reset);
        auto old = a.Push(packet(header(2, 2)), at(1002)); CHECK(!old.complete && !old.reset);
        CHECK(a.Push(packet(header(2, 2, 0, 1, 202)), at(1003)).complete);
    });
    suite.run("assembler_retired_session_tail_does_not_break_active_unit", [] {
        AimVideoAssembler a; a.Push(packet(header(1, 1)), at(1000));
        a.Push(packet(header(1, 10, 0, 2, 202)), at(1001));
        auto old = a.Push(packet(header(2, 2, 1, 2)), at(1002));
        CHECK(!old.reset && !old.complete);
        CHECK(a.Push(packet(header(1, 11, 1, 2, 202)), at(1003)).complete);
    });
    suite.run("assembler_unknown_session_tail_does_not_break_active_unit", [] {
        AimVideoAssembler a; a.Push(packet(header(1, 10, 0, 2, 202)), at(1000));
        auto unknown = a.Push(packet(header(1, 1, 1, 2, 303)), at(1001));
        CHECK(!unknown.reset && !unknown.complete);
        CHECK(a.Push(packet(header(1, 11, 1, 2, 202)), at(1002)).complete);
    });
    suite.run("assembler_retired_clear_does_not_break_active_unit", [] {
        AimVideoAssembler a; a.Push(packet(header(1, 1)), at(1000));
        a.Push(packet(header(1, 10, 0, 2, 202)), at(1001));
        auto h = header(2, 2); h.type = w::clear; h.payload_bytes = 0;
        auto old = a.Push(packet(h), at(1002)); CHECK(!old.reset && !old.complete);
        CHECK(a.Push(packet(header(1, 11, 1, 2, 202)), at(1003)).complete);
    });
    suite.run("assembler_older_generation_cannot_revive", [] {
        AimVideoAssembler a;
        a.Push(packet(header(1, 1, 0, 1, 101, 5)), at(1000));
        auto old = a.Push(packet(header(100, 2, 0, 1, 101, 4)), at(1001));
        CHECK(!old.complete && !old.reset);
        auto good = a.Push(packet(header(2, 2, 0, 1, 101, 5)), at(1002));
        CHECK(good.complete && !good.reset);
    });
    suite.run("assembler_older_generation_clear_cannot_clear", [] {
        AimVideoAssembler a; a.Push(packet(header(1, 10, 0, 2, 101, 5)), at(1000));
        auto h = header(100, 11, 0, 1, 101, 4); h.type = w::clear; h.payload_bytes = 0;
        auto old = a.Push(packet(h), at(1001)); CHECK(!old.reset);
        CHECK(a.Push(packet(header(1, 11, 1, 2, 101, 5)), at(1002)).complete);
    });
    suite.run("assembler_maximum_16_fragments", [] {
        AimVideoAssembler a;
        for (std::uint16_t i = 0; i < 16; ++i) {
            auto h = header(1, 100 + i, i, 16); h.payload_bytes = 236;
            auto r = a.Push(packet(h, static_cast<std::uint8_t>(i)), at(1000 + i));
            CHECK(r.complete == (i == 15));
            if (r.complete) {
                CHECK(r.access_unit.size() == 16 * 236 && r.reference.valid);
                for (std::uint16_t j = 0; j < 16; ++j) CHECK(r.access_unit[j * 236] == j);
            }
        }
    });
    suite.run("assembler_sequence_wrap_is_continuous", [] {
        AimVideoAssembler a;
        a.Push(packet(header(1, UINT32_MAX)), at(1000));
        auto r = a.Push(packet(header(2, 0)), at(1001));
        CHECK(r.complete && !r.reset && r.reference.valid);
    });
    suite.run("assembler_generation_wrap_is_forward_then_old_rejected", [] {
        AimVideoAssembler a;
        a.Push(packet(header(1, 1, 0, 1, 101, UINT32_MAX)), at(1000));
        auto wrap = a.Push(packet(header(2, 2, 0, 1, 101, 0)), at(1001));
        CHECK(wrap.complete && wrap.reset && wrap.reference.generation == 0);
        auto old = a.Push(packet(header(3, 3, 0, 1, 101, UINT32_MAX)), at(1002));
        CHECK(!old.complete && !old.reset);
    });
    suite.run("assembler_old_frame_clear_cannot_clear_current", [] {
        AimVideoAssembler a; a.Push(packet(header(3, 10, 0, 2)), at(1000));
        auto h = header(2, 9); h.type = w::clear; h.payload_bytes = 0;
        auto old = a.Push(packet(h), at(1001)); CHECK(!old.reset && !old.complete);
        CHECK(a.Push(packet(header(3, 11, 1, 2)), at(1002)).complete);
    });
    suite.run("assembler_clear_equal_frame_clears_active_and_blocks_replay", [] {
        AimVideoAssembler a; a.Push(packet(header(3, 10, 0, 2)), at(1000));
        auto h = header(3, 11); h.type = w::clear; h.payload_bytes = 0;
        CHECK(a.Push(packet(h), at(1001)).reset);
        auto replay = a.Push(packet(header(3, 10, 0, 2)), at(1002));
        CHECK(!replay.complete && !replay.reset);
        CHECK(!a.Push(packet(header(3, 11, 1, 2)), at(1003)).complete);
    });
    suite.run("assembler_each_source_age_stays_paired_with_its_receipt", [] {
        AimVideoAssembler a;
        auto h = header(1, 10, 0, 2); h.source_age_us = 170000;
        a.Push(packet(h), at(1000));
        h = header(1, 11, 1, 2); h.source_age_us = 190000;
        auto r = a.Push(packet(h), at(1020)); CHECK(r.complete && r.reference.valid);
        CHECK(ReferenceLocallyFresh(r.reference, 0, at(1020)));
        CHECK(ReferenceLocallyFresh(r.reference, 0, at(1030)));
        CHECK(!ReferenceLocallyFresh(r.reference, 0, at(1030) + 1us));
    });
    suite.run("assembler_equal_deadlines_do_not_double_count_fragment_time", [] {
        AimVideoAssembler a;
        auto h = header(1, 10, 0, 2); h.source_age_us = 0;
        a.Push(packet(h), at(1000));
        h = header(1, 11, 1, 2); h.source_age_us = 20000;
        auto r = a.Push(packet(h), at(1020)); CHECK(r.complete && r.reference.valid);
        CHECK(ReferenceLocallyFresh(r.reference, 0, at(1199)));
        CHECK(ReferenceLocallyFresh(r.reference, 0, at(1200)));
        CHECK(!ReferenceLocallyFresh(r.reference, 0, at(1200) + 1us));
    });
    suite.run("assembler_earliest_fragment_deadline_controls_freshness", [] {
        AimVideoAssembler a;
        auto h = header(1, 10, 0, 2); h.source_age_us = 100000;
        a.Push(packet(h), at(1000));
        h = header(1, 11, 1, 2); h.source_age_us = 190000;
        auto r = a.Push(packet(h), at(1020)); CHECK(r.complete && r.reference.valid);
        CHECK(ReferenceLocallyFresh(r.reference, 0, at(1030)));
        CHECK(!ReferenceLocallyFresh(r.reference, 0, at(1030) + 1us));
    });
    suite.run("freshness_source_age_plus_local_residence", [] {
        auto r = reference(); r.source_age_us = 150000;
        CHECK(ReferenceLocallyFresh(r, 42, at(1050)));
        CHECK(!ReferenceLocallyFresh(r, 42, at(1050) + 1us));
        r.source_age_us = 200001; CHECK(!ReferenceLocallyFresh(r, 42, at(1000)));
        r.source_age_us = 200000; CHECK(ReferenceLocallyFresh(r, 42, at(1000)));
        CHECK(!ReferenceLocallyFresh(r, 42, at(1000) + 1us));
    });
    suite.run("freshness_invalid_epoch_identity_clock_score", [] {
        auto r = reference(); CHECK(!ReferenceLocallyFresh(r, 41, at(1000)));
        CHECK(!ReferenceLocallyFresh(r, 42, at(999)));
        r.valid = false; CHECK(!ReferenceLocallyFresh(r, 42, at(1000)));
        r = reference(); r.session = 0; CHECK(!ReferenceLocallyFresh(r, 42, at(1000)));
        r = reference(); r.frame_id = 0; CHECK(!ReferenceLocallyFresh(r, 42, at(1000)));
        for (float score : {-0.1f, 1.1f, std::numeric_limits<float>::quiet_NaN()}) {
            r = reference(score); CHECK(!ReferenceLocallyFresh(r, 42, at(1000)));
        }
    });
    suite.run("display_first_value_100_and_invalid_dash", [] {
        AimReferenceDisplay d; auto r = reference(1);
        auto value = d.Update(r, 42, true, at(1000)); CHECK(value); near(*value, 100);
        CHECK(!d.Update(r, 42, false, at(1000)));
        r = reference(.25f); value = d.Update(r, 42, true, at(1000)); CHECK(value); near(*value, 25);
        r.valid = false; CHECK(!d.Update(r, 42, true, at(1000)));
    });
    suite.run("display_rise_200ms_exponential_time_constant", [] {
        AimReferenceDisplay d; CHECK(d.Update(reference(0), 42, true, at(1000)));
        const auto value = d.Update(reference(1, at(1200)), 42, true, at(1200));
        CHECK(value); near(*value, 100 * (1 - std::exp(-1.)));
    });
    suite.run("display_fall_80ms_exponential_time_constant", [] {
        AimReferenceDisplay d; CHECK(d.Update(reference(1), 42, true, at(1000)));
        const auto value = d.Update(reference(0, at(1080)), 42, true, at(1080));
        CHECK(value); near(*value, 100 * std::exp(-1.));
    });
    suite.run("display_generation_session_recovery_are_immediate", [] {
        AimReferenceDisplay d; CHECK(d.Update(reference(1), 42, true, at(1000)));
        auto r = reference(.4f, at(1001)); ++r.generation;
        auto v = d.Update(r, 42, true, at(1001)); CHECK(v); near(*v, 40);
        r = reference(.8f, at(1002)); ++r.session;
        v = d.Update(r, 42, true, at(1002)); CHECK(v); near(*v, 80);
        CHECK(!d.Update(r, 43, true, at(1002)));
        r = reference(.3f, at(1003)); v = d.Update(r, 42, true, at(1003)); CHECK(v); near(*v, 30);
        CHECK(!d.Update(r, 42, true, at(1204)));
    });
    suite.run("display_converges_and_never_leaves_0_100", [] {
        AimReferenceDisplay d; d.Update(reference(0), 42, true, at(1000));
        for (int i = 1; i <= 60; ++i) {
            const auto now = at(1000 + 20 * i);
            const auto value = d.Update(reference(1, now), 42, true, now);
            CHECK(value && *value >= 0 && *value <= 100);
            if (i == 60) CHECK(std::lround(*value) == 100);
        }
        d.Clear(); CHECK(!d.Update(reference(), 42, true, at(1300)));
    });
    std::cout << "{\"schema\":\"aim-video-transport-cpu-contract-v1\",\"passed\":"
              << (suite.failed ? "false" : "true") << ",\"cases\":" << suite.cases
              << ",\"failed\":" << suite.failed
              << ",\"videoDecoded\":false,\"networkUsed\":false,\"newShots\":0}\n";
    return suite.failed ? 1 : 0;
}
