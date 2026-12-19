#ifndef CHASSIS_BEHAVIOR_H
#define CHASSIS_BEHAVIOR_H

#include "chassis_command.h"
#include "chassis_state.h"

/* 只在本轮目标规划期间借用这些只读数据。行为层只向独立的 reference 写目标。 */
typedef struct
{
    const chassis_command_t *command;
    const chassis_mode_state_t *mode;
    const chassis_posture_info_t *posture;
    const chassis_odometry_t *odometry;
    float relative_deg, dt_s;
    uint32_t now_ms;
    uint8_t both_ground, any_ground;
    uint8_t balancing, allow_hold;
} chassis_behavior_input_t;

#endif
