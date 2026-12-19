#include "chassis_config.h"
#include "chassis_recovery_config.h"
#include "chassis_recovery.h"
#include "user_lib.h"
#include <math.h>
#include <stdbool.h>

/* 缩腿等待条件位图；进入 REC_WAIT 后保留，供波形定位超时原因。 */
enum
{
    RETRACT_WAIT_TRAJECTORY = 1u << 0,
    RETRACT_WAIT_LENGTH_L = 1u << 1,
    RETRACT_WAIT_LENGTH_R = 1u << 2,
    RETRACT_WAIT_SPEED_L = 1u << 3,
    RETRACT_WAIT_SPEED_R = 1u << 4
};

typedef struct
{
    bool ready, stalled;
    float direction;
    float progress_angle, no_progress_s;
    float hold_angle, travel_rad;
    float last_angle; /* 上一拍对地腿角。 */
} swing_leg_state_t;

typedef struct
{
    chassis_recovery_stage_e state;
    bool last_key;
    bool after_swing;
    bool requested;
    bool righting; /* 本次按键在倒地姿态启动，摆腿时保持 MIT。 */
    uint8_t sync_blockers; /* bit0..3 对应本拍尚未就绪的关节。 */
    uint32_t sync_timeouts;
    float elapsed_s, settled_s;
    float swing_direction; /* 双腿统一的机身局部角方向。 */
    swing_leg_state_t swing_L, swing_R;
    float retract_time_s;
    float start_length_L, start_length_R, target_length;
    float start_angle_L, start_angle_R, target_angle;
    float force_bias_L, force_bias_R;
    float torque_bias_L, torque_bias_R;
    float length_error_L, length_error_R; /* 各自缩腿终点 - 实测，m */
    float angle_error_L, angle_error_R;   /* 目标 - 实测，rad */
    uint8_t retract_blockers;
} recovery_state_t;

recovery_state_t recovery;

void chassis_recovery_reset(void)
{
    recovery = (recovery_state_t){0};
}

/* 轨迹插值与单腿坐标转换 */
static float smoothstep(float progress)
{
    progress = fp32_constrain(progress, 0.0f, 1.0f);
    return progress * progress * (3.0f - 2.0f * progress);
}

static float body_leg_angle(const chassis_leg_posture_t *leg, bool right_leg)
{
    /* 缩腿时保持相对机身的角度，右腿镜像成统一方向。 */
    return rad_format(right_leg ? -leg->leg_angle_local : leg->leg_angle_local);
}

static bool leg_in_rear_window(float angle)
{
    return angle >= STARTUP_LEG_ANGLE_MIN_RAD && angle <= STARTUP_LEG_ANGLE_MAX_RAD;
}

static void update_swing_leg(swing_leg_state_t *swing, const chassis_leg_posture_t *leg,
                             bool allow_ready, float dt_s)
{
    const float angle = rad_format(leg->leg_angle);
    swing->last_angle = angle;
    if (!swing->ready && allow_ready && leg_in_rear_window(angle))
    {
        swing->ready = true;
        swing->hold_angle = leg->leg_angle_local;
        /* 到位后锁存，等另一条腿到位。 */
        swing->stalled = false;
        swing->no_progress_s = 0.0f;
    }
    if (swing->ready)
        return;

    /* 未到位且局部腿角长期无进展就中止本次动作。 */
    const float delta = rad_format(leg->leg_angle_local - swing->progress_angle);
    if (fabsf(delta) >= STARTUP_SWING_STALL_PROGRESS_RAD)
    {
        swing->travel_rad += delta;
        swing->progress_angle = leg->leg_angle_local;
        swing->no_progress_s = 0.0f;
    }
    else
        swing->no_progress_s += dt_s;
    swing->stalled = swing->no_progress_s >= STARTUP_SWING_STALL_TIME_S;
}

static float swing_leg_rate(const swing_leg_state_t *swing)
{
    return swing->ready ? 0.0f : swing->direction * LEG_SWING_MOTOR_SPEED_RAD_S;
}

