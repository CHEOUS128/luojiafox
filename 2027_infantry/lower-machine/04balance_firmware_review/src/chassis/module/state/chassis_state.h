#ifndef CHASSIS_STATE_H
#define CHASSIS_STATE_H

/* 纯数据类型。此处不引入板级句柄、驱动或 RTOS。 */
#include <stdint.h>
#include "firmware_types.h"
#include "chassis_leg_math.h"

typedef enum
{
    ENABLE_CHASSIS = 0,
    DISABLE_CHASSIS,
} chassis_mode_e;

typedef enum
{
    NO_FORCE,        /* 遥控失能，或倒地后卸力等待 */
    FOOT_LAUNCHING,  /* 双腿按对地角摆腿到位 */
    JOINT_LAUNCHING, /* 固定腿角缩腿，随后渐进接入 LQR 并回站立角 */
    BALANCING_READY, /* 正常平衡控制 */
} chassis_balancing_mode_e;

typedef enum
{
    NONE,
    NORMAL_MOVING_MODE,
    JUMPING_MODE,
    FLY_MODE,
    TK_MODE,
} sport_mode_e;

typedef enum
{
    READY_TO_JUMP,
    PREPARING_LANDING,
    PREPARING_STAND_JUMPING,
    RETRACTING_LEGS,
    EXTENDING_LEGS,
    RETRACTING_AFTER_EXTENSION,
    FINISHED,
} jumping_stage_e;

/* 历史源码兼容。保留旧阶段编号和调试枚举值。 */
#define CONSTACTING_LEGS RETRACTING_LEGS
#define CONSTACTING_LEGS_2 RETRACTING_AFTER_EXTENSION

typedef enum
{
    NOT_DEFINE,
    STANDING_JUMP,
} jumping_mode_e;

typedef enum
{
    NORMAL_MODE = 0,
    HIGH_MODE,
    EXTREMELY_HIGH_MODE,
} chassis_high_mode_e;

typedef enum
{
    MOTOR_NO_FORCE = 0,
    MOTOR_FORCE,
} chassis_motor_mode_e;

typedef enum
{
    ON_GROUND = 0,
    OFF_GROUND = 1,
} suspend_flag_e;

typedef struct
{
    chassis_mode_e chassis_mode, last_chassis_mode;
    chassis_balancing_mode_e chassis_balancing_mode, last_chassis_balancing_mode;
    sport_mode_e sport_mode, last_sport_mode;

    jumping_mode_e jumping_mode, last_jumping_mode;
    jumping_stage_e jumping_stage, last_jumping_stage;

    chassis_high_mode_e chassis_high_mode, last_chassis_high_mode;
} chassis_mode_state_t;

typedef struct
{
    const fp32 *chassis_INS_angle_point;
    const fp32 *chassis_INS_gyro_point;
    const fp32 *chassis_INS_accel_point;
    fp32 yaw_angle, yaw_angle_last, yaw_angle_total, pitch_angle, roll_angle, last_pitch_angle, yaw_round_cnt;
    fp32 yaw_gyro, pitch_gyro, roll_gyro, last_pitch_gyro;
    fp32 yaw_accel, pitch_accel, roll_accel;
    fp32 x_accel, y_accel, z_accel;

    /* 命名别名共享同一存储，旧调试表达式继续可用。 */
    union
    {
        fp32 yaw_ref_rad;
        fp32 yaw_angle_sett;
    };
    fp32 pitch_angle_set, roll_angle_set;
    fp32 yaw_gyro_set, pitch_gyro_set, roll_gyro_set;

    fp32 ideal_high;
    chassis_leg_posture_t chassis_posture_L;
    chassis_leg_posture_t chassis_posture_R;
    fp32 foot_roll_angle;
    /* 早期观测字段，保留偏移以兼容已有调试布局。 */
    fp32 xc, yc, xb, yb;
    fp32 Q2;

    uint16_t position_lock_flag, position_lock_state;
    uint16_t yaw_lock_flag;
    fp32 foot_distance;
    union
    {
        fp32 distance_m;
        fp32 foot_distance_K;
    };
    fp32 foot_distance_set, target_distance_set;
    fp32 foot_speed;
    union
    {
        fp32 speed_m_s;
        fp32 foot_speed_KF;
    };
    fp32 foot_speed_set;

    /* 车体与左右轮加速度 */
    fp32 chassis_accel;
    fp32 foot_accel_L, foot_accel_R;
} chassis_posture_info_t;

