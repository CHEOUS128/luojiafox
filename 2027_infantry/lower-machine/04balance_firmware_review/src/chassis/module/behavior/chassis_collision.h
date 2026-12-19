#ifndef CHASSIS_COLLISION_H
#define CHASSIS_COLLISION_H
#include "chassis_behavior.h"
#include "chassis_reference.h"

typedef enum
{
    COLLISION_IDLE,
    COLLISION_BRAKE,
    COLLISION_RETREAT,
    COLLISION_HOLD
} chassis_collision_state_e;
typedef struct
{
    chassis_collision_state_e state;
    uint8_t observer_valid;
    float external_force_n; /* 纵向扰动力估计，N。 */
    float force_filtered_n;
    float impact_delta_v_m_s; /* 冲量除以质量，保留方向，m/s。 */
    float ready_time_s, push_time_s, hit_time_s, stage_time_s, neutral_time_s;
    float retreat_direction, start_distance_m, heading_rad, speed_ref_m_s;
    uint32_t events;
} chassis_collision_t;
extern chassis_collision_t chassis_collision;
/* 普通速度计算后、锁位与航向规划前调用。 */
void chassis_collision_update(chassis_collision_t *s, const chassis_behavior_input_t *input,
                              chassis_reference_t *ref);
#endif
