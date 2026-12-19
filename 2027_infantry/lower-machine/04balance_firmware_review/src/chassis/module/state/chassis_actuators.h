#ifndef CHASSIS_ACTUATORS_H
#define CHASSIS_ACTUATORS_H

#include "chassis_state.h"
#include "motor_protocol.h"

/* 电机反馈绑定和输出缓存由观测与发送层使用。 */
typedef struct
{
    const motor_measure_t *chassis_motor_measure;
    fp32 accel;
    fp32 speed;
    fp32 speed_set;
    int16_t give_current;
} chassis_motor_t;

typedef struct
{
    dm_motor_measure_t *motor_measure;
    chassis_motor_mode_e motor_mode, last_motor_mode;

    bool_t offline_flag;

    fp32 position;
    fp32 init_position;
    fp32 position_offset;

    fp32 velocity;

    fp32 torque_out, torque_get;
    fp32 velocity_set;
    bool_t velocity_native; /* 摆腿阶段请求原生速度模式。 */
    fp32 max_torque, min_torque;
} joint_motor_t;

typedef struct
{
    motor_measure_t *motor_measure;
    chassis_motor_mode_e motor_mode, last_motor_mode;

    bool_t offline_flag;

    fp32 distance, last_position, position, turns;
    fp32 speed, speed_kf;
    fp32 torque_out, torque_get;
    fp32 last_control_torque;
} foot_motor_t;

#endif
