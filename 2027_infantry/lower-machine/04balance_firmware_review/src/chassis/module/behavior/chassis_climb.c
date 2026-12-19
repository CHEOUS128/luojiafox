#include "chassis_climb.h"
#include "chassis_climb_config.h"
#include "chassis_config.h"
#include "user_lib.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    climb_state_e state;

    uint32_t state_start_ms;
    uint32_t condition_start_ms;

    fp32 normal_length_m;
    fp32 motion_start_m;
    fp32 abort_hold_m;

    fp32 last_left_m;
    fp32 last_right_m;
    fp32 return_left_m;
    fp32 return_right_m;
    bool target_valid;

    bool riser_detected;
    bool last_command;
} climb_context_t;

/* 上电和独立回放均先等按键释放，再接受新的上升沿。 */
climb_context_t climbContext;

void chassis_climb_reset(void)
{
    climbContext = (climb_context_t){.state = CLIMB_IDLE,
                                     .normal_length_m = CLIMB_DEFAULT_LENGTH_M,
                                     .motion_start_m = CLIMB_DEFAULT_LENGTH_M,
                                     .abort_hold_m = CLIMB_DEFAULT_LENGTH_M,
                                     .last_command = true};
}

static bool climb_condition_hold(climb_context_t *ctx, bool condition, uint32_t now, uint32_t duration_ms)
{
    if (!condition)
    {
        ctx->condition_start_ms = 0u;
        return false;
    }

    if (ctx->condition_start_ms == 0u)
        ctx->condition_start_ms = now;

    return ctx->condition_start_ms != 0u && now - ctx->condition_start_ms >= duration_ms;
}

static void climb_enter_state(climb_context_t *ctx, climb_state_e state, uint32_t now)
{
    ctx->state = state;
    ctx->state_start_ms = now;
    ctx->condition_start_ms = 0u;
}

static void climb_reset(climb_context_t *ctx)
{
    ctx->state = CLIMB_IDLE;
    ctx->state_start_ms = 0u;
    ctx->condition_start_ms = 0u;

    ctx->riser_detected = false;
    ctx->target_valid = false;

    /* 保留上一拍按键状态，长按不会在退出时重新触发。 */
}

static void climb_enter_abort(climb_context_t *ctx, const chassis_posture_info_t *posture, uint32_t now)
{
    ctx->abort_hold_m =
        0.5f * (posture->chassis_posture_L.leg_length + posture->chassis_posture_R.leg_length);

    if (!isfinite(ctx->abort_hold_m))
        ctx->abort_hold_m = ctx->normal_length_m;

    climb_enter_state(ctx, CLIMB_ABORT, now);
}

/* 同步保存左右目标，供退出时连续交接。 */
static void climb_set_leg_targets(climb_context_t *ctx, chassis_reference_t *ref, fp32 left, fp32 right)
{
    chassis_set_lengths(ref, left, right, REF_CLIMB);

    ctx->last_left_m = left;
    ctx->last_right_m = right;
    ctx->target_valid = true;
}

static void climb_set_leg_length(climb_context_t *ctx, chassis_reference_t *ref, fp32 length)
{
    climb_set_leg_targets(ctx, ref, length, length);
}

static void climb_enter_return(climb_context_t *ctx, const chassis_posture_info_t *posture,
                               chassis_reference_t *ref, uint32_t now)
{
    /* 从上次攀爬目标开始交接，避免本拍普通目标或实测值让 PID 误差突变。 */
    ctx->return_left_m = ctx->target_valid ? ctx->last_left_m : posture->chassis_posture_L.leg_length;
    ctx->return_right_m = ctx->target_valid ? ctx->last_right_m : posture->chassis_posture_R.leg_length;
    if (!isfinite(ctx->return_left_m) || ctx->return_left_m <= 0.0f)
        ctx->return_left_m = ctx->normal_length_m;
    if (!isfinite(ctx->return_right_m) || ctx->return_right_m <= 0.0f)
        ctx->return_right_m = ctx->normal_length_m;
    climb_enter_state(ctx, CLIMB_RETURN_NORMAL, now);
    climb_set_leg_targets(ctx, ref, ctx->return_left_m, ctx->return_right_m);
}

/*
 * 在两个腿长之间使用三次平滑曲线插值。
 * 起点和终点的一阶导数均为0，避免目标腿长突然改变。
 */
