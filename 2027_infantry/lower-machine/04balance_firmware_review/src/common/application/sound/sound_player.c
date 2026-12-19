#include "sound_player.h"
#include <stddef.h>

enum
{
    BOOT_MS = 1000,
    SLOT_MS = 1100,
    QUIET_MS = 1500,
    REMINDER_MS = 5000,
    LED_TIMEOUT_MS = 1500,
    LED_RECOVERY_MS = 500
};

typedef struct
{
    uint32_t flag;
    sound_phrase_t phrase;
} alarm_t;

/* 顺序即轮播顺序。前缀表示类目，尾音个数和升降调区分同类提示。 */
static const alarm_t alarms[] = {
    {SOUND_CAN1_RX, {CUE_PORT, 1, 1, false}},  {SOUND_CAN1_TX, {CUE_PORT, 1, 1, true}},
    {SOUND_CAN2_RX, {CUE_PORT, 1, 2, false}},  {SOUND_CAN2_TX, {CUE_PORT, 1, 2, true}},
    {SOUND_UART1_RX, {CUE_PORT, 2, 1, false}}, {SOUND_UART1_TX, {CUE_PORT, 2, 1, true}},
    {SOUND_UART3_RX, {CUE_PORT, 2, 2, false}}, {SOUND_UART3_TX, {CUE_PORT, 2, 2, true}},
    {SOUND_UART6_RX, {CUE_PORT, 2, 3, false}}, {SOUND_UART6_TX, {CUE_PORT, 2, 3, true}},
    {SOUND_LED_TASK, {.kind = CUE_LED}},
};
#define ALARM_COUNT (sizeof(alarms) / sizeof(alarms[0]))

void sound_player_init(sound_player_t *player, bool upper_board, uint32_t now_ms)
{
    *player =
        (sound_player_t){.started_ms = now_ms, .phrase = {.kind = CUE_BOOT}, .upper_board = upper_board};
}

static void update_led(sound_heartbeat_t *led, uint32_t now_ms, uint32_t count)
{
    uint32_t age = now_ms - led->changed_ms;
    if (led->count != count)
    {
        if (led->offline)
        {
            led->offline = !led->recovering || age > LED_RECOVERY_MS;
            led->recovering = led->offline;
        }
        led->count = count;
        led->changed_ms = now_ms;
    }
    else if (count && age >= LED_TIMEOUT_MS)
    {
        led->offline = true;
        led->recovering = false;
    }
}

static const alarm_t *next_alarm(sound_queue_t *queue, uint32_t errors, uint32_t elapsed_ms)
{
    uint32_t candidates = queue->pending;
    /* 串口状态可能锁存，只在位变化时入队。持续提醒只轮询实时来源。 */
    if (!candidates && elapsed_ms >= REMINDER_MS)
        candidates =
            errors & (SOUND_CAN1_RX | SOUND_CAN1_TX | SOUND_CAN2_RX | SOUND_CAN2_TX | SOUND_LED_TASK);

    for (unsigned int n = 0; candidates && n < ALARM_COUNT; ++n)
    {
        const unsigned int i = (queue->next_source + n) % ALARM_COUNT;
        if (candidates & alarms[i].flag)
        {
            queue->pending &= ~alarms[i].flag;
            queue->next_source = (i + 1u) % ALARM_COUNT;
            return &alarms[i];
        }
    }
    return NULL;
}

static void select_phrase(sound_player_t *player, uint32_t now_ms, uint32_t errors)
{
    sound_queue_t *queue = &player->queue;
    queue->pending |= errors & ~queue->previous;
    queue->previous = errors;
    if (errors)
        queue->last_fault_ms = now_ms;

    /* 排队先于播放时隙检查，避免漏掉开机期间的单次事件。 */
    const uint32_t elapsed = now_ms - player->started_ms;
    const sound_cue_t current = player->phrase.kind;
    if (current == CUE_BOOT && elapsed < BOOT_MS)
        return;
    if ((current == CUE_PORT || current == CUE_LED) && elapsed < SLOT_MS)
        return;

    const alarm_t *next = next_alarm(queue, errors, elapsed);
    if (next)
    {
        player->phrase = next->phrase;
        player->started_ms = now_ms;
        queue->active = true;
    }
    else if (queue->active && !errors && now_ms - queue->last_fault_ms >= QUIET_MS)
    {
        player->phrase = (sound_phrase_t){.kind = CUE_RESTORED};
        player->started_ms = now_ms;
        queue->active = false;
    }
    else if (elapsed >= SLOT_MS)
    {
        player->phrase = (sound_phrase_t){.kind = CUE_SILENT};
    }
}

uint16_t sound_player_step(sound_player_t *player, uint32_t now_ms, uint32_t errors, uint32_t led_count)
{
    update_led(&player->led, now_ms, led_count);
    if (player->led.offline)
        errors |= SOUND_LED_TASK;
    select_phrase(player, now_ms, errors);
    return sound_score_hz(player->phrase, player->upper_board, now_ms - player->started_ms);
}
