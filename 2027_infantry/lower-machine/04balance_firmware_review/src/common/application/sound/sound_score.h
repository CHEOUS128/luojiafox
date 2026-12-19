#ifndef SOUND_SCORE_H
#define SOUND_SCORE_H

#include <stdbool.h>
#include <stdint.h>

/* 音型只描述听到的节奏。来源、排队、重播与消抖由播放器负责。 */
typedef enum
{
    CUE_SILENT,
    CUE_BOOT,
    CUE_RESTORED,
    CUE_LED,
    CUE_PORT
} sound_cue_t;

typedef struct
{
    sound_cue_t kind;
    uint8_t prefix_count;
    uint8_t suffix_count;
    bool rising;
} sound_phrase_t;

uint16_t sound_score_hz(sound_phrase_t phrase, bool upper_board, uint32_t elapsed_ms);

#endif
