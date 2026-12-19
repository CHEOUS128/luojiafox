#include "chassis_mode.h"
#include "chassis_climb.h"
#include "chassis_recovery.h"
#include "chassis_jump_config.h"

void chassis_mode_init(chassis_mode_state_t *mode)
{
    *mode = (chassis_mode_state_t){
        .chassis_mode = DISABLE_CHASSIS,
        .last_chassis_mode = DISABLE_CHASSIS,
        .chassis_balancing_mode = NO_FORCE,
        .last_chassis_balancing_mode = NO_FORCE,
        .sport_mode = NORMAL_MOVING_MODE,
        .last_sport_mode = NORMAL_MOVING_MODE,
    };
}

/* 跳跃进入、退出和阶段推进互斥，每周期最多推进一次。 */
static void update_jump_stage(chassis_mode_state_t *mode, flag_info_t *flags,
                              const chassis_posture_info_t *posture, uint32_t now)
{
    if (mode->sport_mode != JUMPING_MODE)
    {
        mode->jumping_mode = NOT_DEFINE;
        mode->jumping_stage = FINISHED;
        return;
    }
    if (mode->last_sport_mode != JUMPING_MODE)
    {
        mode->jumping_mode = STANDING_JUMP;
        mode->jumping_stage = READY_TO_JUMP;
        flags->jump_prepare_complete = 0;
        return;
    }
    if (mode->jumping_mode != STANDING_JUMP)
    {
        mode->jumping_stage = FINISHED;
        return;
    }

    const float left = posture->chassis_posture_L.leg_length;
    const float right = posture->chassis_posture_R.leg_length;
    const uint32_t extend_ms = now - flags->jump_extend_timer;
    const uint32_t contact_ms = now - flags->jump_contact_timer;
    switch (mode->jumping_stage)
    {
    case READY_TO_JUMP:
        mode->jumping_stage = PREPARING_STAND_JUMPING;
        flags->jump_prepare_timer = now;
        break;
    case PREPARING_STAND_JUMPING:
        flags->jump_prepare_complete = 1;
        mode->jumping_stage = EXTENDING_LEGS;
        flags->jump_extend_timer = now;
        break;
    case EXTENDING_LEGS:
        if (left >= JUMP_EXTEND_M && right >= JUMP_EXTEND_M && extend_ms > JUMP_EXTEND_MIN_MS)
        {
            mode->jumping_stage = RETRACTING_AFTER_EXTENSION;
            flags->jump_contact_timer = now;
        }
        else if (extend_ms > JUMP_EXTEND_TIMEOUT_MS)
        {
            mode->jumping_stage = FINISHED;
            mode->sport_mode = NORMAL_MOVING_MODE;
        }
        break;
    case RETRACTING_AFTER_EXTENSION:
        if ((left <= JUMP_RETRACT_READY_M && right <= JUMP_RETRACT_READY_M) ||
            contact_ms > JUMP_RETRACT_TIMEOUT_MS)
            mode->jumping_stage = PREPARING_LANDING;
        break;
    case PREPARING_LANDING:
        if ((flags->suspend_flag_R == ON_GROUND && flags->suspend_flag_L == ON_GROUND &&
             contact_ms > JUMP_LAND_MIN_MS) ||
            contact_ms > JUMP_LAND_TIMEOUT_MS)
            mode->jumping_stage = FINISHED;
        break;
    case FINISHED:
        mode->jumping_stage = READY_TO_JUMP;
        mode->sport_mode = NORMAL_MOVING_MODE;
        flags->jump_prepare_complete = 0;
        break;
    case RETRACTING_LEGS:
        break;
    }
}

void chassis_mode_update(chassis_mode_state_t *mode, flag_info_t *flags, const chassis_command_t *command,
                         const chassis_posture_info_t *posture, uint32_t now)
{
    mode->last_chassis_mode = mode->chassis_mode;
    mode->last_chassis_balancing_mode = mode->chassis_balancing_mode;
    mode->last_sport_mode = mode->sport_mode;
    mode->last_jumping_mode = mode->jumping_mode;
    mode->last_jumping_stage = mode->jumping_stage;
    mode->last_chassis_high_mode = mode->chassis_high_mode;
    flags->last_overpower_warning_flag = flags->overpower_warning_flag;

    const uint8_t enabled =
        command->chassis_mode != CHASSIS_MODE_OFF && command->chassis_mode != CHASSIS_MODE_DEBUG;
    mode->chassis_mode = enabled ? ENABLE_CHASSIS : DISABLE_CHASSIS;
    if (mode->chassis_balancing_mode != BALANCING_READY)
        mode->sport_mode = NONE;
    else if ((mode->sport_mode == JUMPING_MODE && mode->jumping_stage != FINISHED) || command->jump_flag)
        mode->sport_mode = JUMPING_MODE;
    else
        mode->sport_mode = NORMAL_MOVING_MODE;

    if (!enabled)
        mode->chassis_balancing_mode = NO_FORCE;
    else if (mode->last_chassis_mode == DISABLE_CHASSIS)
        mode->chassis_balancing_mode = FOOT_LAUNCHING;
    update_jump_stage(mode, flags, posture, now);
    mode->chassis_high_mode = NORMAL_MODE;
}

void chassis_mode_set_targets(const chassis_mode_state_t *mode, float prepare_rad, chassis_reference_t *ref)
{
    float angle = mode->jumping_stage == PREPARING_STAND_JUMPING ? prepare_rad : 0.0f;
    chassis_set_angles(ref, angle, angle, mode->sport_mode == JUMPING_MODE ? REF_JUMP : REF_MOTION);

    if (mode->sport_mode == JUMPING_MODE)
    {
        float length = ref->height_m;
        switch (mode->jumping_stage)
        {
        case PREPARING_STAND_JUMPING:
            length = JUMP_PREPARE_M;
            break;
        case EXTENDING_LEGS:
            length = JUMP_EXTEND_M;
            break;
        case RETRACTING_AFTER_EXTENSION:
            length = JUMP_RETRACT_M;
            break;
        case PREPARING_LANDING:
            length = JUMP_LAND_M;
            break;
        default:
            break;
        }
        chassis_set_lengths(ref, length, length, REF_JUMP);
    }
}

uint8_t chassis_is_enabled_on_ground(const chassis_mode_state_t *mode, const flag_info_t *flags)
{
    return mode->chassis_mode == ENABLE_CHASSIS && flags->suspend_flag_L == ON_GROUND &&
           flags->suspend_flag_R == ON_GROUND;
}

uint8_t chassis_is_balancing_on_ground(const chassis_mode_state_t *mode, const flag_info_t *flags,
                                       const chassis_command_t *command)
{
    return chassis_is_enabled_on_ground(mode, flags) && mode->chassis_balancing_mode == BALANCING_READY &&
           mode->sport_mode == NORMAL_MOVING_MODE && chassis_climb_get_state() == CLIMB_IDLE &&
           !chassis_recovery_is_active() && !command->climb_flag && !command->recovery_flag;
}
