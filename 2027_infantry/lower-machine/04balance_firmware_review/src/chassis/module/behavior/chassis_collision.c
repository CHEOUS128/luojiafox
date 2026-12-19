#include "chassis_collision.h"
#include "chassis_collision_config.h"
#include "chassis_config.h"
#include "user_lib.h"
#include <math.h>

static void hold(chassis_collision_t *s)
{
    s->state = COLLISION_HOLD;
    s->stage_time_s = s->neutral_time_s = 0.0f;
    s->speed_ref_m_s = 0.0f;
}

/* 持续顶推取滤波力，短时冲击取未滤波加速度的积分。 */
static void observe_disturbance(chassis_collision_t *s, const chassis_behavior_input_t *input,
                                float requested)
{
    const chassis_posture_info_t *p = input->posture;
    const chassis_odometry_t *odom = input->odometry;
    const float dt_s = input->dt_s;
    const float speed = odom->speed_m_s;
    const float accel = odom->forward_accel_m_s2 - odom->accel_bias_m_s2;
    s->observer_valid = odom->sample_valid && odom->fusion_valid && isfinite(dt_s) && dt_s > 0.0f &&
                        dt_s <= 0.05f && isfinite(accel) && isfinite(p->yaw_angle_total) && isfinite(speed) &&
                        isfinite(odom->distance_m) && fabsf(p->pitch_angle) < 0.30f &&
                        fabsf(p->roll_angle) < 0.20f && fabsf(p->yaw_gyro) < 0.40f &&
                        fabsf(p->pitch_gyro) < 0.60f && fabsf(p->chassis_posture_L.leg_gyro) < 0.5f &&
                        fabsf(p->chassis_posture_R.leg_gyro) < 0.5f &&
                        fabsf(p->chassis_posture_L.leg_dlength_jacobian) < 0.04f &&
                        fabsf(p->chassis_posture_R.leg_dlength_jacobian) < 0.04f;
    if (!s->observer_valid)
    {
        s->ready_time_s = s->push_time_s = s->hit_time_s = 0.0f;
        s->force_filtered_n = s->external_force_n = 0.0f;
        s->impact_delta_v_m_s = 0.0f;
        if (s->state != COLLISION_IDLE)
            hold(s);
    }
    else
    {
        /* 按前进方向统一左右轮反馈电流的符号。 */
        const float drive_force = ((float)odom->right_current - (float)odom->left_current) /
                                  (CHASSIS_WHEEL_CURRENT_PER_NM * CHASSIS_WHEEL_RADIUS_M);
        s->external_force_n = CHASSIS_TOTAL_MASS_KG * accel - drive_force;
        s->force_filtered_n +=
            dt_s / (COLLISION_FORCE_FILTER_S + dt_s) * (s->external_force_n - s->force_filtered_n);
        s->ready_time_s = fminf(s->ready_time_s + dt_s, COLLISION_READY_S);
        const uint8_t pushing = fabsf(requested) > COLLISION_PUSH_SPEED_M_S &&
                                fabsf(speed) < COLLISION_STOP_SPEED_M_S &&
                                s->force_filtered_n * requested < -COLLISION_PUSH_FORCE_N * fabsf(requested);
        /* 冲击连续同号且持续足够长时才累计为有效事件。 */
        const uint8_t hit = fabsf(s->external_force_n) > COLLISION_HIT_FORCE_N &&
                            fabsf(accel) > COLLISION_HIT_ACCEL_M_S2 && s->external_force_n * accel > 0.0f;
        s->push_time_s = pushing ? s->push_time_s + dt_s : 0.0f;
        if (!hit || s->external_force_n * s->impact_delta_v_m_s < 0.0f)
            s->hit_time_s = s->impact_delta_v_m_s = 0.0f;
        if (hit)
        {
            s->hit_time_s += dt_s;
            s->impact_delta_v_m_s += s->external_force_n / CHASSIS_TOTAL_MASS_KG * dt_s;
        }
        const uint8_t impact_confirmed = s->hit_time_s >= COLLISION_HIT_MIN_TIME_S &&
                                         fabsf(s->impact_delta_v_m_s) >= COLLISION_HIT_DELTA_V_M_S;
        if (s->state == COLLISION_IDLE && s->ready_time_s >= COLLISION_READY_S &&
            (s->push_time_s >= COLLISION_PUSH_TIME_S || impact_confirmed))
        {
            s->state = impact_confirmed ? COLLISION_RETREAT : COLLISION_BRAKE;
            const float disturbance = impact_confirmed ? s->impact_delta_v_m_s : s->force_filtered_n;
            s->retreat_direction = disturbance < 0.0f ? -1.0f : 1.0f;
            s->start_distance_m = odom->distance_m;
            s->heading_rad = p->yaw_angle_total;
            s->stage_time_s = s->neutral_time_s = s->speed_ref_m_s = 0.0f;
            /* 冲击直接退离，持续顶推先制动。 */
            if (impact_confirmed && speed * s->retreat_direction > 0.0f)
                s->speed_ref_m_s = s->retreat_direction * fminf(fabsf(speed), COLLISION_RETREAT_SPEED_M_S);
            ++s->events;
        }
    }
}