/* 阶段切换及入口初始化 */
static void enter_stage(chassis_recovery_stage_e state)
{
    recovery.state = state;
    recovery.elapsed_s = recovery.settled_s = 0.0f;
}

static float startup_length(const chassis_recovery_frame_t *c)
{
    return fp32_constrain(c->command->high_set, CHASSIS_MIN_HEIGHT_M, CHASSIS_MAX_HEIGHT_M);
}

static bool both_legs_short(const chassis_recovery_frame_t *c)
{
    const float length = startup_length(c);
    return c->posture->chassis_posture_L.leg_length <= length &&
           c->posture->chassis_posture_R.leg_length <= length;
}

/* 恢复和直接进入平衡时都以本拍位置、航向作为保持目标。 */
static void hold_recovery_position(chassis_reference_t *ref, const chassis_posture_info_t *p)
{
    chassis_set_speed(ref, 0.0f, REF_RECOVERY);
    ref->yaw_rate_rad_s = 0.0f;
    chassis_set_position(ref, p->distance_m, 0u, REF_RECOVERY);
    ref->yaw_owner = ref->yaw_rate_owner = REF_RECOVERY;
    ref->yaw_rad = p->yaw_angle_total;
}

static void begin_balance(const chassis_recovery_frame_t *c)
{
    const chassis_posture_info_t *p = c->posture;
    enter_stage(REC_IDLE);
    recovery.retract_blockers = 0u;
    recovery.target_length = startup_length(c);
    c->mode->chassis_balancing_mode = BALANCING_READY;
    c->mode->sport_mode = NORMAL_MOVING_MODE;
    chassis_set_lengths(c->reference, recovery.target_length, recovery.target_length, REF_RECOVERY);
    chassis_set_angles(c->reference, 0.0f, 0.0f, REF_RECOVERY);
    hold_recovery_position(c->reference, p);
    PID_clear(&c->pid->left_length);
    PID_clear(&c->pid->right_length);
    PID_clear(&c->pid->roll);
}

static swing_leg_state_t begin_swing_leg(const chassis_leg_posture_t *leg)
{
    const float angle = rad_format(leg->leg_angle);
    return (swing_leg_state_t){.ready = !recovery.righting && leg_in_rear_window(angle),
                               .direction = STARTUP_SWING_DIRECTION,
                               .progress_angle = leg->leg_angle_local,
                               .last_angle = angle};
}

static void begin_swing(const chassis_recovery_frame_t *c)
{
    enter_stage(REC_SWING);
    recovery.retract_blockers = 0u;
    recovery.length_error_L = recovery.length_error_R = 0.0f;
    recovery.angle_error_L = recovery.angle_error_R = 0.0f;
    recovery.force_bias_L = recovery.force_bias_R = 0.0f;
    recovery.torque_bias_L = recovery.torque_bias_R = 0.0f;
    c->mode->chassis_balancing_mode = FOOT_LAUNCHING;
    PID_clear(&c->pid->left_length);
    PID_clear(&c->pid->right_length);
    PID_clear(&c->pid->roll);
}

static void update_retract_status(const chassis_posture_info_t *p)
{
    recovery.length_error_L = fminf(recovery.start_length_L, recovery.target_length) -
                              p->chassis_posture_L.leg_length;
    recovery.length_error_R = fminf(recovery.start_length_R, recovery.target_length) -
                              p->chassis_posture_R.leg_length;
    recovery.angle_error_L =
        rad_format(recovery.start_angle_L - body_leg_angle(&p->chassis_posture_L, false));
    recovery.angle_error_R = rad_format(recovery.start_angle_R - body_leg_angle(&p->chassis_posture_R, true));
    uint8_t blockers = 0u;
    if (recovery.elapsed_s < recovery.retract_time_s)
        blockers |= RETRACT_WAIT_TRAJECTORY;
    if (!(fabsf(recovery.length_error_L) <= STARTUP_LENGTH_TOLERANCE_M))
        blockers |= RETRACT_WAIT_LENGTH_L;
    if (!(fabsf(recovery.length_error_R) <= STARTUP_LENGTH_TOLERANCE_M))
        blockers |= RETRACT_WAIT_LENGTH_R;
    if (!(fabsf(p->chassis_posture_L.leg_dlength_jacobian) <= STARTUP_SETTLE_SPEED_M_S))
        blockers |= RETRACT_WAIT_SPEED_L;
    if (!(fabsf(p->chassis_posture_R.leg_dlength_jacobian) <= STARTUP_SETTLE_SPEED_M_S))
        blockers |= RETRACT_WAIT_SPEED_R;
    recovery.retract_blockers = blockers;
}

