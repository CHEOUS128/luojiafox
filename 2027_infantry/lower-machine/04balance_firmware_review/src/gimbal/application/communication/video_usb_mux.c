#include "video_usb_mux.h"
#include "video_forward.h"
#include <string.h>

#define VIDEO_BYTES 309u
static uint8_t frame[VIDEO_BYTES];
static uint16_t used;
/* 0: seeking; 1: video; 2: first SP byte; 3: control. */
static uint8_t kind;

void video_usb_mux_reset(void)
{
    used = 0u;
    kind = 0u;
}

/* A rejected video frame can contain the next video header after a lost byte.
 * Only retain a plausible video header. Its arbitrary payload must never be
 * replayed into the control parser, even when it contains valid-looking SP. */
static void recover_video_header(void)
{
    uint16_t k;
    for (k = 1u; k < VIDEO_BYTES; ++k) {
        uint16_t left = (uint16_t)(VIDEO_BYTES - k);
        uint8_t crc = 0xffu;
        uint16_t j, bit;
        if (frame[k] != 0xa5u) continue;
        if (left >= 2u && frame[k + 1u] != 0x2cu) continue;
        if (left >= 3u && frame[k + 2u] != 0x01u) continue;
        if (left >= 5u) {
            for (j = 0u; j < 4u; ++j) {
                crc ^= frame[k + j];
                for (bit = 0u; bit < 8u; ++bit)
                    crc = (crc & 1u) ? (uint8_t)((crc >> 1u) ^ 0x8cu) : (uint8_t)(crc >> 1u);
            }
            if (crc != frame[k + 4u]) continue;
        }
        if (left >= 6u && frame[k + 5u] != 0x10u) continue;
        if (left >= 7u && frame[k + 6u] != 0x03u) continue;
        memmove(frame, frame + k, left);
        used = left;
        kind = 1u;
        return;
    }
}

void video_usb_mux_feed(const uint8_t *data, uint16_t length,
                        uint16_t control_bytes, video_usb_control_handler_t control)
{
    uint16_t i;
    if (data == 0 || control == 0 || control_bytes < 4u || control_bytes > VIDEO_BYTES) return;
    for (i = 0u; i < length; ++i) {
        uint8_t byte = data[i];
        if (kind == 2u) {
            if (byte == (uint8_t)'P') {
                frame[used++] = byte;
                kind = 3u;
                continue;
            }
            /* A wrong second byte can itself be the next frame header. */
            kind = 0u;
            used = 0u;
        }
        if (kind == 0u) {
            if (byte == 0xa5u || byte == (uint8_t)'S') {
                frame[0] = byte;
                used = 1u;
                kind = (byte == 0xa5u) ? 1u : 2u;
            }
            continue;
        }
        frame[used++] = byte;
        if (kind == 1u && used == VIDEO_BYTES) {
            kind = 0u;
            used = 0u;
            if (!VideoForward_PushFrame(frame)) recover_video_header();
        } else if (kind == 3u && used == control_bytes) {
            kind = 0u;
            used = 0u;
            control(frame, control_bytes);
        }
    }
}
