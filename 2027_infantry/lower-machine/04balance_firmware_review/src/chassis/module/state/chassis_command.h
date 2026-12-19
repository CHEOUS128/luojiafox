#ifndef CHASSIS_COMMAND_H
#define CHASSIS_COMMAND_H

#include "robot_link_types.h"

/* 中断拥有原始帧，控制任务只消费每拍固定的运动指令。 */
typedef struct
{
    float vx_set, vy_set, wz_set, high_set;
    RC_chassis_mode_e chassis_mode;
    uint8_t jump_flag, climb_flag, recovery_flag, auto_flag;
} chassis_command_t;

typedef struct
{
    uint32_t sequence, last_valid_ms, age_ms, invalid_frames, timeout_events;
    uint8_t seen, fresh;
} chassis_link_status_t;

void chassis_command_update(chassis_command_t *command, chassis_link_status_t *status,
                            const chassis_data_t *frame, uint32_t sequence, uint32_t received_ms,
                            uint32_t now_ms);

#endif