static void begin_retract(const chassis_recovery_frame_t *c)
{
    const chassis_leg_posture_t *left = &c->posture->chassis_posture_L;
    const chassis_leg_posture_t *right = &c->posture->chassis_posture_R;
    enter_stage(REC_RETRACT);
    c->mode->chassis_balancing_mode = JOINT_LAUNCHING;
    recovery.start_length_L = left->leg_length;
    recovery.start_length_R = right->leg_length;
    recovery.start_angle_L = body_leg_angle(left, false);
    recovery.start_angle_R = body_leg_angle(right, true);
    recovery.target_length = startup_length(c);
    recovery.target_angle = STARTUP_SWING_TARGET_ANGLE_RAD;
    const float distance = fmaxf(
        0.0f, fmaxf(left->leg_length - recovery.target_length, right->leg_length - recovery.target_length));
    /* 三次曲线最大斜率为 1.5，确保整段缩腿参考速度不超过设定值。 */
    recovery.retract_time_s = fmaxf(STARTUP_RETRACT_MIN_TIME_S, 1.5f * distance / STARTUP_RETRACT_SPEED_M_S);
    update_retract_status(c->posture);
    /* 氮气弹簧提供被动支撑，不把长腿姿态的力矩反馈灌进收腿 PID。 */
    PID_clear(&c->pid->left_length);
    PID_clear(&c->pid->right_length);
    recovery.force_bias_L = recovery.force_bias_R = 0.0f;
    /* 速度积分不能冻结成收腿阶段的持续推力；改为保持各腿实际后摆角。 */
    recovery.torque_bias_L = recovery.torque_bias_R = 0.0f;
}

static bool fallen(const chassis_posture_info_t *p)
{
    return !(fabsf(p->pitch_angle) <= FALL_PITCH_RAD && fabsf(p->roll_angle) <= FALL_ROLL_RAD);
}

static bool near_upright(const chassis_posture_info_t *p)
{
    return fabsf(p->pitch_angle) <= STARTUP_DIRECT_TILT_RAD &&
           fabsf(p->roll_angle) <= STARTUP_DIRECT_TILT_RAD;
}

static bool can_balance_directly(const chassis_recovery_frame_t *c)
{
    const chassis_posture_info_t *p = c->posture;
    return both_legs_short(c) && near_upright(p) &&
           fabsf(p->chassis_posture_L.leg_angle - c->previous_balance_rad) <= STARTUP_DIRECT_LEG_ERROR_RAD &&
           fabsf(p->chassis_posture_R.leg_angle - c->previous_balance_rad) <= STARTUP_DIRECT_LEG_ERROR_RAD;
}

static void begin_startup(const chassis_recovery_frame_t *c)
{
    /* 前倒时仅 pitch 就能让两腿对地角同时落窗，不能据此跳过扶正。 */
    recovery.righting = recovery.requested && fallen(c->posture);
    recovery.swing_L = begin_swing_leg(&c->posture->chassis_posture_L);
    recovery.swing_R = begin_swing_leg(&c->posture->chassis_posture_R);
    recovery.swing_direction = STARTUP_SWING_DIRECTION;
    if (!recovery.requested && fallen(c->posture))
        enter_stage(REC_WAIT);
    else if (recovery.swing_L.ready && recovery.swing_R.ready)
        begin_retract(c);
    else if (can_balance_directly(c))
        begin_balance(c);
    else if (both_legs_short(c) && !recovery.requested)
        enter_stage(REC_WAIT);
    else
        begin_swing(c);
}

