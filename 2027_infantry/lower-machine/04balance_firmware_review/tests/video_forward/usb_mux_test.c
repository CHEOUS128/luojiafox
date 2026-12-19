/* Actual mux + actual 2027 CRC implementation; no board or USB device access. */
#include "video_usb_mux.h"
#include "crc8_crc16.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned controls, videos, assertions;
static uint8_t expected_video[309], expected_control[29];
#define CHECK(x) do { ++assertions; if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
uint8_t VideoForward_PushFrame(const uint8_t *frame)
{
    if (frame[0] != 0xa5 || frame[1] != 0x2c || frame[2] != 1 ||
        frame[5] != 0x10 || frame[6] != 3 ||
        !verify_CRC8_check_sum((uint8_t *)frame, 5) ||
        !verify_CRC16_check_sum((uint8_t *)frame, 309)) return 0;
    CHECK(memcmp(frame, expected_video, 309) == 0);
    ++videos;
    return 1;
}
static void accept_control(const uint8_t *frame, uint16_t length)
{
    CHECK(length == 29);
    if (!verify_CRC16_check_sum((uint8_t *)frame, length)) return;
    CHECK(memcmp(frame, expected_control, 29) == 0);
    ++controls;
}
static void reset(void) { video_usb_mux_reset(); controls = videos = 0; }
static void feed(const uint8_t *p, unsigned n)
{ video_usb_mux_feed(p, (uint16_t)n, 29, accept_control); }
int main(void)
{
    uint8_t stream[309 * 3 + 29 * 3], bad[309];
    unsigned n = 0, split, i;
    for (i = 0; i < 29; ++i) expected_control[i] = (uint8_t)(i * 3);
    expected_control[0] = 'S'; expected_control[1] = 'P';
    append_CRC16_check_sum(expected_control, 29);
    memset(expected_video, 0x42, 309);
    expected_video[0] = 0xa5; expected_video[1] = 0x2c; expected_video[2] = 1;
    expected_video[3] = 3; append_CRC8_check_sum(expected_video, 5);
    expected_video[5] = 0x10; expected_video[6] = 3;
    /* A complete valid control frame inside the video payload must stay data. */
    memcpy(expected_video + 60, expected_control, 29);
    append_CRC16_check_sum(expected_video, 309);
    memcpy(stream + n, expected_control, 29); n += 29;
    memcpy(stream + n, expected_video, 309); n += 309;
    memcpy(stream + n, expected_control, 29); n += 29;
    memcpy(stream + n, expected_control, 29); n += 29;
    memcpy(stream + n, expected_video, 309); n += 309;
    for (split = 0; split <= n; ++split) {
        reset(); feed(stream, split); feed(stream + split, n - split);
        CHECK(controls == 3 && videos == 2);
    }
    reset(); for (i = 0; i < n; ++i) feed(stream + i, 1);
    CHECK(controls == 3 && videos == 2);
    /* Actual USB endpoint sized chunks. */
    reset(); for (i = 0; i < n; i += 64) feed(stream + i, n - i < 64 ? n - i : 64);
    CHECK(controls == 3 && videos == 2);
    /* Wrong SP second byte: retain the new S or A5 byte. */
    reset(); feed((const uint8_t *)"S", 1); feed(expected_control, 29);
    feed((const uint8_t *)"S", 1); feed(expected_video, 309);
    CHECK(controls == 1 && videos == 1);
    /* A corrupt video's valid-looking embedded control is never executed. */
    memcpy(bad, expected_video, 309); bad[307] ^= 1;
    reset(); feed(bad, 309); CHECK(controls == 0 && videos == 0);
    feed(expected_control, 29); feed(expected_video, 309);
    CHECK(controls == 1 && videos == 1);
    /* Start 37 bytes into a valid frame, then recover the next complete one. */
    reset(); feed(expected_video + 37, 309 - 37); feed(expected_video, 309);
    CHECK(videos == 1);
    /* One lost byte: preserve the following plausible A5 header across CDC. */
    reset(); feed(expected_video, 308); feed(expected_video, 309);
    CHECK(videos == 1 && controls == 0);
    /* Invalid control CRC is ignored, the following valid control survives. */
    memcpy(bad, expected_control, 29); bad[10] ^= 1;
    reset(); feed(bad, 29); feed(expected_control, 29);
    CHECK(controls == 1 && videos == 0);
    printf("PASS mixed SP/A5 stream: %u checks, all %u split boundaries, byte/64B chunks, corruption and resync\n", assertions, n + 1);
    return 0;
}
