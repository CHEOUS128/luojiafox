#include "chassis_contact.h"
#include "chassis_config.h"

#include "user_lib.h"
#include <math.h>

#define LOWER_SUPPORT_FORCE 0.0f

/* 轮端质量以 kg 计，重力加速度以 m/s² 计。 */
static const fp32 gravity_m_s2 = 9.81f;
static const fp32 wheel_mass_kg = CHASSIS_WHEEL_MASS_KG;

static void calculate_wheel_vertical_acceleration(chassis_posture_info_t *posture)
{
    posture->chassis_accel = posture->z_accel - gravity_m_s2 * cos(posture->pitch_angle);

    posture->foot_accel_L = posture->chassis_accel - posture->chassis_posture_L.leg_ddlength *
                                                         cos(posture->chassis_posture_L.leg_angle);

    posture->foot_accel_R = posture->chassis_accel - posture->chassis_posture_R.leg_ddlength *
                                                         cos(posture->chassis_posture_R.leg_angle);
}

/* 每侧支撑力由关节力投影、轮端重力和惯性力合成。 */
static void update_support_forces(chassis_posture_info_t *posture, torque_info_t *torque)
{
    torque->projected_force_left_n =
        torque->joint_vertical_torque_L * cos(posture->chassis_posture_L.leg_angle) -
        torque->joint_horizontal_torque_L * sin(posture->chassis_posture_L.leg_angle) /
            posture->chassis_posture_L.leg_length;
    torque->projected_force_right_n =
        torque->joint_vertical_torque_R * cos(posture->chassis_posture_R.leg_angle) -
        torque->joint_horizontal_torque_R * sin(posture->chassis_posture_R.leg_angle) /
            posture->chassis_posture_R.leg_length;
    const fp32 projected_left = fp32_constrain(torque->projected_force_left_n, -100.0f, 100.0f);
    const fp32 projected_right = fp32_constrain(torque->projected_force_right_n, -100.0f, 100.0f);
    calculate_wheel_vertical_acceleration(posture);
    torque->supportive_force_L =
        projected_left + wheel_mass_kg * gravity_m_s2 + wheel_mass_kg * posture->foot_accel_L;
    torque->supportive_force_R =
        projected_right + wheel_mass_kg * gravity_m_s2 + wheel_mass_kg * posture->foot_accel_R;
    torque->supportive_force_L = 0.7f * torque->supportive_force_L + 0.3f * torque->last_supportive_force_L;
    torque->supportive_force_R = 0.7f * torque->supportive_force_R + 0.3f * torque->last_supportive_force_R;
    torque->last_supportive_force_L = torque->supportive_force_L;
    torque->last_supportive_force_R = torque->supportive_force_R;
}

/* 两侧共用相同的迟滞区间，计时器独立。阈值之间保持上一次接地状态。 */
static void update_contact_state(float force, uint32_t now, uint32_t *off_tick, uint32_t *on_tick,
                                 suspend_flag_e *state)
{
    if (force <= LOWER_SUPPORT_FORCE)
    {
        if (*off_tick == 0)
            *off_tick = now;
        if (now - *off_tick >= 20u)
            *state = OFF_GROUND;
    }
    else
        *off_tick = 0;

    if (force > LOWER_SUPPORT_FORCE + 5.0f)
    {
        if (*on_tick == 0)
            *on_tick = now;
        if (now - *on_tick >= 30u)
            *state = ON_GROUND;
    }
    else
        *on_tick = 0;
}

void chassis_contact_update(chassis_contact_t *timers, chassis_posture_info_t *posture, torque_info_t *torque,
                            flag_info_t *flags, jumping_stage_e stage, uint32_t now)
{
    flags->last_suspend_flag_L = flags->suspend_flag_L;
    flags->last_suspend_flag_R = flags->suspend_flag_R;
    update_support_forces(posture, torque);

    if (stage == EXTENDING_LEGS)
    {
        flags->suspend_flag_L = flags->suspend_flag_R = ON_GROUND;
        timers->left_off_ms = timers->left_on_ms = timers->right_off_ms = timers->right_on_ms = 0;
    }
    else
    {
        update_contact_state(torque->supportive_force_L, now, &timers->left_off_ms, &timers->left_on_ms,
                             &flags->suspend_flag_L);
        update_contact_state(torque->supportive_force_R, now, &timers->right_off_ms, &timers->right_on_ms,
                             &flags->suspend_flag_R);
    }
}