static bool legs_aligned(const chassis_posture_info_t *p)
{
    /* 同一拍对地角之差消除共同的 pitch。允许跨越 ±π。 */
    const float delta = p->chassis_posture_L.leg_angle - p->chassis_posture_R.leg_angle;
    return isfinite(delta) && fabsf(rad_format(delta)) <= STARTUP_MAX_LEG_SPLIT_RAD;
}

static void set_retract_references(const chassis_recovery_frame_t *c)
{
    const float progress =
        recovery.state == REC_BLEND ? 1.0f : smoothstep(recovery.elapsed_s / recovery.retract_time_s);
    const float balance_angle = c->previous_balance_rad;
    const float alpha = recovery.state == REC_BLEND ? chassis_recovery_balance_scale() : 0.0f;
    const float target_left = fminf(recovery.start_length_L, recovery.target_length);
    const float target_right = fminf(recovery.start_length_R, recovery.target_length);
    /* 收腿阶段不伸长已短的腿；只有 LQR 开始交接后才恢复正常站立高度。 */
    const float planned_left = recovery.start_length_L + progress * (target_left - recovery.start_length_L) +
                               alpha * (recovery.target_length - target_left);
    const float planned_right = recovery.start_length_R +
                                progress * (target_right - recovery.start_length_R) +
                                alpha * (recovery.target_length - target_right);
    chassis_set_lengths(c->reference, planned_left, planned_right, REF_RECOVERY);
    /* 缩腿保持相对机身后摆角；LQR 使用对地角，交接时才转换并回配平角。
     * 加 pitch 仅用于生成同坐标的 LQR 参考，不驱动缩腿 PD 去补偿机身姿态。 */
    chassis_set_angles(
        c->reference, (1.0f - alpha) * (recovery.start_angle_L + c->posture->pitch_angle - balance_angle),
        (1.0f - alpha) * (recovery.start_angle_R + c->posture->pitch_angle - balance_angle), REF_RECOVERY);
}

chassis_recovery_stage_e chassis_recovery_stage(void)
{
    return recovery.state;
}

static void begin_sync(const chassis_recovery_frame_t *c, bool after_swing)
{
    enter_stage(REC_SYNC);
    recovery.after_swing = after_swing;
    recovery.sync_blockers = 0x0fu;
    c->mode->chassis_balancing_mode = FOOT_LAUNCHING;
}

static void update_sync(const chassis_recovery_frame_t *c, uint8_t mit_ready_mask)
{
    recovery.sync_blockers = 0x0fu & ~mit_ready_mask;
    if (!recovery.sync_blockers)
    {
        /* 用切换完成后的同一拍反馈锁定起点，绝不沿用摆腿末拍的速度环力矩。 */
        if (!recovery.after_swing)
            begin_startup(c);
        else if (fallen(c->posture) || (recovery.righting && !near_upright(c->posture)))
            enter_stage(REC_WAIT);
        else if (recovery.swing_L.ready && recovery.swing_R.ready && legs_aligned(c->posture))
            begin_retract(c);
        else if (can_balance_directly(c))
            begin_balance(c);
        else
            enter_stage(REC_WAIT);
    }
    else if (recovery.elapsed_s >= STARTUP_SYNC_TIMEOUT_S)
    {
        ++recovery.sync_timeouts;
        enter_stage(REC_WAIT);
    }
}