/* 制动、退离、等待松杆可在同一拍连续交接，不能改成互斥分支。 */
static void advance_retreat(chassis_collision_t *s, const chassis_odometry_t *odom, float requested,
                            float dt_s)
{
    const float speed = odom->speed_m_s;
    s->stage_time_s += dt_s;
    if (s->state == COLLISION_BRAKE)
    {
        if (s->stage_time_s >= COLLISION_BRAKE_MIN_S && fabsf(speed) < COLLISION_STOP_SPEED_M_S)
        {
            s->state = COLLISION_RETREAT;
            s->stage_time_s = 0.0f;
            s->start_distance_m = odom->distance_m;
        }
        else if (s->stage_time_s >= COLLISION_BRAKE_TIMEOUT_S)
            hold(s);
    }
    if (s->state == COLLISION_RETREAT)
    {
        const float distance = s->retreat_direction * (odom->distance_m - s->start_distance_m);
        const uint8_t blocked_again = s->stage_time_s > COLLISION_BLOCKED_DELAY_S &&
                                      s->force_filtered_n * s->retreat_direction < -COLLISION_PUSH_FORCE_N;
        if (distance >= COLLISION_RETREAT_DISTANCE_M || s->stage_time_s >= COLLISION_RETREAT_TIMEOUT_S ||
            distance < -0.05f || blocked_again)
            hold(s);
        else
        {
            const float target = s->retreat_direction * COLLISION_RETREAT_SPEED_M_S;
            s->speed_ref_m_s +=
                fp32_constrain(target - s->speed_ref_m_s, -COLLISION_RETREAT_ACCEL_M_S2 * dt_s,
                               COLLISION_RETREAT_ACCEL_M_S2 * dt_s);
        }
    }
    if (s->state == COLLISION_HOLD)
    {
        /* 松杆确认后才能重新触发。 */
        s->neutral_time_s = fabsf(requested) < COLLISION_NEUTRAL_SPEED_M_S ? s->neutral_time_s + dt_s : 0.0f;
        if (s->neutral_time_s >= COLLISION_RELEASE_S)
        {
            const uint32_t events = s->events;
            *s = (chassis_collision_t){.events = events};
        }
    }
}

void chassis_collision_update(chassis_collision_t *s, const chassis_behavior_input_t *input,
                              chassis_reference_t *ref)
{
    /* 跳跃、攀爬与起立期间放弃退离，保留累计次数。 */
    if (!input->balancing || fabsf(input->command->wz_set) >= 0.1f)
    {
        const uint32_t events = s->events;
        *s = (chassis_collision_t){.events = events};
        return;
    }
    const float requested = ref->speed_m_s;
    observe_disturbance(s, input, requested);
    if (s->state == COLLISION_IDLE)
        return;
    if (s->observer_valid)
        advance_retreat(s, input->odometry, requested, input->dt_s);

    chassis_set_speed(ref, s->speed_ref_m_s, REF_COLLISION);
    /* 检测当拍即释放旧的停车点。 */
    chassis_set_position(ref, input->odometry->distance_m, 0u, REF_COLLISION);
}
