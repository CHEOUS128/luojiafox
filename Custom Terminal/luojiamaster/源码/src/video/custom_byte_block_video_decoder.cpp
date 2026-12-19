#include "custom_byte_block_video_decoder.h"

namespace RoboGo::video {

namespace {

constexpr std::size_t kSerializedPacketHeaderBytes = 2;
constexpr std::size_t kMaxSupportedPacketBytes = 300;
constexpr std::size_t kTransportLengthPrefixBytes = 2;
constexpr std::size_t kMaxInnerPacketBytes = kMaxSupportedPacketBytes - kTransportLengthPrefixBytes;
constexpr auto kSequenceResyncIdleTimeout = std::chrono::milliseconds(800);
constexpr std::uint16_t kSequenceResyncBackwardThreshold = 2048;

enum class WireFormat {
    Unknown,
    SerializedPacket,
    TransportBundle,
};

struct SerializedPacket {
    std::uint16_t sequence_id = 0;
    std::vector<std::uint8_t> payload;
};

std::uint16_t read_u16_be(const std::uint8_t *input) {
    return static_cast<std::uint16_t>(
            (static_cast<std::uint16_t>(input[0]) << 8) |
            static_cast<std::uint16_t>(input[1]));
}

std::string ffmpeg_error_to_string(const int errnum) {
    std::array<char, AV_ERROR_MAX_STRING_SIZE> buffer{};
    av_strerror(errnum, buffer.data(), buffer.size());
    return std::string(buffer.data());
}

void validate_config(const CustomByteBlockVideoDecoderConfig &config) {
    if (config.max_reorder_frames <= 0) {
        throw std::invalid_argument("CustomByteBlock decoder max_reorder_frames must be positive");
    }
    if (config.max_access_unit_bytes == 0U) {
        throw std::invalid_argument("CustomByteBlock decoder max_access_unit_bytes must be positive");
    }
    if (config.max_assembly_bytes == 0U) {
        throw std::invalid_argument("CustomByteBlock decoder max_assembly_bytes must be positive");
    }
    if (config.max_frame_dimension <= 0) {
        throw std::invalid_argument("CustomByteBlock decoder max_frame_dimension must be positive");
    }
    if (config.max_frame_pixels == 0U) {
        throw std::invalid_argument("CustomByteBlock decoder max_frame_pixels must be positive");
    }
}

SerializedPacket deserialize_serialized_packet(const std::span<const std::uint8_t> wire_bytes) {
    if (wire_bytes.size() < kSerializedPacketHeaderBytes) {
        throw std::invalid_argument("wire packet is smaller than the serialized packet header");
    }
    if (wire_bytes.size() > kMaxSupportedPacketBytes) {
        throw std::invalid_argument("wire packet exceeds 300 bytes");
    }

    SerializedPacket packet;
    packet.sequence_id = read_u16_be(wire_bytes.data());
    packet.payload.assign(wire_bytes.begin() + static_cast<std::ptrdiff_t>(kSerializedPacketHeaderBytes), wire_bytes.end());

    if (packet.payload.empty()) {
        throw std::invalid_argument("serialized packet has empty payload");
    }

    return packet;
}

std::vector<std::span<const std::uint8_t>> unpack_transport_packet_spans(const std::span<const std::uint8_t> transport_packet) {
    if (transport_packet.empty()) {
        throw std::invalid_argument("transport packet is empty");
    }
    if (transport_packet.size() > kMaxSupportedPacketBytes) {
        throw std::invalid_argument("transport packet exceeds 300 bytes");
    }

    std::vector<std::span<const std::uint8_t>> packets;
    std::size_t read_offset = 0U;
    while (read_offset + kTransportLengthPrefixBytes <= transport_packet.size()) {
        const std::uint16_t packet_size = read_u16_be(
                transport_packet.data() + static_cast<std::ptrdiff_t>(read_offset));
        read_offset += kTransportLengthPrefixBytes;

        if (packet_size == 0U) {
            const bool has_non_zero_padding = std::any_of(
                    transport_packet.begin() + static_cast<std::ptrdiff_t>(read_offset),
                    transport_packet.end(),
                    [](const std::uint8_t value) { return value != 0U; });
            if (has_non_zero_padding) {
                throw std::invalid_argument("transport packet has non-zero bytes after padding marker");
            }
            break;
        }

        if (packet_size > kMaxInnerPacketBytes) {
            throw std::invalid_argument("transport packet has an inner packet larger than 298 bytes");
        }
        if (read_offset + packet_size > transport_packet.size()) {
            throw std::invalid_argument("transport packet has a truncated inner packet");
        }

        packets.emplace_back(
                transport_packet.data() + static_cast<std::ptrdiff_t>(read_offset),
                packet_size);
        read_offset += packet_size;
    }

    return packets;
}

const char *wire_format_to_string(const WireFormat format) {
    switch (format) {
        case WireFormat::SerializedPacket:
            return "serialized-packet";
        case WireFormat::TransportBundle:
            return "transport-bundle";
        case WireFormat::Unknown:
        default:
            return "unknown";
    }
}

bool sequence_is_newer(const std::uint16_t lhs, const std::uint16_t rhs) {
    const std::uint16_t delta = static_cast<std::uint16_t>(lhs - rhs);
    return delta != 0U && delta < 0x8000U;
}

std::size_t find_start_code_prefix(const std::uint8_t *data,
                                   const std::size_t size,
                                   const std::size_t offset,
                                   std::size_t *prefix_len) {
    if (prefix_len == nullptr) {
        throw std::invalid_argument("find_start_code_prefix() received null prefix_len");
    }
    if (data == nullptr && size != 0U) {
        throw std::invalid_argument("find_start_code_prefix() received null data with non-zero size");
    }

    for (std::size_t i = offset; (i + 3U) <= size; ++i) {
        if ((i + 4U) <= size &&
            data[i] == 0U &&
            data[i + 1U] == 0U &&
            data[i + 2U] == 0U &&
            data[i + 3U] == 1U) {
            *prefix_len = 4U;
            return i;
        }
        if (data[i] == 0U && data[i + 1U] == 0U && data[i + 2U] == 1U) {
            *prefix_len = 3U;
            return i;
        }
    }

    return size;
}

bool access_unit_has_idr(const std::uint8_t *data, const std::size_t size) {
    if (data == nullptr && size != 0U) {
        throw std::invalid_argument("access_unit_has_idr() received null data with non-zero size");
    }

    std::size_t search_offset = 0U;
    while (search_offset < size) {
        std::size_t prefix_len = 0U;
        const std::size_t prefix_offset = find_start_code_prefix(data, size, search_offset, &prefix_len);
        if (prefix_offset >= size) {
            break;
        }

        const std::size_t nal_header_offset = prefix_offset + prefix_len;
        if (nal_header_offset >= size) {
            break;
        }

        const std::uint8_t nal_type = data[nal_header_offset] & 0x1fU;
        if (nal_type == 5U) {
            return true;
        }

        search_offset = nal_header_offset + 1U;
    }

    return false;
}

}// namespace

struct CustomByteBlockVideoDecoder::Impl {
    struct PendingFrame {
        AimVideoReference reference;
        std::uint32_t frame_id = 0;
        std::int64_t pts = 0;
        bool keyframe = false;
    };

