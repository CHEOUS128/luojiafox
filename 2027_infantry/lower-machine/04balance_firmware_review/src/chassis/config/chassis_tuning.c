#include "chassis_tuning.h"
#include "chassis_config.h"
#include "chassis_jump_config.h"
#include "chassis_control_config.h"
#include "chassis_follow_config.h"

#include <math.h>

/* 横滚积分与平衡参考。NaN 让腿角参考沿用腿长插值。 */
volatile float tune_roll_ki = ROLL_PID_KI;
volatile float tune_roll_i_limit = ROLL_PID_IOUT;
volatile float tune_balance_pitch_rad = BALANCE_PITCH_DEFAULT_RAD;
volatile float tune_balance_leg_ground_rad = NAN;
volatile float tune_lqr_cross_leg_scale = CHASSIS_DEFAULT_CROSS_LEG_SCALE;

/* 水平质心偏置前馈，启动时关闭。 */
volatile uint8_t tune_com_ff_enable = CHASSIS_DEFAULT_COM_FF_ENABLE;
volatile float tune_com_ff_moment = CHASSIS_DEFAULT_COM_MOMENT_KG_M;

/* 航向跟随与平移。 */
volatile float tune_follow_kp = FOLLOW_KP_RAD_S_PER_DEG;
volatile float tune_follow_rate_limit = FOLLOW_MAX_RATE_RAD_S;
volatile float tune_follow_accel = FOLLOW_RATE_ACCEL_RAD_S2;
volatile float tune_follow_filter_s = FOLLOW_ERROR_FILTER_S;
volatile float tune_gimbal_forward_deg = CHASSIS_GIMBAL_FORWARD_DEG;
volatile float normal_move_scale = CHASSIS_DEFAULT_MOVE_SCALE;
volatile float Plimit = CHASSIS_DEFAULT_TRANSLATION_SCALE;
volatile float Wlimit = CHASSIS_DEFAULT_YAW_SCALE;
volatile float IDEAL_PREPARING_STAND_JUMPING_ANGLE = CHASSIS_DEFAULT_JUMP_ANGLE_RAD;

/* 每组依次是 P、D。保留左右腿和两个阶段各自独立的 RAM 参数。 */
volatile float jump_stand_PD_L[2] = CHASSIS_JUMP_EXTEND_PD;
volatile float jump_stand_PD_R[2] = CHASSIS_JUMP_EXTEND_PD;
volatile float jump_canstacting_PD_L[2] = CHASSIS_JUMP_RETRACT_PD;
volatile float jump_canstacting_PD_R[2] = CHASSIS_JUMP_RETRACT_PD;

/* 原始调试变量只在这里读取。不同组独立验收，不能用一个无效调参值污染整拍。 */
chassis_tuning_status_t chassis_tuning_status;
chassis_parameters_t chassis_parameters;
static const chassis_parameters_t defaults = {
    .motion =
        {
            .move_scale = CHASSIS_DEFAULT_MOVE_SCALE,
            .translation_scale = CHASSIS_DEFAULT_TRANSLATION_SCALE,
            .yaw_scale = CHASSIS_DEFAULT_YAW_SCALE,
            .forward_deg = CHASSIS_GIMBAL_FORWARD_DEG,
            .follow_kp = FOLLOW_KP_RAD_S_PER_DEG,
            .rate_limit_rad_s = FOLLOW_MAX_RATE_RAD_S,
            .accel_rad_s2 = FOLLOW_RATE_ACCEL_RAD_S2,
            .filter_s = FOLLOW_ERROR_FILTER_S,
        },
    .balance = {.roll_ki = ROLL_PID_KI,
                .roll_i_limit = ROLL_PID_IOUT,
                .pitch_rad = BALANCE_PITCH_DEFAULT_RAD,
                .leg_ground_rad = NAN},
    .jump = {.prepare_rad = CHASSIS_DEFAULT_JUMP_ANGLE_RAD,
             .extend_left = CHASSIS_JUMP_EXTEND_PD,
             .extend_right = CHASSIS_JUMP_EXTEND_PD,
             .retract_left = CHASSIS_JUMP_RETRACT_PD,
             .retract_right = CHASSIS_JUMP_RETRACT_PD},
};

void chassis_tuning_reset(void)
{
    chassis_parameters = defaults;
    chassis_tuning_status = (chassis_tuning_status_t){0};
}