typedef struct
{
    /* 水平方向的轮端与关节力矩 */
    fp32 foot_balancing_torque_L, foot_balancing_torque_R;
    fp32 foot_moving_torque_L, foot_moving_torque_R;
    fp32 foot_horizontal_torque_L, foot_horizontal_torque_R;

    fp32 joint_balancing_torque_L, joint_balancing_torque_R;
    fp32 joint_moving_torque_L, joint_moving_torque_R;
    fp32 joint_prevent_splits_torque_L, joint_prevent_splits_torque_R;
    fp32 joint_horizontal_torque_L, joint_horizontal_torque_R;

    fp32 joint_roll_torque_L, joint_roll_torque_R;

    // 腿角力矩映射出的电机力矩分量，单位 N*m，输出限幅前。
    // temp1/temp2 顺序与正解一致：左侧1/2号，右侧4/3号。
    fp32 joint_horizontal_torque_temp1_R, joint_horizontal_torque_temp2_R;
    fp32 joint_horizontal_torque_temp1_L, joint_horizontal_torque_temp2_L;

    fp32 yaw_torque;

    /* 腿长方向的力与映射结果 */
    fp32 joint_stand_torque_L, joint_stand_torque_R;
    fp32 last_control_torque_L, last_control_torque_R;
    fp32 joint_vertical_torque_L, joint_vertical_torque_R;
    fp32 joint_real_vertical_torque_L, joint_real_vertical_torque_R;

    // 腿长方向力映射出的电机力矩分量，单位 N*m，输出限幅前。
    // 与同名 horizontal 分量相加后赋给对应电机；不是实测反馈力矩。
    fp32 joint_vertical_torque_temp1_R, joint_vertical_torque_temp2_R;
    fp32 joint_vertical_torque_temp1_L, joint_vertical_torque_temp2_L;

    union
    {
        fp32 projected_force_left_n;
        fp32 forque_L;
    };
    union
    {
        fp32 projected_force_right_n;
        fp32 forque_R;
    };
    fp32 supportive_force_L, supportive_force_R, last_supportive_force_L, last_supportive_force_R;
    fp32 balance_force_L, balance_force_R;
} torque_info_t;

/* 接地、功率及跳跃阶段标志 */
typedef struct
{
    bool_t init_flag;
    suspend_flag_e suspend_flag_L, last_suspend_flag_L;
    suspend_flag_e suspend_flag_R, last_suspend_flag_R;
    bool_t rotation_flag;
    bool_t set_pos_after_moving;
    bool_t overpower_warning_flag;
    bool_t last_overpower_warning_flag;

    // 跳跃相关标志
    uint8_t jump_prepare_complete; // 跳跃准备完成标志
    uint32_t jump_prepare_timer;   // 跳跃准备计时器
    uint32_t jump_extend_timer;    // 伸腿计时器
    uint32_t jump_contact_timer;   // 接触计时器
} flag_info_t;

/* 左右腿 VMC 雅可比矩阵及逆矩阵 */
typedef struct
{
    fp32 J1_L, J2_L;
    fp32 J3_L, J4_L;
    fp32 J1_R, J2_R;
    fp32 J3_R, J4_R;
    fp32 invJ1_L, invJ2_L;
    fp32 invJ3_L, invJ4_L;
    fp32 invJ1_R, invJ2_R;
    fp32 invJ3_R, invJ4_R;
} mapping_info_t;

/* 速度以车体前方为正，单位 m/s。距离是速度对时间的积分，单位 m。 */
typedef struct
{
    uint8_t imu_fresh, wheels_fresh, yaw_fresh;
    uint8_t sample_valid;
    uint8_t stationary_filter;
    float stationary_time_s;
    float forward_accel_m_s2;
    float speed_m_s;
    float distance_m;
    float accel_bias_m_s2;
    int16_t left_current, right_current;
    uint8_t fusion_valid;
} chassis_odometry_t;

#endif