/* 每拍推进一次。这里只处理阶段变化，公共目标在迁移结束后统一写入。 */
static void advance_recovery(const chassis_recovery_frame_t *c, float dt_s, uint8_t mit_ready_mask,
                             bool pressed)
{
    const chassis_posture_info_t *p = c->posture;
    /* 普通摆腿切换至驱动器速度环，只有倒地摆腿要求 MIT 全程就绪。 */
    const bool moving = recovery.state == REC_SWING || recovery.state == REC_RETRACT ||
                        recovery.state == REC_BLEND;
    if ((recovery.state != REC_IDLE || c->mode->chassis_balancing_mode == FOOT_LAUNCHING) &&
        (c->startup_inhibited || !(dt_s > 0.0f && dt_s <= 0.05f) ||
         ((recovery.state == REC_WAIT || recovery.state == REC_SYNC) && c->motion_requested) ||
         (moving && !c->joints_fresh) ||
         (recovery.state == REC_SWING && recovery.righting && mit_ready_mask != 0x0fu) ||
         ((recovery.state == REC_RETRACT || recovery.state == REC_BLEND) &&
          (mit_ready_mask != 0x0fu || !legs_aligned(p)))))
    {
        enter_stage(REC_WAIT);
        return;
    }
    recovery.elapsed_s += dt_s;
    switch (recovery.state)
    {
    case REC_IDLE:
        if (c->mode->chassis_balancing_mode == FOOT_LAUNCHING)
        {
            recovery.requested = false;
            begin_sync(c, false);
        }
        else if (c->mode->sport_mode != JUMPING_MODE && fallen(p))
        {
            recovery.requested = pressed && !c->startup_inhibited && !c->motion_requested;
            if (recovery.requested)
                begin_sync(c, false);
            else
                enter_stage(REC_WAIT);
        }
        break;

    case REC_WAIT:
        if (pressed)
        {
            recovery.requested = true;
            begin_sync(c, false);
        }
        break;

    case REC_SYNC:
        update_sync(c, mit_ready_mask);
        break;

    case REC_SWING:
    {
        const bool upright = near_upright(p);
        const bool allow_ready = !recovery.righting || upright;
        update_swing_leg(&recovery.swing_L, &p->chassis_posture_L, allow_ready, dt_s);
        update_swing_leg(&recovery.swing_R, &p->chassis_posture_R, allow_ready, dt_s);
        const bool both_ready = recovery.swing_L.ready && recovery.swing_R.ready;
        /* 各腿到位分别锁存，不要求两腿同一拍卡在窄窗口内。 */
        if (recovery.righting)
        {
            /* 不允许错过到位窗口后继续绕圈，或到位后倒下仍继续转。 */
            if (fabsf(recovery.swing_L.travel_rad) >= PI2 || fabsf(recovery.swing_R.travel_rad) >= PI2 ||
                (fallen(p) && (recovery.swing_L.ready || recovery.swing_R.ready)) ||
                (both_ready && !legs_aligned(p)))
            {
                enter_stage(REC_WAIT);
                break;
            }
            recovery.settled_s = both_ready && upright ? recovery.settled_s + dt_s : 0.0f;
        }
        if (recovery.swing_L.stalled || recovery.swing_R.stalled ||
            recovery.elapsed_s >= STARTUP_SWING_TIMEOUT_S)
            enter_stage(REC_WAIT);
        else if (recovery.righting ? recovery.settled_s >= STARTUP_SETTLE_TIME_S
                                   : both_ready || can_balance_directly(c))
            begin_sync(c, true);
        break;
    }

    case REC_RETRACT:
        if (recovery.righting && fallen(p))
        {
            enter_stage(REC_WAIT);
            break;
        }
        update_retract_status(p);
        if (recovery.retract_blockers == 0u)
            recovery.settled_s += dt_s;
        else
            recovery.settled_s = 0.0f;
        if (recovery.settled_s >= STARTUP_SETTLE_TIME_S)
        {
            if (fallen(p))
                enter_stage(REC_WAIT);
            else
                enter_stage(REC_BLEND);
        }
        else if (recovery.elapsed_s >= recovery.retract_time_s + STARTUP_PHASE_TIMEOUT_S)
            enter_stage(REC_WAIT);
        break;

    case REC_BLEND:
        if (fallen(p))
            enter_stage(REC_WAIT);
        else if (recovery.elapsed_s >= STARTUP_LQR_BLEND_TIME_S)
        {
            enter_stage(REC_IDLE);
            c->mode->chassis_balancing_mode = BALANCING_READY;
            c->mode->sport_mode = NORMAL_MOVING_MODE;
        }
        break;
    }
}