    AimVideoAssembler typed_assembler;
    bool typed_mode = false;
    AimVideoReference current_reference;
    std::uint64_t reference_epoch = 0;
    std::function<std::uint64_t()> on_reference_reset;
    AVCodecContext *codec_context = nullptr;
    AVCodecParserContext *parser = nullptr;
    SwsContext *sws_context = nullptr;
    AVFrame *frame = nullptr;
    AVPacket *packet = nullptr;
    std::deque<PendingFrame> pending_frames;
    std::shared_ptr<CustomByteBlockTraceObserver> trace_observer;
    std::uint64_t parser_epoch = 0;
    std::size_t assembly_bytes = 0;
    int source_width = 0;
    int source_height = 0;
    AVPixelFormat source_format = AV_PIX_FMT_NONE;
    std::uint32_t next_frame_id = 0;
    std::int64_t next_pts = 0;
    bool has_expected_sequence = false;
    std::uint16_t expected_sequence_id = 0;
    bool waiting_for_keyframe = false;   // 丢包/乱序后等下一个 IDR 再解，避免长期花屏
    WireFormat wire_format = WireFormat::Unknown;
    std::chrono::steady_clock::time_point last_packet_time = std::chrono::steady_clock::time_point::min();
};

namespace {

bool multiplication_would_overflow(const std::size_t lhs, const std::size_t rhs) {
    return lhs != 0U && rhs > (std::numeric_limits<std::size_t>::max() / lhs);
}

std::size_t decoded_frame_byte_count(const int width,
                                     const int height,
                                     const CustomByteBlockVideoDecoderConfig &config) {
    if (width <= 0 || height <= 0) {
        throw std::runtime_error("Decoded frame has invalid dimensions");
    }
    if (width > config.max_frame_dimension || height > config.max_frame_dimension) {
        throw std::runtime_error("Decoded frame exceeds configured dimension limit");
    }

    const std::size_t width_u = static_cast<std::size_t>(width);
    const std::size_t height_u = static_cast<std::size_t>(height);
    if (multiplication_would_overflow(width_u, height_u)) {
        throw std::runtime_error("Decoded frame pixel count overflows size_t");
    }

    const std::size_t pixel_count = width_u * height_u;
    if (pixel_count > config.max_frame_pixels) {
        throw std::runtime_error("Decoded frame exceeds configured pixel limit");
    }
    if (multiplication_would_overflow(pixel_count, 4U)) {
        throw std::runtime_error("Decoded frame RGBA byte count overflows size_t");
    }

    return pixel_count * 4U;
}

void free_decoder_impl(CustomByteBlockVideoDecoder::Impl &impl) {
    if (impl.parser != nullptr) {
        av_parser_close(impl.parser);
        impl.parser = nullptr;
    }
    if (impl.packet != nullptr) {
        av_packet_free(&impl.packet);
    }
    if (impl.frame != nullptr) {
        av_frame_free(&impl.frame);
    }
    if (impl.codec_context != nullptr) {
        avcodec_free_context(&impl.codec_context);
    }
    if (impl.sws_context != nullptr) {
        sws_freeContext(impl.sws_context);
        impl.sws_context = nullptr;
    }
}

void reset_parser(CustomByteBlockVideoDecoder::Impl *impl) {
    if (impl == nullptr) {
        throw std::invalid_argument("reset_parser() received null impl");
    }
    if (impl->parser != nullptr) {
        av_parser_close(impl->parser);
        impl->parser = nullptr;
    }
    impl->parser = av_parser_init(AV_CODEC_ID_H264);
    if (impl->parser == nullptr) {
        throw std::runtime_error("Failed to allocate H.264 parser");
    }
    ++impl->parser_epoch;
}

void reset_decoder_after_loss(CustomByteBlockVideoDecoder::Impl *impl) {
    if (impl == nullptr) {
        throw std::invalid_argument("reset_decoder_after_loss() received null impl");
    }
    if (impl->codec_context != nullptr) {
        avcodec_flush_buffers(impl->codec_context);
    }
    impl->pending_frames.clear();
    impl->current_reference = {};
    impl->reference_epoch = impl->on_reference_reset ? impl->on_reference_reset() : impl->reference_epoch + 1;
    if (impl->trace_observer && impl->trace_observer->on_reset) {
        try { impl->trace_observer->on_reset(); }
        catch (...) { impl->trace_observer.reset(); } // Observation cannot change format fallback or pixels.
    }
    impl->assembly_bytes = 0;
    impl->waiting_for_keyframe = true;
    av_frame_unref(impl->frame);
    av_packet_unref(impl->packet);
    reset_parser(impl);
}

void ensure_sws_context(CustomByteBlockVideoDecoder::Impl &impl, const AVFrame *frame) {
    const auto frame_format = static_cast<AVPixelFormat>(frame->format);
    if (impl.sws_context != nullptr &&
        impl.source_width == frame->width &&
        impl.source_height == frame->height &&
        impl.source_format == frame_format) {
        return;
    }

    if (impl.sws_context != nullptr) {
        sws_freeContext(impl.sws_context);
        impl.sws_context = nullptr;
    }

    impl.sws_context = sws_getContext(
            frame->width, frame->height, frame_format,
            frame->width, frame->height, AV_PIX_FMT_RGBA,
            SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (impl.sws_context == nullptr) {
        throw std::runtime_error("Failed to create decoder swscale context");
    }

    impl.source_width = frame->width;
    impl.source_height = frame->height;
    impl.source_format = frame_format;
}

std::vector<CustomByteBlockDecodedFrame> drain_decoded_frames(CustomByteBlockVideoDecoder::Impl &impl,
                                                              const CustomByteBlockVideoDecoderConfig &config) {
    std::vector<CustomByteBlockDecodedFrame> frames;
    while (true) {
        const int ret_receive = avcodec_receive_frame(impl.codec_context, impl.frame);
        if (ret_receive == AVERROR(EAGAIN) || ret_receive == AVERROR_EOF) {
            break;
        }
        if (ret_receive < 0) {
            throw std::runtime_error("Failed to receive decoded frame: " + ffmpeg_error_to_string(ret_receive));
        }

        CustomByteBlockDecodedFrame output;
        output.width = impl.frame->width;
        output.height = impl.frame->height;
        output.rgba.resize(decoded_frame_byte_count(output.width, output.height, config));
        ensure_sws_context(impl, impl.frame);

        std::uint8_t *dst_slices[4] = {nullptr, nullptr, nullptr, nullptr};
        int dst_stride[4] = {0, 0, 0, 0};

        // sws_scale may use SIMD stores that assume FFmpeg-style aligned buffers.
        const int alloc_ret = av_image_alloc(dst_slices,
                                             dst_stride,
                                             output.width,
                                             output.height,
                                             AV_PIX_FMT_RGBA,
                                             32);
        if (alloc_ret < 0) {
            throw std::runtime_error("Failed to allocate temporary RGBA image buffer");
        }

        const int scaled_height = sws_scale(
                impl.sws_context,
                impl.frame->data,
                impl.frame->linesize,
                0,
                impl.frame->height,
                dst_slices,
                dst_stride);
        if (scaled_height != output.height) {
            av_freep(&dst_slices[0]);
            throw std::runtime_error("Failed to convert decoded frame to RGBA");
        }
        for (int y = 0; y < output.height; ++y) {
            const auto *src_row = dst_slices[0] + static_cast<std::ptrdiff_t>(y) * dst_stride[0];
            auto *dst_row = output.rgba.data() +
                            static_cast<std::size_t>(y) * static_cast<std::size_t>(output.width) * 4U;
            std::memcpy(dst_row, src_row, static_cast<std::size_t>(output.width) * 4U);
        }
        av_freep(&dst_slices[0]);

        // Associate by the timestamp actually returned by FFmpeg. Never pair
        // output N with pending input N: buffering, loss and reordering break it.
        output.frame_id = std::numeric_limits<std::uint32_t>::max();
        output.pts = AV_NOPTS_VALUE;
        output.keyframe = (impl.frame->flags & AV_FRAME_FLAG_KEY) != 0;
        const auto actual_pts = impl.frame->pts;
        if (actual_pts != AV_NOPTS_VALUE) {
            const auto found = std::find_if(impl.pending_frames.begin(), impl.pending_frames.end(),
                [actual_pts](const auto &meta) { return meta.pts == actual_pts; });
            if (found != impl.pending_frames.end()) {
                output.aim_reference = found->reference;
                output.frame_id = found->frame_id;
                output.pts = found->pts;
                output.keyframe = found->keyframe;
                impl.pending_frames.erase(found);
            }
        }
        av_frame_unref(impl.frame);
        frames.push_back(std::move(output));
    }
    return frames;
}

std::vector<CustomByteBlockDecodedFrame> decode_access_unit(CustomByteBlockVideoDecoder::Impl *impl,
                                                            const CustomByteBlockVideoDecoderConfig &config,
                                                            const std::uint8_t *access_unit,
                                                            const std::size_t access_unit_size) {
    if (impl == nullptr) {
        throw std::invalid_argument("decode_access_unit() received null impl");
    }
    if (access_unit == nullptr && access_unit_size != 0U) {
        throw std::invalid_argument("decode_access_unit() received null data with non-zero size");
    }
    if (access_unit_size == 0U) {
        return {};
    }

    const bool keyframe = access_unit_has_idr(access_unit, access_unit_size);
    // 【2026-10-28 改回「等关键帧」】之前的诊断版把所有帧都塞进解码器，是为了先确认
    // 链路通不通。现在发送端支持「I+P + 一帧多包」，一旦丢了一个 P 帧，后面的 P 帧
    // 全都引用损坏的参考帧，会一直花屏到下一个 I 帧——诊断版会把这个花屏无限拖长。
    // 所以：丢包/乱序后置 waiting_for_keyframe，跳过非 IDR 帧，等下一个 I 帧再解。
    // 发送端 GOP=5、20fps → 最多等 250ms。想退回诊断版：把下面这段 if 删掉即可。
    if (impl->waiting_for_keyframe) {
        if (!keyframe) {
            return {};
        }
        impl->waiting_for_keyframe = false;
    }

    if (access_unit_size > config.max_access_unit_bytes) {
        SPDLOG_WARN("丢弃过大的 CustomByteBlock 访问单元 bytes={} limit={}",
                    access_unit_size,
                    config.max_access_unit_bytes);
        reset_decoder_after_loss(impl);
        return {};
    }
    if (access_unit_size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        SPDLOG_WARN("丢弃超出 FFmpeg 支持范围的 CustomByteBlock 访问单元 bytes={}",
                    access_unit_size);
        reset_decoder_after_loss(impl);
        return {};
    }

    const int ret_packet = av_new_packet(impl->packet, static_cast<int>(access_unit_size));
    if (ret_packet < 0) {
        SPDLOG_WARN("分配 CustomByteBlock 解码包失败 message={}", ffmpeg_error_to_string(ret_packet));
        reset_decoder_after_loss(impl);
        return {};
    }

    std::memcpy(impl->packet->data, access_unit, access_unit_size);
    impl->packet->pts = impl->next_pts;
    impl->packet->dts = impl->next_pts;
    if (impl->trace_observer && impl->trace_observer->on_access_unit) {
        try { impl->trace_observer->on_access_unit(impl->next_pts,
            std::span<const std::uint8_t>(access_unit, access_unit_size), impl->parser->frame_offset); }
        catch (...) { impl->trace_observer.reset(); }
    }
    impl->packet->flags = keyframe ? AV_PKT_FLAG_KEY : 0;

    std::vector<CustomByteBlockDecodedFrame> output;
    int ret_send = avcodec_send_packet(impl->codec_context, impl->packet);
    if (ret_send == AVERROR(EAGAIN)) {
        try {
            output = drain_decoded_frames(*impl, config);
            ret_send = avcodec_send_packet(impl->codec_context, impl->packet);
        } catch (const std::exception &error) {
            av_packet_unref(impl->packet);
            SPDLOG_WARN("CustomByteBlock 解码输出失败 message={}", error.what());
            reset_decoder_after_loss(impl);
            return {};
        }
    }
    av_packet_unref(impl->packet);
    if (ret_send < 0) {
        SPDLOG_WARN("CustomByteBlock 解码器拒收访问单元 keyframe={} message={}",
                    keyframe,
                    ffmpeg_error_to_string(ret_send));
        impl->waiting_for_keyframe = true;
        reset_decoder_after_loss(impl);
        return output;
    }

    if (impl->pending_frames.size() >= static_cast<std::size_t>(config.max_reorder_frames)) {
        SPDLOG_WARN("CustomByteBlock 解码重排超限，等待关键帧 pending={}", impl->pending_frames.size());
        reset_decoder_after_loss(impl);
        return output;
    }
    impl->pending_frames.push_back({
            impl->current_reference,
            impl->next_frame_id++,
            impl->next_pts++,
            keyframe,
    });

    try {
        auto decoded = drain_decoded_frames(*impl, config);
        output.insert(output.end(), std::make_move_iterator(decoded.begin()), std::make_move_iterator(decoded.end()));
        return output;
    } catch (const std::exception &error) {
        SPDLOG_WARN("CustomByteBlock 解码输出失败 message={}", error.what());
        reset_decoder_after_loss(impl);
        return {};
    }
}

void append_decoded_frames(std::vector<CustomByteBlockDecodedFrame> &target,
                           std::vector<CustomByteBlockDecodedFrame> &&incoming) {
    target.insert(target.end(),
                  std::make_move_iterator(incoming.begin()),
                  std::make_move_iterator(incoming.end()));
}

std::vector<CustomByteBlockDecodedFrame> feed_parser(CustomByteBlockVideoDecoder::Impl *impl,
                                                     const CustomByteBlockVideoDecoderConfig &config,
                                                     const std::uint8_t *payload,
                                                     std::size_t payload_size) {
    if (impl == nullptr) {
        throw std::invalid_argument("feed_parser() received null impl");
    }
    if (payload == nullptr && payload_size != 0U) {
        throw std::invalid_argument("feed_parser() received null payload with non-zero size");
    }

    if (payload_size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        throw std::invalid_argument("parser input exceeds FFmpeg size limit");
    }
    if (impl->trace_observer && impl->trace_observer->on_payload) {
        try { impl->trace_observer->on_payload(std::span<const std::uint8_t>(payload, payload_size)); }
        catch (...) { impl->trace_observer.reset(); }
    }
    std::vector<std::uint8_t> padded(payload_size + AV_INPUT_BUFFER_PADDING_SIZE, 0);
    if (payload_size != 0) std::memcpy(padded.data(), payload, payload_size);
    std::vector<CustomByteBlockDecodedFrame> output;
    const std::uint8_t *cursor = padded.data();
    unsigned no_progress = 0;
    while (payload_size > 0U) {
        std::uint8_t *parsed_data = nullptr;
        int parsed_size = 0;
        const int consumed = av_parser_parse2(
                impl->parser,
                impl->codec_context,
                &parsed_data,
                &parsed_size,
                cursor,
                static_cast<int>(payload_size),
                AV_NOPTS_VALUE,
                AV_NOPTS_VALUE,
                0);
        if (consumed < 0 || static_cast<std::size_t>(consumed) > payload_size) {
            throw std::runtime_error("Failed to parse H.264 byte stream: " + ffmpeg_error_to_string(consumed));
        }
        if (consumed == 0 && ++no_progress > 8) {
            reset_decoder_after_loss(impl);
            return output;
        }
        if (consumed != 0) no_progress = 0;

        cursor += consumed;
        payload_size -= static_cast<std::size_t>(consumed);
        impl->assembly_bytes += static_cast<std::size_t>(consumed);
        if (impl->assembly_bytes > config.max_assembly_bytes) {
            SPDLOG_WARN("CustomByteBlock 解析缓存超限，等待关键帧 bytes={}", impl->assembly_bytes);
            reset_decoder_after_loss(impl);
            return output;
        }

        if (parsed_size > 0) {
            impl->assembly_bytes = 0;
            const auto parser_epoch = impl->parser_epoch;
            append_decoded_frames(
                    output,
                    decode_access_unit(
                            impl,
                            config,
                            parsed_data,
                            static_cast<std::size_t>(parsed_size)));
            // A rejected AU can reset the parser in the middle of this supplied
            // payload. Reset cleared its provenance too, but the real parser
            // continues consuming the remaining bytes. Register precisely that
            // remainder in the new epoch; never subtract a guessed constant.
            if (impl->parser_epoch != parser_epoch && payload_size > 0
                && impl->trace_observer && impl->trace_observer->on_payload) {
                try { impl->trace_observer->on_payload(std::span<const std::uint8_t>(cursor, payload_size)); }
                catch (...) { impl->trace_observer.reset(); }
            }
        }

        if (consumed == 0 && parsed_size == 0) {
            break;
        }
    }

    return output;
}

std::vector<CustomByteBlockDecodedFrame> flush_parser(CustomByteBlockVideoDecoder::Impl *impl,
                                                      const CustomByteBlockVideoDecoderConfig &config) {
    if (impl == nullptr) {
        throw std::invalid_argument("flush_parser() received null impl");
    }

    std::vector<CustomByteBlockDecodedFrame> output;
    while (true) {
        std::uint8_t *parsed_data = nullptr;
        int parsed_size = 0;
        const int consumed = av_parser_parse2(
                impl->parser,
                impl->codec_context,
                &parsed_data,
                &parsed_size,
                nullptr,
                0,
                AV_NOPTS_VALUE,
                AV_NOPTS_VALUE,
                0);
        if (consumed < 0) {
            throw std::runtime_error("Failed while flushing H.264 parser: " + ffmpeg_error_to_string(consumed));
        }
        (void) consumed;

        if (parsed_size <= 0) {
            break;
        }

        append_decoded_frames(
                output,
                decode_access_unit(
                        impl,
                        config,
                        parsed_data,
                        static_cast<std::size_t>(parsed_size)));
    }

    return output;
}

std::vector<CustomByteBlockDecodedFrame> process_serialized_packet(CustomByteBlockVideoDecoder::Impl &impl,
                                                                   const CustomByteBlockVideoDecoderConfig &config,
                                                                   const SerializedPacket &packet) {
    const auto now = std::chrono::steady_clock::now();
    if (!impl.has_expected_sequence) {
        impl.expected_sequence_id = static_cast<std::uint16_t>(packet.sequence_id + 1U);
        impl.has_expected_sequence = true;
    } else if (packet.sequence_id == impl.expected_sequence_id) {
        impl.expected_sequence_id = static_cast<std::uint16_t>(impl.expected_sequence_id + 1U);
    } else if (sequence_is_newer(packet.sequence_id, impl.expected_sequence_id)) {
        // 【2026-10-28】丢包时不再 reset_decoder_after_loss（那会把解码器清空、
        // 每个包都触发一次重置、一帧都出不来），但也不能当作没事发生：
        // 对「I+P」流来说，丢一个 P 帧会让后面所有 P 帧都引用坏参考帧，永久花屏。
        // 折中：只置 waiting_for_keyframe，跳过后续非 IDR 帧，等下一个 I 帧再解。
        // 单包模式（每帧都是 IDR）下这个标志下一帧就自动清掉，没有副作用。
        SPDLOG_WARN("CustomByteBlock 丢包（等下一个关键帧）expected_sequence={} received_sequence={}",
                    impl.expected_sequence_id,
                    packet.sequence_id);
        impl.waiting_for_keyframe = true;
        impl.expected_sequence_id = static_cast<std::uint16_t>(packet.sequence_id + 1U);
        impl.has_expected_sequence = true;
    } else {
        const std::uint16_t backward_distance = static_cast<std::uint16_t>(impl.expected_sequence_id - packet.sequence_id);
        const bool idle_too_long = impl.last_packet_time != std::chrono::steady_clock::time_point::min()
                                   && (now - impl.last_packet_time) > kSequenceResyncIdleTimeout;
        const bool backward_jump_too_large = backward_distance > kSequenceResyncBackwardThreshold;
        if (idle_too_long || backward_jump_too_large) {
            const auto idle_ms = impl.last_packet_time == std::chrono::steady_clock::time_point::min()
                                         ? 0LL
                                         : std::chrono::duration_cast<std::chrono::milliseconds>(now - impl.last_packet_time).count();
            SPDLOG_INFO("CustomByteBlock 序列重同步（等下一个关键帧）expected_sequence={} received_sequence={} idle_ms={} backward_distance={}",
                        impl.expected_sequence_id,
                        packet.sequence_id,
                        idle_ms,
                        backward_distance);
            impl.waiting_for_keyframe = true;
            impl.expected_sequence_id = static_cast<std::uint16_t>(packet.sequence_id + 1U);
            impl.has_expected_sequence = true;
        } else {
            // 极短时间内的乱序/重复包：照常送进解码器（不置 waiting_for_keyframe，
            // 否则一次轻微抖动就要等一个 GOP，画面会一顿一顿的）。
            SPDLOG_DEBUG("CustomByteBlock 乱序或重复包（仍送入解码器）expected_sequence={} received_sequence={}",
                         impl.expected_sequence_id,
                         packet.sequence_id);
        }
    }

    impl.last_packet_time = now;
    return feed_parser(
            &impl,
            config,
            packet.payload.data(),
            packet.payload.size());
}

std::vector<CustomByteBlockDecodedFrame> decode_serialized_packet_bytes(CustomByteBlockVideoDecoder::Impl &impl,
                                                                         const CustomByteBlockVideoDecoderConfig &config,
                                                                         const std::span<const std::uint8_t> wire_bytes) {
    SerializedPacket packet = deserialize_serialized_packet(wire_bytes);
    return process_serialized_packet(impl, config, packet);
}

std::vector<CustomByteBlockDecodedFrame> decode_transport_bundle_bytes(CustomByteBlockVideoDecoder::Impl &impl,
                                                                       const CustomByteBlockVideoDecoderConfig &config,
                                                                       const std::span<const std::uint8_t> wire_bytes) {
    const auto packet_spans = unpack_transport_packet_spans(wire_bytes);
    if (packet_spans.empty()) {
        return {};
    }

    std::vector<CustomByteBlockDecodedFrame> decoded_frames;
    for (const std::span<const std::uint8_t> packet_span: packet_spans) {
        SerializedPacket packet = deserialize_serialized_packet(packet_span);
        append_decoded_frames(decoded_frames, process_serialized_packet(impl, config, packet));
    }
    return decoded_frames;
}

std::vector<CustomByteBlockDecodedFrame> decode_wire_bytes_with_format(CustomByteBlockVideoDecoder::Impl &impl,
                                                                       const CustomByteBlockVideoDecoderConfig &config,
                                                                       const std::span<const std::uint8_t> wire_bytes,
                                                                       const WireFormat format) {
    switch (format) {
        case WireFormat::SerializedPacket:
            return decode_serialized_packet_bytes(impl, config, wire_bytes);
        case WireFormat::TransportBundle:
            return decode_transport_bundle_bytes(impl, config, wire_bytes);
        case WireFormat::Unknown:
        default:
            throw std::invalid_argument("unsupported wire format");
    }
}

bool should_try_transport_first(const WireFormat wire_format, const std::span<const std::uint8_t> wire_bytes) {
    if (wire_format == WireFormat::TransportBundle) {
        return true;
    }
    if (wire_format == WireFormat::SerializedPacket) {
        return false;
    }

    if (wire_bytes.size() == kMaxSupportedPacketBytes) {
        return true;
    }
    if (wire_bytes.size() < kTransportLengthPrefixBytes) {
        return false;
    }

    const std::uint16_t first_inner_size = read_u16_be(wire_bytes.data());
    if (first_inner_size != 0U &&
        first_inner_size <= kMaxInnerPacketBytes &&
        (kTransportLengthPrefixBytes + static_cast<std::size_t>(first_inner_size)) <= wire_bytes.size()) {
        return true;
    }

    return false;
}

}// namespace

CustomByteBlockVideoDecoder::CustomByteBlockVideoDecoder(CustomByteBlockVideoDecoderConfig config)
    : config_(std::move(config)),
      impl_(std::make_unique<Impl>()) {
    validate_config(config_);

    impl_->on_reference_reset = config_.on_reference_reset;
    impl_->trace_observer = config_.trace_observer;
    const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (codec == nullptr) {
        throw std::runtime_error("Unable to find an H.264 decoder");
    }

    impl_->codec_context = avcodec_alloc_context3(codec);
    if (impl_->codec_context == nullptr) {
        throw std::runtime_error("Failed to allocate decoder context");
    }

    // This tiny low-latency stream does not need a frame-thread backlog.
    impl_->codec_context->thread_count = 1;
    const int ret_open = avcodec_open2(impl_->codec_context, codec, nullptr);
    if (ret_open < 0) {
        const std::string message = ffmpeg_error_to_string(ret_open);
        free_decoder_impl(*impl_);
        throw std::runtime_error("Failed to open decoder: " + message);
    }

    impl_->frame = av_frame_alloc();
    impl_->packet = av_packet_alloc();
    if (impl_->frame == nullptr || impl_->packet == nullptr) {
        free_decoder_impl(*impl_);
        throw std::runtime_error("Failed to allocate decoder frame or packet");
    }

    try {
        reset_parser(impl_.get());
    } catch (...) {
        free_decoder_impl(*impl_);
        throw;
    }
}

CustomByteBlockVideoDecoder::~CustomByteBlockVideoDecoder() {
    if (impl_ != nullptr) {
        free_decoder_impl(*impl_);
    }
}

CustomByteBlockVideoDecoder::CustomByteBlockVideoDecoder(CustomByteBlockVideoDecoder &&) noexcept = default;
CustomByteBlockVideoDecoder &CustomByteBlockVideoDecoder::operator=(CustomByteBlockVideoDecoder &&) noexcept = default;

void CustomByteBlockVideoDecoder::reset_stream() {
    reset_decoder_after_loss(impl_.get());
    impl_->has_expected_sequence = false;
    impl_->last_packet_time = std::chrono::steady_clock::time_point::min();
    impl_->wire_format = WireFormat::Unknown;
    impl_->typed_assembler.Reset();
    impl_->typed_mode = false;
}

std::vector<CustomByteBlockDecodedFrame> CustomByteBlockVideoDecoder::push_packet_bytes(
        std::span<const std::uint8_t> wire_bytes, std::chrono::steady_clock::time_point received) {
    const bool typed = wire_bytes.size() >= 2 && wire_bytes[0] == 255 && wire_bytes[1] == 255;
    if (typed) {
        if (!impl_->typed_mode) { reset_decoder_after_loss(impl_.get()); impl_->typed_mode = true; }
        auto assembled = impl_->typed_assembler.Push(wire_bytes, received);
        if (assembled.reset) reset_decoder_after_loss(impl_.get());
        if (!assembled.complete) return {};
        assembled.reference.epoch = impl_->reference_epoch;
        impl_->current_reference = assembled.reference;
        // A typed unit is an encoder AVPacket, not arbitrary bytes for the parser.
        return decode_access_unit(impl_.get(), config_, assembled.access_unit.data(), assembled.access_unit.size());
    }
    if (impl_->typed_mode) {
        reset_decoder_after_loss(impl_.get()); impl_->typed_assembler.Reset();
        impl_->typed_mode = false; impl_->wire_format = WireFormat::Unknown;
        impl_->has_expected_sequence = false;
    }
    impl_->current_reference = {};
    const bool transport_first = should_try_transport_first(impl_->wire_format, wire_bytes);
    const WireFormat primary_format = transport_first ? WireFormat::TransportBundle : WireFormat::SerializedPacket;
    const WireFormat fallback_format = transport_first ? WireFormat::SerializedPacket : WireFormat::TransportBundle;

    try {
        std::vector<CustomByteBlockDecodedFrame> decoded_frames =
                decode_wire_bytes_with_format(*impl_, config_, wire_bytes, primary_format);
        if (impl_->wire_format != primary_format) {
            SPDLOG_INFO("CustomByteBlock 输入包格式切换 old_format={} new_format={}",
                        wire_format_to_string(impl_->wire_format),
                        wire_format_to_string(primary_format));
            impl_->wire_format = primary_format;
        }
        return decoded_frames;
    } catch (const std::exception &primary_error) {
        try {
            std::vector<CustomByteBlockDecodedFrame> decoded_frames =
                    decode_wire_bytes_with_format(*impl_, config_, wire_bytes, fallback_format);
            if (impl_->wire_format != fallback_format) {
                SPDLOG_INFO("CustomByteBlock 输入包格式切换 old_format={} new_format={}",
                            wire_format_to_string(impl_->wire_format),
                            wire_format_to_string(fallback_format));
                impl_->wire_format = fallback_format;
            }
            SPDLOG_DEBUG("CustomByteBlock 输入包按 {} 解析失败，已自动回退到 {} bytes={} primary_error={}",
                         wire_format_to_string(primary_format),
                         wire_format_to_string(fallback_format),
                         wire_bytes.size(),
                         primary_error.what());
            return decoded_frames;
        } catch (const std::exception &fallback_error) {
            SPDLOG_WARN("丢弃无效的 CustomByteBlock 输入包 bytes={} primary_format={} primary_error={} fallback_format={} fallback_error={}",
                        wire_bytes.size(),
                        wire_format_to_string(primary_format),
                        primary_error.what(),
                        wire_format_to_string(fallback_format),
                        fallback_error.what());
            return {};
        }
    }
}

std::vector<CustomByteBlockDecodedFrame> CustomByteBlockVideoDecoder::flush() {
    std::vector<CustomByteBlockDecodedFrame> output;
    try {
        append_decoded_frames(output, flush_parser(impl_.get(), config_));

        const int ret_send = avcodec_send_packet(impl_->codec_context, nullptr);
        if (ret_send < 0 && ret_send != AVERROR_EOF) {
            reset_decoder_after_loss(impl_.get());
            throw std::runtime_error("Failed to flush decoder: " + ffmpeg_error_to_string(ret_send));
        }

        append_decoded_frames(output, drain_decoded_frames(*impl_, config_));
        return output;
    } catch (...) {
        reset_decoder_after_loss(impl_.get());
        throw;
    }
}

}// namespace RoboGo::video
