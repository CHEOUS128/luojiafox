#pragma once

#include "app/local_session_capture.h"
#include "platform/platform_util.h"
#include <memory>

namespace RoboGo::app {

inline std::vector<std::uint8_t> ReadMatchSceneCaptureBytes(const std::filesystem::path &path,
                                                           std::uint32_t *verified_crc,
                                                           unsigned duration) {
    auto input = platform_util::OpenBinaryInput(platform_util::PathToUtf8(path));
    if (!input) throw std::runtime_error("找不到场馆录像：" + platform_util::PathToUtf8(path));
    // LJSCENE1, round length in seconds, frames/second, serialized capture length and CRC32.
    std::array<std::uint8_t,24> header{};
    if (!input.read(reinterpret_cast<char *>(header.data()), header.size()) ||
        std::memcmp(header.data(), "LJSCENE1", 8) != 0 ||
        local_capture::UnsignedLe(header,8,4) != duration || local_capture::UnsignedLe(header,12,4) != 20)
        throw std::runtime_error("场馆录像版本或片长不匹配：" + platform_util::PathToUtf8(path));
    const auto length = local_capture::UnsignedLe(header,16,4);
    if (!length || length > 64 * 1024 * 1024)
        throw std::runtime_error("场馆仿真包长度异常，请重新复制完整素材");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(length));
    const auto crc = static_cast<std::uint32_t>(local_capture::UnsignedLe(header,20,4));
    if (!input.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(length)) ||
        input.peek() != std::char_traits<char>::eof() ||
        local_capture::RecordCrc(data) != crc)
        throw std::runtime_error("场馆仿真包校验失败，请重新复制完整素材");
    if (verified_crc) *verified_crc = crc;
    return data;
}

// Own the backing bytes alongside the parsed spans, from selection through logout.
struct MatchSceneSample {
    std::uint32_t crc = 0;
    std::vector<std::uint8_t> bytes;
    local_capture::Capture capture;
    MatchSceneSample() = default;
    MatchSceneSample(const MatchSceneSample &) = delete;
    MatchSceneSample &operator=(const MatchSceneSample &) = delete;
};

} // namespace RoboGo::app