static fp32 climb_smooth_length(fp32 start_length, fp32 target_length, uint32_t now, uint32_t start_tick,
                                uint32_t duration_ms)
{
    const float progress = fp32_constrain((float)(now - start_tick) / (float)duration_ms, 0.0f, 1.0f);
    const float smooth = progress * progress * (3.0f - 2.0f * progress);
    return start_length + (target_length - start_length) * smooth;
}

/* 本拍先后可能发生取消、异常接管和恢复。普通目标在覆盖前留存。 */
typedef struct
{
    uint32_t now_ms;
    float normal_left_m, normal_right_m;
    float approach_m_s, length_m;
    bool ready, posture_ready, standing_stable;
} climb_frame_t;

static climb_frame_t sample_climb_frame(const climb_context_t *ctx, const chassis_behavior_input_t *input,
                                        const chassis_reference_t *ref)
{
    const chassis_posture_info_t *p = input->posture;
    const float left_m = p->chassis_posture_L.leg_length;
    const float right_m = p->chassis_posture_R.leg_length;
    const bool upright =
        fabsf(p->pitch_angle) < CLIMB_READY_PITCH_RAD && fabsf(p->roll_angle) < CLIMB_READY_ROLL_RAD;
    return (climb_frame_t){
        .now_ms = input->now_ms,
        .normal_left_m = ref->left_m,
        .normal_right_m = ref->right_m,
        .approach_m_s = fp32_constrain(ref->speed_m_s, -CLIMB_APPROACH_SPEED_MAX, CLIMB_APPROACH_SPEED_MAX),
        .length_m = 0.5f * (left_m + right_m),
        .ready = input->mode->chassis_mode == ENABLE_CHASSIS &&
                 input->mode->chassis_balancing_mode == BALANCING_READY &&
                 input->mode->sport_mode == NORMAL_MOVING_MODE,
        .posture_ready = upright,
        .standing_stable = fabsf(left_m - ctx->normal_length_m) < CLIMB_LENGTH_ERROR_M &&
                           fabsf(right_m - ctx->normal_length_m) < CLIMB_LENGTH_ERROR_M &&
                           input->both_ground && upright && fabsf(p->pitch_gyro) < CLIMB_PITCH_GYRO_STABLE,
    };
}

/* 准备、抬高和接近阶段共用限速与高度反馈。 */
static void update_approach(climb_context_t *ctx, const climb_frame_t *frame,
                            const chassis_posture_info_t *posture, chassis_reference_t *ref)
{
    const uint32_t now = frame->now_ms;
    const uint32_t elapsed_ms = now - ctx->state_start_ms;
    chassis_set_speed(ref, frame->approach_m_s, REF_CLIMB);
    if (ctx->state == CLIMB_READY)
    {
        climb_set_leg_targets(ctx, ref, frame->normal_left_m, frame->normal_right_m);
        if (climb_condition_hold(ctx, frame->ready, now, CLIMB_READY_STABLE_MS))
        {
            ctx->motion_start_m = frame->length_m;
            climb_enter_state(ctx, CLIMB_EXTEND, now);
        }
        else if (elapsed_ms >= CLIMB_READY_TIMEOUT_MS)
            climb_enter_return(ctx, posture, ref, now);
    }
    else if (ctx->state == CLIMB_EXTEND)
    {
        const float threshold_m = CLIMB_HIGH_LENGTH_M - CLIMB_EXTEND_LENGTH_ERROR_M;
        const bool extended = posture->chassis_posture_L.leg_length >= threshold_m &&
                              posture->chassis_posture_R.leg_length >= threshold_m;
        climb_set_leg_length(ctx, ref,
                             climb_smooth_length(ctx->motion_start_m, CLIMB_HIGH_LENGTH_M, now,
                                                 ctx->state_start_ms, CLIMB_EXTEND_TIME_MS));
        if (climb_condition_hold(ctx, elapsed_ms >= CLIMB_EXTEND_TIME_MS && extended, now,
                                 CLIMB_EXTEND_STABLE_MS))
            climb_enter_state(ctx, CLIMB_APPROACH, now);
        else if (elapsed_ms >= CLIMB_EXTEND_TIMEOUT_MS)
            climb_enter_return(ctx, posture, ref, now);
    }
    else
    {
        const bool hit_riser = frame->approach_m_s > 0.0f && posture->pitch_angle > CLIMB_HIT_PITCH_RAD;
        climb_set_leg_length(ctx, ref, CLIMB_HIGH_LENGTH_M);
        if (climb_condition_hold(ctx, hit_riser, now, CLIMB_HIT_CONFIRM_MS))
        {
            ctx->riser_detected = true;
            ctx->motion_start_m = frame->length_m;
            chassis_set_speed(ref, 0.0f, REF_CLIMB);
            climb_enter_state(ctx, CLIMB_PULL_UP, now);
            climb_set_leg_length(ctx, ref, ctx->motion_start_m);
        }
    }
}

