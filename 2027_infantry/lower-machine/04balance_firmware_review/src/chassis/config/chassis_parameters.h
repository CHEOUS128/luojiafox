#ifndef CHASSIS_PARAMETERS_H
#define CHASSIS_PARAMETERS_H
#include <stdint.h>

/* 每个控制周期只采样一次。算法接收普通只读数据，不持有调试器变量的地址。 */
typedef struct
{
    float move_scale, translation_scale, yaw_scale;
    float forward_deg, follow_kp, rate_limit_rad_s, accel_rad_s2, filter_s;
} chassis_motion_params_t;

typedef struct
{
    float roll_ki, roll_i_limit;
    float pitch_rad, leg_ground_rad, cross_leg_scale;
    float com_moment_kg_m;
    uint8_t com_enabled;
    uint8_t com_moment_valid; /* 主动关闭时渐退，力矩无效时立即清零。 */
} chassis_balance_params_t;

typedef struct
{
    float kp, kd;
} chassis_pd_t;

typedef struct
{
    float prepare_rad;
    chassis_pd_t extend_left, extend_right, retract_left, retract_right;
} chassis_jump_params_t;

typedef struct
{
    chassis_motion_params_t motion;
    chassis_balance_params_t balance;
    chassis_jump_params_t jump;
} chassis_parameters_t;

#endif