static uint32_t sample_motion(chassis_motion_params_t *motion)
{
    uint32_t errors = 0u;
    const float move = normal_move_scale, translation = Plimit, yaw = Wlimit;
    if (isfinite(move) && isfinite(translation) && isfinite(yaw))
    {
        motion->move_scale = move;
        motion->translation_scale = translation;
        motion->yaw_scale = yaw;
    }
    else
        errors |= TUNING_TRANSLATION;

    const float forward = tune_gimbal_forward_deg;
    if (isfinite(forward) && fabsf(forward) <= 180.0f)
        motion->forward_deg = forward;
    else
        errors |= TUNING_FORWARD;

    const float kp = tune_follow_kp, rate = tune_follow_rate_limit;
    const float accel = tune_follow_accel, filter = tune_follow_filter_s;
    if (isfinite(kp) && kp >= 0.0f && isfinite(rate) && rate >= 0.0f && isfinite(accel) && accel > 0.0f &&
        isfinite(filter) && filter >= 0.0f)
    {
        motion->follow_kp = kp;
        motion->rate_limit_rad_s = rate;
        motion->accel_rad_s2 = accel;
        motion->filter_s = filter;
    }
    else
        errors |= TUNING_FOLLOW;
    return errors;
}

static uint32_t sample_balance(chassis_balance_params_t *balance)
{
    uint32_t errors = 0u;
    const float ki = tune_roll_ki, limit = tune_roll_i_limit;
    if (isfinite(ki) && ki >= 0.0f && isfinite(limit) && limit >= 0.0f)
    {
        balance->roll_ki = ki;
        balance->roll_i_limit = fminf(limit, ROLL_PID_OUT);
    }
    else
        errors |= TUNING_ROLL;

    /* NaN 是合法的自动插值请求。插值后的局部角仍由平衡模块按实测腿长检查。 */
    const float pitch = tune_balance_pitch_rad, leg = tune_balance_leg_ground_rad;
    if (isfinite(pitch) && fabsf(pitch) <= BALANCE_PITCH_LIMIT_RAD &&
        (isnan(leg) || (isfinite(leg) && fabsf(leg) <= BALANCE_LEG_GROUND_LIMIT_RAD &&
                        fabsf(leg - pitch) <= BALANCE_LEG_LOCAL_LIMIT_RAD)))
    {
        balance->pitch_rad = pitch;
        balance->leg_ground_rad = leg;
    }
    else
        errors |= TUNING_REFERENCE;

    /* 这两组保留旧控制器的无效输入处理规则。 */
    const float cross = tune_lqr_cross_leg_scale;
    if (isfinite(cross) && cross >= 0.0f && cross <= 1.0f)
        balance->cross_leg_scale = cross;
    else
    {
        balance->cross_leg_scale = 0.0f;
        errors |= TUNING_CROSS_LEG;
    }
    const uint8_t enable = tune_com_ff_enable;
    const float moment = tune_com_ff_moment;
    balance->com_moment_valid = isfinite(moment) && fabsf(moment) <= COM_FF_MAX_MOMENT_KG_M;
    if (enable <= 1u && balance->com_moment_valid)
    {
        balance->com_enabled = enable;
        balance->com_moment_kg_m = moment;
    }
    else
    {
        balance->com_enabled = 0u;
        balance->com_moment_kg_m = 0.0f;
        errors |= TUNING_COM;
    }
    return errors;
}

static uint8_t valid_pd(chassis_pd_t pd)
{
    return isfinite(pd.kp) && isfinite(pd.kd) && pd.kp >= 0.0f && pd.kd >= 0.0f;
}

static uint32_t sample_jump(chassis_jump_params_t *jump)
{
    /* 左右腿和两个阶段作为一组提交，拒绝包含非法系数的整组输入。 */
    const chassis_jump_params_t next = {
        .prepare_rad = IDEAL_PREPARING_STAND_JUMPING_ANGLE,
        .extend_left = {jump_stand_PD_L[0], jump_stand_PD_L[1]},
        .extend_right = {jump_stand_PD_R[0], jump_stand_PD_R[1]},
        .retract_left = {jump_canstacting_PD_L[0], jump_canstacting_PD_L[1]},
        .retract_right = {jump_canstacting_PD_R[0], jump_canstacting_PD_R[1]},
    };
    if (!isfinite(next.prepare_rad) || !valid_pd(next.extend_left) || !valid_pd(next.extend_right) ||
        !valid_pd(next.retract_left) || !valid_pd(next.retract_right))
        return TUNING_JUMP;
    *jump = next;
    return 0u;
}

const chassis_parameters_t *chassis_tuning_sample(void)
{
    uint32_t errors = sample_motion(&chassis_parameters.motion);
    errors |= sample_balance(&chassis_parameters.balance);
    errors |= sample_jump(&chassis_parameters.jump);
    chassis_tuning_status.rejected_mask = errors;
    if (errors)
        ++chassis_tuning_status.rejected_cycles;
    return &chassis_parameters;
}