/* 收腿和再伸腿共享插值；收腿到位计时与轨迹并行，伸腿到位在轨迹结束后确认。 */
static void update_ascent(climb_context_t *ctx, const climb_frame_t *frame,
                          const chassis_posture_info_t *posture, chassis_reference_t *ref)
{
    const uint32_t now = frame->now_ms;
    const uint32_t elapsed_ms = now - ctx->state_start_ms;
    const bool pulling = ctx->state == CLIMB_PULL_UP;
    const uint32_t duration_ms = pulling ? CLIMB_PULL_TIME_MS : CLIMB_STAND_TIME_MS;
    const uint32_t timeout_ms = pulling ? CLIMB_PULL_TIMEOUT_MS : CLIMB_STAND_TIMEOUT_MS;
    const float target_m = pulling ? CLIMB_PULL_LENGTH_M : ctx->normal_length_m;
    const float length_m =
        climb_smooth_length(ctx->motion_start_m, target_m, now, ctx->state_start_ms, duration_ms);
    chassis_set_speed(ref, pulling ? 0.0f : frame->approach_m_s, REF_CLIMB);
    climb_set_leg_length(ctx, ref, length_m);

    const bool retracted = fabsf(posture->chassis_posture_L.leg_length - target_m) < CLIMB_LENGTH_ERROR_M &&
                           fabsf(posture->chassis_posture_R.leg_length - target_m) < CLIMB_LENGTH_ERROR_M;
    const bool in_position = pulling ? retracted : elapsed_ms >= duration_ms && frame->standing_stable;
    const uint32_t stable_ms = pulling ? CLIMB_PULL_STABLE_MS : CLIMB_STAND_STABLE_MS;
    const bool confirmed = climb_condition_hold(ctx, in_position, now, stable_ms);
    if (elapsed_ms >= duration_ms && confirmed)
    {
        if (pulling)
            ctx->motion_start_m = length_m;
        climb_enter_state(ctx, pulling ? CLIMB_STAND_UP : CLIMB_FINISHED, now);
    }
    else if (elapsed_ms >= timeout_ms)
        climb_enter_return(ctx, posture, ref, now);
}

/* 正常结束与异常保持分别确认姿态，随后平滑交回普通目标。 */
static void update_exit(climb_context_t *ctx, const climb_frame_t *frame,
                        const chassis_behavior_input_t *input, chassis_reference_t *ref)
{
    const uint32_t now = frame->now_ms;
    const bool aborting = ctx->state == CLIMB_ABORT;
    if (ctx->state != CLIMB_RETURN_NORMAL)
    {
        const bool can_reset = frame->posture_ready && isfinite(frame->length_m) && frame->ready &&
                               input->command->recovery_flag == 0u;
        chassis_set_speed(ref, aborting ? 0.0f : frame->approach_m_s, REF_CLIMB);
        climb_set_leg_length(ctx, ref, aborting ? ctx->abort_hold_m : ctx->normal_length_m);
        if (climb_condition_hold(ctx, aborting ? can_reset : frame->standing_stable, now,
                                 aborting ? CLIMB_ABORT_RESET_MS : CLIMB_FINISHED_STABLE_MS))
        {
            ref->lock_state = 0u;
            ref->lock_state_owner = REF_CLIMB;
            climb_enter_return(ctx, input->posture, ref, now);
        }
        return;
    }

    float normal_left = frame->normal_left_m;
    float normal_right = frame->normal_right_m;
    if (!isfinite(normal_left) || normal_left <= 0.0f)
        normal_left = ctx->normal_length_m;
    if (!isfinite(normal_right) || normal_right <= 0.0f)
        normal_right = ctx->normal_length_m;
    chassis_set_speed(ref, frame->approach_m_s, REF_CLIMB);
    climb_set_leg_targets(
        ctx, ref,
        climb_smooth_length(ctx->return_left_m, normal_left, now, ctx->state_start_ms, CLIMB_RETURN_TIME_MS),
        climb_smooth_length(ctx->return_right_m, normal_right, now, ctx->state_start_ms,
                            CLIMB_RETURN_TIME_MS));
    if (now - ctx->state_start_ms >= CLIMB_RETURN_TIME_MS)
        climb_reset(ctx);
}