void chassis_recovery_update(const chassis_recovery_frame_t *c, float dt_s, uint8_t mit_ready_mask)
{
    const chassis_posture_info_t *p = c->posture;
    const bool key = c->command->recovery_flag != 0u;
    const bool pressed = key && !recovery.last_key;
    /* 板间超时会把动作位清零，不能把该零值当作人为松键。 */
    recovery.last_key = key || c->startup_inhibited;

    if (c->mode->chassis_mode != ENABLE_CHASSIS)
    {
        recovery = (recovery_state_t){.last_key = key};
        return;
    }

    advance_recovery(c, dt_s, mit_ready_mask, pressed);
    if (recovery.state == REC_IDLE)
        return;
    c->mode->sport_mode = NONE;
    c->mode->jumping_stage = FINISHED;
    if (recovery.state == REC_WAIT)
        c->mode->chassis_balancing_mode = NO_FORCE;
    hold_recovery_position(c->reference, p);
    if (recovery.state == REC_RETRACT || recovery.state == REC_BLEND)
        set_retract_references(c);
}

/* 控制计算结束后，仅在此处接管或混合恢复输出。 */
static void clear_commands(torque_info_t *t)
{
    t->foot_balancing_torque_L = t->foot_balancing_torque_R = 0.0f;
    t->foot_moving_torque_L = t->foot_moving_torque_R = 0.0f;
    t->joint_balancing_torque_L = t->joint_balancing_torque_R = 0.0f;
    t->joint_moving_torque_L = t->joint_moving_torque_R = 0.0f;
    t->joint_roll_torque_L = t->joint_roll_torque_R = 0.0f;
    t->joint_stand_torque_L = t->joint_stand_torque_R = 0.0f;
}

static float leg_angle_torque(const chassis_leg_posture_t *leg, bool right_leg, float target_angle)
{
    const float rate_rad_s = right_leg ? -leg->leg_gyro_local : leg->leg_gyro_local;
    return fp32_constrain(STARTUP_ANGLE_KP * rad_format(target_angle - body_leg_angle(leg, right_leg)) -
                              STARTUP_ANGLE_KD * rate_rad_s,
                          -STARTUP_LEG_TORQUE_LIMIT_NM, STARTUP_LEG_TORQUE_LIMIT_NM);
}

static float righting_torque(const swing_leg_state_t *swing, const chassis_leg_posture_t *leg, bool right)
{
    if (swing->ready)
        return leg_angle_torque(leg, right, right ? -swing->hold_angle : swing->hold_angle);
    const float rate = right ? -leg->leg_gyro_local : leg->leg_gyro_local;
    return fp32_constrain(RESCUE_RATE_KP * (swing_leg_rate(swing) - rate),
                          -RESCUE_TORQUE_LIMIT_NM, RESCUE_TORQUE_LIMIT_NM);
}

static float retract_force(pid_type_def *pid, float length, float target)
{
    PID_calc(pid, length, target);
    /* 仅收腿：超调或短腿不输出正向撑长力，也不积累正向积分。 */
    pid->Iout = fminf(pid->Iout, 0.0f);
    pid->out = fp32_constrain(pid->Pout + pid->Iout + pid->Dout, -pid->max_out, 0.0f);
    return pid->out;
}

