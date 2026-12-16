#include "app/local_session_replay.h"
#include "platform/platform_util.h"
#include "video/custom_byte_block_video_decoder.h"
#include "video/custom_byte_block_video_decoder_worker.h"
#include "video/video_stream_manager.h"
#include <cstdio>

// Optional cross-architecture check, independent of the real-time test below.
// Save one loop of the actual packet stream before decoding it synchronously. A
// slow CPU emulator must not drop packets in this pixel comparison.
static int ExportLoop(const std::string& prefix) {
    using namespace RoboGo;
    using Replay = app::LocalSessionReplay;
    std::array<std::vector<app::local_capture::Bytes>, 2> packets;
    std::array<bool, 2> complete{};
    {
        Replay replay([&](unsigned lane, auto wire) {
            if (!complete[lane]) packets[lane].push_back(wire);
        }, [&](unsigned lane) { complete[lane] = true; });
        replay.Start(Replay::Clock::now(), {});
        std::this_thread::sleep_for(std::chrono::seconds(5));
    } // Packet spans point into the static embedded recording.
    if (!complete[0] || !complete[1]) return 1;

    auto main = platform_util::OpenUtf8Output(prefix + ".official.yuv");
    auto camera = platform_util::OpenUtf8Output(prefix + ".camera.rgba");
    if (!main || !camera) return 1;
    size_t count = 0, secondary = 0;
    std::vector<uint8_t> pixels;
    video::VideoDecoder decoder([&](const AVFrame* frame) {
        auto format = static_cast<AVPixelFormat>(frame->format);
        const int w = frame->width, h = frame->height;
        const int size = av_image_get_buffer_size(format, w, h, 1);
        if (size <= 0) throw std::runtime_error("unexpected video format");
        pixels.resize(size);
        if (av_image_copy_to_buffer(pixels.data(), size, frame->data, frame->linesize,
                                    format, w, h, 1) != size) throw std::runtime_error("pixel copy failed");
        if (!count++) std::printf("official %dx%d format=%d\n", w, h, frame->format);
        main.write(reinterpret_cast<const char*>(pixels.data()), size);
    });
    video::VideoShardsManager shards;
    shards.set_frame_callback([&](const auto& data) { decoder.decode_frame(data); });
    for (auto wire : packets[0]) {
        shards.on_receive_shard(wire.data(), wire.size());
        shards.handle_once();
    }
    video::CustomByteBlockVideoDecoder custom;
    for (auto wire : packets[1]) {
        for (const auto& frame : custom.push_packet_bytes(wire.subspan(3))) {
            if (!secondary++) std::printf("camera %dx%d RGBA\n", frame.width, frame.height);
            camera.write(reinterpret_cast<const char*>(frame.rgba.data()), frame.rgba.size());
        }
    }
    main.close();
    camera.close();
    std::printf("loop packets=%zu/%zu decoded=%zu/%zu\n", packets[0].size(), packets[1].size(), count, secondary);
    return main && camera && count && secondary ? 0 : 1;
}

// Exercise the actual embedded recording and both production decoders, without
// opening a window, a socket or a recording file. Use --interruptions to include
// the intentional 16–18 s and 20–26 s signal losses in the local match.
int main(int argc, char **argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--export-loop") return ExportLoop(argv[2]);
    using Replay = RoboGo::app::LocalSessionReplay;
    using Clock = Replay::Clock;
    using namespace std::chrono_literals;
    const bool extended = argc > 1 && std::string_view(argv[1]) == "--interruptions";
    const auto duration = extended ? 29s : 10s;
    std::array<std::vector<Clock::time_point>, 2> frames;
    std::array<int, 2> restarts{};
    int ticks = 0;
    Clock::time_point start;
    {
        RoboGo::video::VideoStreamManager official(
            [&](const AVFrame *) { frames[0].push_back(Clock::now()); });
        RoboGo::video::CustomByteBlockVideoDecoderWorker camera(
            [&](auto &&) { frames[1].push_back(Clock::now()); }, {});
        Replay replay([&](unsigned lane, RoboGo::app::local_capture::Bytes wire) {
            if (lane == 0) official.receive_datagram(wire.data(), wire.size());
            else camera.enqueue_packet_bytes(wire.subspan(3)); // CustomByteBlock field #1
        }, [&](unsigned lane) {
            ++restarts[lane];
            if (lane == 0) official.restart_recording();
            else camera.restart_recording();
        });
        start = Clock::now();
        replay.Start(start, [&](int second) {
            if (second != ticks) throw std::runtime_error("unexpected local match tick");
            ++ticks;
        });
        std::this_thread::sleep_until(start + duration);
    } // Join the replay worker and both decoder threads before reading results.
    bool ok = ticks >= duration.count();
    for (unsigned lane = 0; lane < frames.size(); ++lane) {
        const auto &times = frames[lane];
        if (times.empty()) return 1;
        const auto off = start + (lane == 0 ? 16s : 20s);
        const auto on = start + (lane == 0 ? 18s : 26s);
        Clock::duration longest{}, interrupted{};
        for (size_t i = 1; i < times.size(); ++i) {
            const auto gap = times[i] - times[i - 1];
            if (extended && times[i - 1] < off + 250ms && times[i] >= on)
                interrupted = gap;
            else
                longest = std::max(longest, gap);
        }
        const auto ms = [](Clock::duration d) { return std::chrono::duration<double,std::milli>(d).count(); };
        std::printf("%s frames=%zu first_ms=%.1f restarts=%d longest_ms=%.1f interrupted_ms=%.1f ticks=%d\n",
            lane == 0 ? "official" : "camera", times.size(), ms(times.front() - start),
            restarts[lane], ms(longest), ms(interrupted), ticks);
        ok &= restarts[lane] >= 2 && longest < 250ms && times.back() >= start + duration - 250ms;
        if (extended) ok &= interrupted >= on - off - 250ms && interrupted < on - off + 1500ms;
    }
    return ok ? 0 : 1;
}
