#pragma once

#include <pch.h>
#include "aim_video_transport.h"

namespace RoboGo::video {

// Optional local observation only. No observer data enters the transport or pixels.
struct CustomByteBlockTraceObserver {
    std::function<void(std::span<const std::uint8_t>)> on_payload;
    std::function<void(std::int64_t, std::span<const std::uint8_t>, std::int64_t)> on_access_unit;
    std::function<void()> on_reset;
};

struct CustomByteBlockVideoDecoderConfig {
    int max_reorder_frames = 8;
    std::shared_ptr<CustomByteBlockTraceObserver> trace_observer;
    std::size_t max_access_unit_bytes = 512U * 1024U;
    std::size_t max_assembly_bytes = 512U * 1024U;
    int max_frame_dimension = 4096;
    std::size_t max_frame_pixels = 4096U * 4096U;
    std::function<std::uint64_t()> on_reference_reset;
};

struct CustomByteBlockDecodedFrame {
    AimVideoReference aim_reference;
    std::uint32_t frame_id = 0;
    std::int64_t pts = 0;
    bool keyframe = false;
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

class CustomByteBlockVideoDecoder {
public:
    struct Impl;

    explicit CustomByteBlockVideoDecoder(CustomByteBlockVideoDecoderConfig config = {});
    ~CustomByteBlockVideoDecoder();

    CustomByteBlockVideoDecoder(CustomByteBlockVideoDecoder &&) noexcept;
    CustomByteBlockVideoDecoder &operator=(CustomByteBlockVideoDecoder &&) noexcept;

    CustomByteBlockVideoDecoder(const CustomByteBlockVideoDecoder &) = delete;
    CustomByteBlockVideoDecoder &operator=(const CustomByteBlockVideoDecoder &) = delete;

    std::vector<CustomByteBlockDecodedFrame> push_packet_bytes(std::span<const std::uint8_t> wire_bytes,
        std::chrono::steady_clock::time_point received = std::chrono::steady_clock::now());
    std::vector<CustomByteBlockDecodedFrame> flush();
    // Local overload/reconnect recovery; no transport bytes are added.
    void reset_stream();

private:
    CustomByteBlockVideoDecoderConfig config_;
    std::unique_ptr<Impl> impl_;
};

}// namespace RoboGo::video