void chassis_recovery_apply(const chassis_recovery_frame_t *c)
{
    torque_info_t *t = c->torque;
    const chassis_leg_posture_t *left = &c->posture->chassis_posture_L;
    const chassis_leg_posture_t *right = &c->posture->chassis_posture_R;
    c->swing->active = 0u;
    c->swing->left_rad_s = c->swing->right_rad_s = 0.0f;
    switch (recovery.state)
    {
    case REC_IDLE:
        break;
    case REC_SYNC:
    case REC_WAIT:
        clear_commands(t);
        break;
    case REC_SWING:
        clear_commands(t);
        if (recovery.righting)
        {
            /* 只给角向力矩，径向力和轮端保持零，沿用 VMC 的镜像、限幅及斜率限制。 */
            t->joint_balancing_torque_L = righting_torque(&recovery.swing_L, left, false);
            t->joint_balancing_torque_R = righting_torque(&recovery.swing_R, right, true);
            break;
        }
        c->swing->active = !recovery.swing_L.ready || !recovery.swing_R.ready;
        c->swing->left_rad_s = swing_leg_rate(&recovery.swing_L);
        c->swing->right_rad_s = swing_leg_rate(&recovery.swing_R);
        break;
    case REC_RETRACT:
    case REC_BLEND:
    {
        const float alpha = chassis_recovery_balance_scale();
        /* alpha 为零时常规控制器跳过计算，含交接首拍。两条路径每拍只更新一次 PID。 */
        if (alpha == 0.0f)
        {
            clear_commands(t);
            t->joint_stand_torque_L =
                retract_force(&c->pid->left_length, left->leg_length, c->reference->left_m);
            t->joint_stand_torque_R =
                retract_force(&c->pid->right_length, right->leg_length, c->reference->right_m);
        }
        else
        {
            /* 继续用当拍 PID 抑制回弹，只渐入伸腿和前馈。 */
            t->joint_stand_torque_L = (1.0f - alpha) * fminf(c->pid->left_length.out, 0.0f) +
                                      alpha * t->joint_stand_torque_L;
            t->joint_stand_torque_R = (1.0f - alpha) * fminf(c->pid->right_length.out, 0.0f) +
                                      alpha * t->joint_stand_torque_R;
        }
        /* 使用与 LQR 同一条回正轨迹，将参考转回机身坐标，实时更新角误差和阻尼。 */
        const float upright = c->previous_balance_rad - c->posture->pitch_angle;
        const float angle_l = (1.0f - alpha) * recovery.start_angle_L + alpha * upright;
        const float angle_r = (1.0f - alpha) * recovery.start_angle_R + alpha * upright;
        t->joint_balancing_torque_L = (1.0f - alpha) * leg_angle_torque(left, false, angle_l) +
                                      alpha * t->joint_balancing_torque_L;
        t->joint_balancing_torque_R = (1.0f - alpha) * leg_angle_torque(right, true, angle_r) +
                                      alpha * t->joint_balancing_torque_R;
        t->joint_moving_torque_L *= alpha;
        t->joint_moving_torque_R *= alpha;
        t->joint_roll_torque_L *= alpha;
        t->joint_roll_torque_R *= alpha;
        t->foot_balancing_torque_L *= alpha;
        t->foot_balancing_torque_R *= alpha;
        t->foot_moving_torque_L *= alpha;
        t->foot_moving_torque_R *= alpha;
        break;
    }
    }
}

uint8_t chassis_recovery_is_active(void)
{
    return recovery.state != REC_IDLE;
}

float chassis_recovery_balance_scale(void)
{
    if (recovery.state == REC_IDLE)
        return 1.0f;
    if (recovery.state == REC_BLEND)
        return smoothstep(recovery.elapsed_s / STARTUP_LQR_BLEND_TIME_S);
    return 0.0f;
}

float chassis_recovery_joint_torque_limit(void)
{
    if (recovery.state == REC_WAIT || recovery.state == REC_SYNC)
        return 0.0f;
    return STARTUP_JOINT_TORQUE_LIMIT_NM +
           chassis_recovery_balance_scale() * (CHASSIS_JOINT_LIMIT_NM - STARTUP_JOINT_TORQUE_LIMIT_NM);
}
