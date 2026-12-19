#ifndef CHASSIS_TUNING_H
#define CHASSIS_TUNING_H

#include "chassis_parameters.h"

/* 在线调参接口。调试器按符号名访问这些 RAM 变量，复位时恢复编译默认值。 */
/* roll：每个控制周期同步到 PID，并将已有积分输出收回新限幅内。 */
extern volatile float tune_roll_ki;
extern volatile float tune_roll_i_limit;
/* 跟随：角差单位 deg，输出角速度 rad/s，加速度 rad/s²。 */
extern volatile float tune_follow_kp;
extern volatile float tune_follow_rate_limit;
extern volatile float tune_follow_accel;
extern volatile float tune_follow_filter_s;
/* 实验前馈：开关必须为 1 才生效；moment 单位 kg·m，默认关闭。 */
extern volatile uint8_t tune_com_ff_enable;
extern volatile float tune_com_ff_moment;
/* 标定：云台正前方编码器角度，以及独立的机身/对地腿角参考。 */
extern volatile float tune_gimbal_forward_deg;
extern volatile float tune_balance_pitch_rad;
/* NaN 选择腿长插值，有限值按 rad 手动覆盖。 */
extern volatile float tune_balance_leg_ground_rad;
/* 对侧腿反馈：默认 1 使用完整矩阵，0 可对比之前删减的反馈。 */
extern volatile float tune_lqr_cross_leg_scale;

extern volatile float normal_move_scale;
extern volatile float Plimit, Wlimit;
extern volatile float IDEAL_PREPARING_STAND_JUMPING_ANGLE;

/* 跳跃阶段的腿长 PD，每组按 P、D 排列。 */
extern volatile float jump_stand_PD_L[2];
extern volatile float jump_stand_PD_R[2];
extern volatile float jump_canstacting_PD_L[2];
extern volatile float jump_canstacting_PD_R[2];

enum
{
    TUNING_TRANSLATION = 1u << 0,
    TUNING_FOLLOW = 1u << 1,
    TUNING_FORWARD = 1u << 2,
    TUNING_ROLL = 1u << 3,
    TUNING_REFERENCE = 1u << 4,
    TUNING_CROSS_LEG = 1u << 5,
    TUNING_COM = 1u << 6,
    TUNING_JUMP = 1u << 7
};

typedef struct
{
    uint32_t rejected_mask; /* 本拍拒绝的参数组 */
    uint32_t rejected_cycles;
} chassis_tuning_status_t;

extern chassis_tuning_status_t chassis_tuning_status;
extern chassis_parameters_t chassis_parameters;
void chassis_tuning_reset(void);
const chassis_parameters_t *chassis_tuning_sample(void);
#endif
