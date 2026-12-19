#ifndef SOUND_PLAYER_H
#define SOUND_PLAYER_H

#include "sound_score.h"

/* 每个标志仅标识板上端口及方向，无报文 ID 或业务设备含义。 */
enum
{
    SOUND_CAN1_RX = 1u << 0,
    SOUND_CAN1_TX = 1u << 1,
    SOUND_CAN2_RX = 1u << 2,
    SOUND_CAN2_TX = 1u << 3,
    SOUND_UART1_RX = 1u << 4,
    SOUND_UART1_TX = 1u << 5,
    SOUND_UART3_RX = 1u << 6,
    SOUND_UART3_TX = 1u << 7,
    SOUND_UART6_RX = 1u << 8,
    SOUND_UART6_TX = 1u << 9,
    SOUND_LED_TASK = 1u << 10
};

typedef struct
{
    uint32_t count;
    uint32_t changed_ms;
    bool offline;
    bool recovering;
} sound_heartbeat_t;

typedef struct
{
    uint32_t last_fault_ms;
    uint32_t previous;
    uint32_t pending;
    unsigned int next_source;
    bool active;
} sound_queue_t;

typedef struct
{
    sound_heartbeat_t led;
    sound_queue_t queue;
    sound_phrase_t phrase;
    uint32_t started_ms;
    bool upper_board;
} sound_player_t;

void sound_player_init(sound_player_t *player, bool upper_board, uint32_t now_ms);
/* 输入为端口错误位图和灯效任务更新计数。返回当前音高，0 表示休止。 */
uint16_t sound_player_step(sound_player_t *player, uint32_t now_ms, uint32_t errors, uint32_t led_count);

#endif
