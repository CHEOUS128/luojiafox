#ifndef CHASSIS_CONTROL_H
#define CHASSIS_CONTROL_H

#include "chassis_io.h"
#include "chassis_parameters.h"

/* 阶段切换完成后由调度层一次性给出，控制器不访问行为状态机。 */
typedef struct
{
    float balance_scale, joint_limit_nm, slew_nm_s;
    uint8_t balancing, recovering, block_torque, length_only;
} chassis_control_policy_t;

typedef struct
{
    const chassis_mode_state_t *mode;
    const flag_info_t *flags;
    const chassis_posture_info_t *posture;
    const chassis_reference_t *reference;
    const chassis_swing_t *swing;
    chassis_control_policy_t policy;
    float previous_nm[4]; /* 速度模式退出时使用实测力矩，否则取上一拍输出。 */
    uint8_t actuator_limited;
    chassis_pid_bank_t *pid;
    torque_info_t *torque;
    mapping_info_t *mapping;
    chassis_output_t *output;
} chassis_control_frame_t;

void chassis_control_init(chassis_pid_bank_t *pid);
void chassis_control_calculate(const chassis_control_frame_t *frame, const chassis_odometry_t *odometry,
                               const chassis_parameters_t *params, float dt_s);
void chassis_control_map(const chassis_control_frame_t *frame, float dt_s);
float chassis_control_get_leg_angle_reference(void);
#endif
