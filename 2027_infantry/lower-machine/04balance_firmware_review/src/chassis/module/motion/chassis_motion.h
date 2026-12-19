#ifndef CHASSIS_MOTION_H
#define CHASSIS_MOTION_H

#include "chassis_behavior.h"
#include "chassis_collision.h"
#include "chassis_follow.h"
#include "chassis_position.h"
#include "chassis_parameters.h"
#include "chassis_reference.h"

extern chassis_follow_t chassis_follow;
extern chassis_position_t chassis_position;

/* 指针指向同一实例的持久状态，便于单独回放多组输入。 */
typedef struct
{
    chassis_follow_t *follow;
    chassis_position_t *position;
    chassis_collision_t *collision;
} chassis_motion_state_t;
void chassis_motion_reset(const chassis_motion_state_t *state);

/* 普通运动先确定平移，再处理退离、锁位、航向与横滚补偿。 */
void chassis_motion_update(const chassis_motion_state_t *state, const chassis_behavior_input_t *in,
                           const chassis_motion_params_t *params, chassis_reference_t *ref);
#endif
