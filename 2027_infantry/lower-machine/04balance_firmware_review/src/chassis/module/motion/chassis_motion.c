#include "chassis_motion.h"
#include "chassis_config.h"
#include "user_lib.h"
#include <math.h>

void chassis_motion_reset(const chassis_motion_state_t *state)
{
    *state->follow = (chassis_follow_t){0};
    *state->position = (chassis_position_t){0};
    *state->collision = (chassis_collision_t){0};
}

static float translation_speed(const chassis_behavior_input_t *in, const chassis_motion_params_t *params)
{
    const chassis_command_t *cmd = in->command;
    if (in->mode->sport_mode == NONE || !in->both_ground || !(fabsf(cmd->wz_set) < CHASSIS_RC_WZ_DEADLINE))
        return 0.0f;

    const float magnitude =
        fminf(sqrtf(cmd->vx_set * cmd->vx_set + cmd->vy_set * cmd->vy_set), CHASSIS_VECTOR_LIMIT_M_S);
    const float signed_speed = cmd->vx_set >= 0.0f ? magnitude : -magnitude;
    const float speed =
        fp32_constrain(signed_speed * params->move_scale, -CHASSIS_SPEED_LIMIT_M_S, CHASSIS_SPEED_LIMIT_M_S);
    return chassis_position_speed_request(speed) * params->translation_scale;
}

static void update_position(const chassis_motion_state_t *state, const chassis_behavior_input_t *in,
                            chassis_reference_t *ref)
{
    const chassis_position_input_t input = {
        .allowed = in->allow_hold && state->collision->state == COLLISION_IDLE &&
                   in->odometry->sample_valid && fabsf(in->command->wz_set) < CHASSIS_RC_WZ_DEADLINE,
        .dt_s = in->dt_s,
        .command_speed_m_s = ref->speed_m_s,
        .measured_speed_m_s = in->odometry->speed_m_s,
        .distance_m = in->odometry->distance_m,
    };
    chassis_position_step(state->position, &input);
    chassis_set_position(ref, state->position->reference_m, state->position->locked, REF_MOTION);
}

static void update_heading(const chassis_motion_state_t *state, const chassis_behavior_input_t *in,
                           const chassis_motion_params_t *params, chassis_reference_t *ref)
{
    const chassis_command_t *cmd = in->command;
    const uint8_t collision = state->collision->state != COLLISION_IDLE;
    float angle = atan2f(cmd->vy_set, cmd->vx_set) * 180.0f / PI;
    if (angle > 90.0f)
        angle -= 180.0f;
    else if (angle < -90.0f)
        angle += 180.0f;

    const chassis_follow_input_t input = {
        .dt_s = in->dt_s,
        .allowed =
            in->both_ground && in->mode->chassis_mode == ENABLE_CHASSIS && in->mode->sport_mode != NONE,
        .auto_inhibited = cmd->auto_flag != 0u || collision || !in->odometry->yaw_fresh,
        .relative_deg = in->relative_deg,
        .zero_deg = params->forward_deg,
        .move_deg = ref->speed_m_s != 0.0f ? angle : 0.0f,
        .yaw_rad = in->posture->yaw_angle_total,
        .manual_rate_rad_s = cmd->wz_set,
        .kp_rad_s_per_deg = params->follow_kp,
        .rate_limit_rad_s = params->rate_limit_rad_s,
        .accel_rad_s2 = params->accel_rad_s2,
        .filter_s = params->filter_s,
    };
    chassis_follow_step(state->follow, &input);
    ref->yaw_rad = collision ? state->collision->heading_rad : state->follow->angle_ref_rad;
    ref->yaw_rate_rad_s = state->follow->rate_ref_rad_s * params->yaw_scale;
    ref->yaw_owner = collision ? REF_COLLISION : REF_MOTION;
    ref->yaw_rate_owner = ref->yaw_lock_owner = REF_MOTION;
    ref->yaw_lock = !state->follow->heading_locked;
}

static void update_leg_targets(const chassis_behavior_input_t *in, chassis_reference_t *ref)
{
    const float height = fp32_constrain(in->command->high_set, CHASSIS_MIN_HEIGHT_M, CHASSIS_MAX_HEIGHT_M);
    float offset = 0.0f;
    if (in->any_ground)
    {
        const float roll = in->posture->roll_angle;
        offset = CHASSIS_ROLL_LEVER_M * arm_sin_f32(roll) / arm_cos_f32(roll);
    }
    /* 两侧使用相同的剩余行程，避免单侧限幅改变平均高度。 */
    const float travel = fminf(height - CHASSIS_MIN_HEIGHT_M, CHASSIS_MAX_HEIGHT_M - height);
    offset = fp32_constrain(offset, -travel, travel);
    ref->roll_rad = 0.0f;
    ref->height_m = height;
    ref->roll_owner = ref->height_owner = REF_MOTION;
    chassis_set_lengths(ref, height - offset, height + offset, REF_MOTION);
}

void chassis_motion_update(const chassis_motion_state_t *state, const chassis_behavior_input_t *in,
                           const chassis_motion_params_t *params, chassis_reference_t *ref)
{
    chassis_set_speed(ref, translation_speed(in, params), REF_MOTION);
    /* 退离可以覆盖速度，停车和航向都需要读取覆盖后的目标。 */
    chassis_collision_update(state->collision, in, ref);
    update_position(state, in, ref);
    update_heading(state, in, params, ref);
    update_leg_targets(in, ref);
}
