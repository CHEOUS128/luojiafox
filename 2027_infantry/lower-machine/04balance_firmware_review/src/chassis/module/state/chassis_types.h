#ifndef CHASSIS_TYPES_H
#define CHASSIS_TYPES_H

/* 任务持有的完整运行状态。行为模块通过 chassis_behavior.h 接收只读输入。 */
#include "firmware_types.h"
#include "chassis_fwd.h"
#include "robot_link_types.h"
#include "chassis_command.h"
#include "chassis_reference.h"
#include "super_power_protocol.h"
#include "chassis_io.h"
#include "chassis_config.h"
#include "chassis_leg_math.h"
#include "remote_control.h"
#include "user_lib.h"
#include "gimbal_motor.h"
#include "chassis_state.h"
#include "chassis_actuators.h"

struct chassis_move
{
    /* 模式、反馈和力矩映射 */
    chassis_mode_state_t mode;
    flag_info_t flag_info;
    chassis_posture_info_t chassis_posture_info;
    torque_info_t torque_info;
    mapping_info_t mapping_info;
    /* 结构化视图与已有调试字段共用存储。 */
    union
    {
        chassis_swing_t swing;
        struct
        {
            uint8_t swing_velocity_active;
            fp32 swing_rate_L, swing_rate_R;
        };
    };

    /* 外部数据绑定 */
    const RC_ctrl_t *chassis_RC;
    const fp32 *chassis_INS_angle;
    const fp32 *chassis_INS_gyro;
    const fp32 *chassis_INS_accel;
    const chassis_data_t *chassis_data_; /* 旧 UI 使用的原始帧指针。 */

    /* 电机状态与 PID 实例 */
    chassis_motor_t motor_chassis[4];
    pid_type_def motor_speed_pid[4];
    union
    {
        chassis_pid_bank_t controllers;
        struct
        {
            pid_type_def leg_L_length_pid, leg_R_length_pid, chassis_roll_pid;
        };
    };

    /* 车体坐标系，前、左、逆时针为正。线速度 m/s，角速度 rad/s。 */
    fp32 vx, vy, wz;
    fp32 vx_set, vy_set, wz_set;
    fp32 chassis_yaw_set;
    fp32 vx_max_speed, vx_min_speed;
    fp32 vy_max_speed, vy_min_speed;

    gimbal_motor_t gimbal_yaw_motor;
    joint_motor_t joint_motor_1, joint_motor_2, joint_motor_3, joint_motor_4;
    foot_motor_t foot_motor_L, foot_motor_R;
    fp32 distance;
    super_power_t super_power;

    /* 本周期的时间、输入快照与最终目标，由控制任务独占。 */
    uint32_t cycle_ms;
    float neutral_s; /* 失能且反馈稳定、摇杆回中的连续时长。 */
    uint8_t arm_blockers; /* 1 链路，2 传感器，4 指令，8 未完成失能确认。 */
    chassis_command_t command;
    chassis_reference_t reference;
};

#endif