climb_state_e chassis_climb_get_state(void)
{
    return climbContext.state;
}

uint8_t chassis_climb_allows_position_hold(void)
{
    return climbContext.state == CLIMB_IDLE || climbContext.state == CLIMB_READY ||
           climbContext.state == CLIMB_EXTEND || climbContext.state == CLIMB_RETURN_NORMAL;
}

uint8_t chassis_climb_is_length_only(void)
{
    return climbContext.state == CLIMB_PULL_UP || climbContext.state == CLIMB_WHEEL_CONFIRM;
}

void chassis_climb_update(const chassis_behavior_input_t *input, chassis_reference_t *ref)
{
    climb_context_t *ctx = &climbContext;
    const uint32_t now = input->now_ms;
    const bool command = input->command->climb_flag == 1u;
    const bool pressed = command && !ctx->last_command;
    ctx->last_command = command;
    if (ctx->state == CLIMB_IDLE && !pressed)
        return;

    const chassis_posture_info_t *p = input->posture;
    const climb_frame_t frame = sample_climb_frame(ctx, input, ref);
    if (pressed && ctx->state != CLIMB_IDLE && ctx->state != CLIMB_ABORT && ctx->state != CLIMB_RETURN_NORMAL)
        climb_enter_return(ctx, p, ref, now);

    if (ctx->state != CLIMB_IDLE && ctx->state != CLIMB_FINISHED && ctx->state != CLIMB_ABORT)
    {
        const bool invalid =
            !isfinite(p->pitch_angle) || !isfinite(p->roll_angle) || !isfinite(frame.length_m);
        const bool tilted =
            fabsf(p->pitch_angle) > CLIMB_ABORT_PITCH_RAD || fabsf(p->roll_angle) > CLIMB_ABORT_ROLL_RAD;
        const bool conflict = input->mode->chassis_mode != ENABLE_CHASSIS ||
                              input->mode->sport_mode == JUMPING_MODE || input->command->recovery_flag == 1u;
        if (invalid || tilted || conflict)
            climb_enter_abort(ctx, p, now);
    }

    switch (ctx->state)
    {
    case CLIMB_IDLE:
        ctx->normal_length_m = isfinite(ref->height_m)
                                   ? fp32_constrain(ref->height_m, CHASSIS_MIN_HEIGHT_M, CLIMB_HIGH_LENGTH_M)
                                   : CLIMB_DEFAULT_LENGTH_M;
        climb_set_leg_targets(ctx, ref, frame.normal_left_m, frame.normal_right_m);
        chassis_set_speed(ref, frame.approach_m_s, REF_CLIMB);
        ctx->riser_detected = false;
        climb_enter_state(ctx, CLIMB_READY, now);
        break;
    case CLIMB_READY:
    case CLIMB_EXTEND:
    case CLIMB_APPROACH:
        update_approach(ctx, &frame, p, ref);
        break;
    case CLIMB_PULL_UP:
    case CLIMB_STAND_UP:
        update_ascent(ctx, &frame, p, ref);
        break;
    case CLIMB_WHEEL_CONFIRM:
        /* 保留旧波形状态编号。 */
        chassis_set_speed(ref, frame.approach_m_s, REF_CLIMB);
        climb_set_leg_length(ctx, ref, CLIMB_PULL_LENGTH_M);
        ctx->motion_start_m = CLIMB_PULL_LENGTH_M;
        climb_enter_state(ctx, CLIMB_STAND_UP, now);
        break;
    case CLIMB_FINISHED:
    case CLIMB_ABORT:
    case CLIMB_RETURN_NORMAL:
        update_exit(ctx, &frame, input, ref);
        break;
    default:
        climb_enter_abort(ctx, p, now);
        break;
    }

    if (!chassis_climb_allows_position_hold())
    {
        ref->lock = ref->lock_state = 0u;
        ref->distance_m = p->distance_m;
        ref->position_owner = ref->lock_owner = ref->lock_state_owner = REF_CLIMB;
    }
}
