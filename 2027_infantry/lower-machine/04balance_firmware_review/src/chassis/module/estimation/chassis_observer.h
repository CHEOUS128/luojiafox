#ifndef CHASSIS_OBSERVER_H
#define CHASSIS_OBSERVER_H

#include "chassis_fwd.h"
#include "chassis_state.h"

extern chassis_odometry_t chassis_odometry;
typedef struct
{
    uint32_t sequence[4], age_ms[4];
    uint8_t fresh_mask, state[4];
} chassis_joint_status_t;
extern chassis_joint_status_t chassis_joint_status;

/* 调用前由任务绑定 IMU 数组。此处绑定电机反馈并清零里程积分。 */
void chassis_observer_init(chassis_move_t *chassis);

/* 每轮先更新反馈与里程估计，再由模式和控制模块读取。 */
void chassis_observer_update(chassis_move_t *chassis, float dt_s);
#endif
