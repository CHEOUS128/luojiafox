#ifndef CHASSIS_CONTACT_H
#define CHASSIS_CONTACT_H
#include "chassis_state.h"
typedef struct
{
    uint32_t left_off_ms, left_on_ms;
    uint32_t right_off_ms, right_on_ms;
} chassis_contact_t;

/* 更新轮端支撑力与左右接地状态。调用前需完成本周期的姿态观测。 */
void chassis_contact_update(chassis_contact_t *timers, chassis_posture_info_t *posture, torque_info_t *torque,
                            flag_info_t *flags, jumping_stage_e stage, uint32_t now);
#endif
