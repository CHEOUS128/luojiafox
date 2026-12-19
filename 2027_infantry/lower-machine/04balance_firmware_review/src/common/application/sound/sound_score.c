#include "sound_score.h"
#include <stddef.h>

typedef struct
{
    uint16_t hz;
    uint16_t end_ms; /* 曲首到音符结束的累计时长 */
} note_t;

enum
{
    BOOT_LOWER,
    BOOT_UPPER,
    RESTORED,
};

static const note_t tunes[][6] = {
    [BOOT_LOWER] = {{523, 80}, {0, 100}, {659, 180}, {0, 200}, {784, 350}},
    [BOOT_UPPER] = {{0, 440}, {988, 520}, {0, 540}, {1175, 620}, {0, 640}, {1568, 820}},
    [RESTORED] = {{1047, 70}, {0, 100}, {1568, 210}},
};

static uint16_t port_hz(sound_phrase_t phrase, bool upper, uint32_t ms)
{
    if (ms < 360)
    {
        const bool on = phrase.prefix_count == 1 ? ms < 240 : ms < 90 || (ms >= 160 && ms < 250);
        return on ? (upper ? 1568 : 784) : 0;
    }

    const uint32_t tail = ms - 360;
    if (tail >= 160u * phrase.suffix_count || tail % 160u >= 90u)
        return 0;
    return phrase.rising ? (upper ? 2349 : 1175) : (upper ? 1047 : 523);
}

uint16_t sound_score_hz(sound_phrase_t phrase, bool upper_board, uint32_t elapsed_ms)
{
    const note_t *notes;
    switch (phrase.kind)
    {
    case CUE_BOOT:
        notes = tunes[upper_board ? BOOT_UPPER : BOOT_LOWER];
        break;
    case CUE_RESTORED:
        notes = tunes[RESTORED];
        break;
    case CUE_PORT:
        return port_hz(phrase, upper_board, elapsed_ms);
    case CUE_LED:
        if (elapsed_ms < 280 || (elapsed_ms >= 370 && elapsed_ms < 460))
            return upper_board ? 1568 : 784;
        return 0;
    default:
        return 0;
    }

    for (size_t i = 0; i < sizeof(tunes[0]) / sizeof(note_t); ++i)
        if (elapsed_ms < notes[i].end_ms)
            return notes[i].hz;
    return 0;
}
