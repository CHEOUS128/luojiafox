#include "chassis_types.h"
#include "can_service.h"
#include "chassis_observer.h"
#include "chassis_contact.h"
#include "chassis_mode.h"
#include "kalman_service.h"
#include "ins_axes.h"
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include <math.h>

chassis_odometry_t chassis_odometry;
static chassis_contact_t contact_timers;

chassis_joint_status_t chassis_joint_status;
static void read_motor_feedback(chassis_move_t *chassis)
{
    dm_motor_measure_t sample[4];
    uint32_t received_ms[4];
    joint_motor_t *joints[4] = {&chassis->joint_motor_1, &chassis->joint_motor_2, &chassis->joint_motor_3,
                                &chassis->joint_motor_4};
    CAN_joint_snapshot(sample, chassis_joint_status.sequence, received_ms);
    const uint32_t now = HAL_GetTick();
    chassis_joint_status.fresh_mask = 0u;
    for (unsigned i = 0; i < 4; ++i)
    {
        chassis_joint_status.state[i] = sample[i].state;
        joints[i]->position = sample[i].pos;
        joints[i]->velocity = sample[i].vel;
        joints[i]->torque_get = sample[i].torque;
        chassis_joint_status.age_ms[i] = now - received_ms[i];
        if (chassis_joint_status.sequence[i] && chassis_joint_status.age_ms[i] <= CHASSIS_JOINT_FRESH_MS &&
            isfinite(sample[i].pos) && isfinite(sample[i].vel) && isfinite(sample[i].torque))
            chassis_joint_status.fresh_mask |= 1u << i;
    }
    chassis->foot_motor_L.speed = -chassis->foot_motor_L.motor_measure->speed_rpm * 2 * PI / 60 /
                                  CHASSIS_WHEEL_REDUCTION * CHASSIS_WHEEL_RADIUS_M; // rpm -> m/s
    chassis->foot_motor_R.speed = chassis->foot_motor_R.motor_measure->speed_rpm * 2 * PI / 60 /
                                  CHASSIS_WHEEL_REDUCTION * CHASSIS_WHEEL_RADIUS_M;
    chassis->chassis_posture_info.foot_speed =
        (chassis->foot_motor_L.speed + chassis->foot_motor_R.speed) / 2.0f;

    //足端角度解算
    chassis_leg_forward_kinematics(&chassis->chassis_posture_info.chassis_posture_L,
                                   chassis->joint_motor_1.position, chassis->joint_motor_1.velocity,
                                   chassis->joint_motor_2.position, chassis->joint_motor_2.velocity);
    chassis_leg_forward_kinematics(&chassis->chassis_posture_info.chassis_posture_R,
                                   chassis->joint_motor_4.position, chassis->joint_motor_4.velocity,
                                   chassis->joint_motor_3.position, chassis->joint_motor_3.velocity);
}

static void read_imu_feedback(chassis_move_t *chassis)
{
    //陀螺仪数据更新
    chassis->chassis_posture_info.yaw_gyro = chassis->chassis_INS_gyro[INS_GYRO_YAW_ADDRESS_OFFSET];
    chassis->chassis_posture_info.pitch_gyro = chassis->chassis_INS_gyro[INS_GYRO_PITCH_ADDRESS_OFFSET];
    chassis->chassis_posture_info.roll_gyro = chassis->chassis_INS_gyro[INS_GYRO_ROLL_ADDRESS_OFFSET];

    chassis->chassis_posture_info.x_accel = chassis->chassis_INS_accel[INS_ACCEL_X_ADDRESS_OFFSET];
    chassis->chassis_posture_info.y_accel = chassis->chassis_INS_accel[INS_ACCEL_Y_ADDRESS_OFFSET];
    chassis->chassis_posture_info.z_accel = chassis->chassis_INS_accel[INS_ACCEL_Z_ADDRESS_OFFSET];

    chassis->chassis_posture_info.yaw_angle = rad_format(chassis->chassis_INS_angle[INS_YAW_ADDRESS_OFFSET]);
    const float yaw_delta =
        chassis->chassis_posture_info.yaw_angle - chassis->chassis_posture_info.yaw_angle_last;
    if (yaw_delta < -PI)
    {
        chassis->chassis_posture_info.yaw_round_cnt++;
    }
    else if (yaw_delta > PI)
    {
        chassis->chassis_posture_info.yaw_round_cnt--;
    }
    chassis->chassis_posture_info.yaw_angle_total =
        chassis->chassis_posture_info.yaw_round_cnt * PI2 + chassis->chassis_posture_info.yaw_angle;
    chassis->chassis_posture_info.yaw_angle_last = chassis->chassis_posture_info.yaw_angle;
    chassis->chassis_posture_info.pitch_angle =
        rad_format(chassis->chassis_INS_angle[INS_PITCH_ADDRESS_OFFSET]);
    chassis->chassis_posture_info.roll_angle = chassis->chassis_INS_angle[INS_ROLL_ADDRESS_OFFSET];
}

/* 两侧局部坐标镜像，发布时统一为对地腿角及角速度。 */
static void update_ground_angles(chassis_posture_info_t *posture)
{
    posture->chassis_posture_L.leg_angle = posture->chassis_posture_L.leg_angle_local + posture->pitch_angle;
    posture->chassis_posture_R.leg_angle = -posture->chassis_posture_R.leg_angle_local + posture->pitch_angle;
    posture->chassis_posture_L.leg_gyro = posture->chassis_posture_L.leg_gyro_local + posture->pitch_gyro;
    posture->chassis_posture_R.leg_gyro = -posture->chassis_posture_R.leg_gyro_local + posture->pitch_gyro;
}

/* 首帧及异常周期只建立差分基准。dt_s 包含本轮任务调度和通信耗时。 */
static void update_leg_history(chassis_leg_posture_t *leg, float dt_s, uint8_t reset)
{
    const float alpha = 0.7f;
    if (reset)
    {
        leg->leg_ddlength = 0.0f;
    }
    else
    {
        const float acceleration = (leg->leg_dlength_jacobian - leg->last_leg_dlength_jacobian) / dt_s;
        leg->leg_ddlength = alpha * acceleration + (1.0f - alpha) * leg->last_leg_ddlength;
    }
    leg->last_leg_angle = leg->leg_angle;
    leg->last_leg_length = leg->leg_length;
    leg->last_leg_dlength_jacobian = leg->leg_dlength_jacobian;
    leg->last_leg_ddlength = leg->leg_ddlength;
}

static void read_feedback(chassis_move_t *chassis, float dt_s)
{
    read_motor_feedback(chassis);
    read_imu_feedback(chassis);
    chassis_posture_info_t *posture = &chassis->chassis_posture_info;
    update_ground_angles(posture);
    const uint8_t reset = chassis->flag_info.init_flag || !isfinite(dt_s) || dt_s <= 0.0f || dt_s > 0.05f;
    update_leg_history(&posture->chassis_posture_L, dt_s, reset);
    update_leg_history(&posture->chassis_posture_R, dt_s, reset);
    //云台相对角度更新
    chassis->gimbal_yaw_motor.relative_angle =
        theta_format(chassis->gimbal_yaw_motor.gimbal_motor_measure->angle);
}

/* ZYX 姿态，车体系 X前/Y左/Z上；水平投影中重力分量为零。 */
static float forward_acceleration(float ax, float ay, float az, float pitch, float roll)
{
    return cosf(pitch) * ax + sinf(pitch) * (sinf(roll) * ay + cosf(roll) * az);
}
float wheel_velocity;
static void update_velocity(chassis_move_t *chassis, float dt_s)
{
    /* 本周期 IMU、腿部和接地检测已更新，统一在这里发布速度和里程。 */
    const uint32_t timeout = pdMS_TO_TICKS(CHASSIS_SENSOR_FRESH_MS);
    const uint32_t tick_l = chassis->foot_motor_L.motor_measure->last_update_time;
    const uint32_t tick_r = chassis->foot_motor_R.motor_measure->last_update_time;
    const uint32_t tick_yaw = chassis->gimbal_yaw_motor.gimbal_motor_measure->last_update_time;
    /* 最后取 now，避免 CAN 中断跨 tick 时把新样本误算为超时，反复释放位置锁。 */
    const uint32_t now = (uint32_t)xTaskGetTickCount();
    chassis_odometry.yaw_fresh = tick_yaw != 0u && now - tick_yaw <= timeout;
    chassis_odometry.wheels_fresh =
        tick_l != 0u && tick_r != 0u && now - tick_l <= timeout && now - tick_r <= timeout &&
        isfinite(chassis->foot_motor_L.speed) && isfinite(chassis->foot_motor_R.speed);
    const uint8_t wheel_valid = chassis_odometry.wheels_fresh &&
                                chassis->flag_info.suspend_flag_L == ON_GROUND &&
                                chassis->flag_info.suspend_flag_R == ON_GROUND;
    wheel_velocity = 0.5f * chassis->foot_motor_L.speed + 0.5f * chassis->foot_motor_R.speed;
    const chassis_posture_info_t *posture = &chassis->chassis_posture_info;
    const float acceleration = forward_acceleration(posture->x_accel, posture->y_accel, posture->z_accel,
                                                    posture->pitch_angle, posture->roll_angle);
    const chassis_command_t *cmd = &chassis->command;
    chassis_odometry.forward_accel_m_s2 = acceleration;
    const uint8_t quiet =
        wheel_valid &&
        chassis_is_balancing_on_ground(&chassis->mode, &chassis->flag_info, &chassis->command) &&
        isfinite(dt_s) && dt_s > 0.0f && dt_s <= 0.05f && fabsf(cmd->vx_set) < 0.02f &&
        fabsf(cmd->vy_set) < 0.02f && fabsf(cmd->wz_set) < 0.02f && fabsf(posture->yaw_gyro_set) < 0.02f &&
        fabsf(posture->yaw_gyro) < 0.08f && fabsf(wheel_velocity) < 0.04f &&
        fabsf(chassis->foot_motor_L.speed) < 0.05f && fabsf(chassis->foot_motor_R.speed) < 0.05f &&
        fabsf(posture->pitch_gyro) < 0.08f && fabsf(posture->roll_gyro) < 0.08f &&
        fabsf(posture->chassis_posture_L.leg_gyro) < 0.08f &&
        fabsf(posture->chassis_posture_R.leg_gyro) < 0.08f &&
        fabsf(acceleration - chassis_velocity_kf_get()->accel_bias_m_s2) < 0.15f;
    chassis_odometry.stationary_time_s =
        quiet ? fminf(chassis_odometry.stationary_time_s + dt_s, 0.2f) : 0.0f;
    chassis_odometry.stationary_filter = chassis_odometry.stationary_time_s >= 0.2f;
    chassis_velocity_kf_set_stationary(chassis_odometry.stationary_filter);
    const uint8_t fused_valid = chassis_velocity_kf_update(acceleration, wheel_velocity, dt_s, wheel_valid);
    const chassis_velocity_kf_result_t *result = chassis_velocity_kf_get();

    /* IMU/滤波异常但落地轮速仍可信时，回退原轮速。
     * 两者都无效则暂停积分和位置锁，不能继续使用过期的 KF 数值。 */
    const float speed = fused_valid ? result->speed_m_s : (wheel_valid ? wheel_velocity : NAN);
    chassis_odometry.accel_bias_m_s2 = result->accel_bias_m_s2;
    chassis_odometry.fusion_valid = result->valid;
    chassis_odometry.left_current = chassis->foot_motor_L.motor_measure->given_current;
    chassis_odometry.right_current = chassis->foot_motor_R.motor_measure->given_current;
    chassis_odometry.sample_valid = isfinite(speed) && isfinite(dt_s) && dt_s > 0.0f && dt_s <= 0.05f;
    chassis_odometry.speed_m_s = chassis_odometry.sample_valid ? speed : 0.0f;
    if (chassis_odometry.sample_valid)
        chassis_odometry.distance_m += speed * dt_s;
    chassis->chassis_posture_info.speed_m_s = chassis_odometry.speed_m_s;
    chassis->chassis_posture_info.distance_m = chassis_odometry.distance_m;
}

void chassis_observer_init(chassis_move_t *c)
{
    c->joint_motor_1.motor_measure = get_DM_motor_measure_point(0);
    c->joint_motor_2.motor_measure = get_DM_motor_measure_point(1);
    c->joint_motor_3.motor_measure = get_DM_motor_measure_point(2);
    c->joint_motor_4.motor_measure = get_DM_motor_measure_point(3);
    c->foot_motor_L.motor_measure = get_chassis_motor_measure_point(0);
    c->foot_motor_R.motor_measure = get_chassis_motor_measure_point(1);
    c->gimbal_yaw_motor.gimbal_motor_measure = get_yaw_gimbal_motor_measure_point();

    chassis_velocity_kf_init(0.0f);
    chassis_odometry = (chassis_odometry_t){0};
    chassis_joint_status = (chassis_joint_status_t){0};
    contact_timers = (chassis_contact_t){0};
    c->flag_info.init_flag = 1;
    read_feedback(c, 0.0f);
    c->flag_info.init_flag = 0;
    c->gimbal_yaw_motor.relative_angle_init = CHASSIS_GIMBAL_FORWARD_DEG;
}

void chassis_observer_update(chassis_move_t *c, float dt_s)
{
    read_feedback(c, dt_s);
    chassis_contact_update(&contact_timers, &c->chassis_posture_info, &c->torque_info, &c->flag_info,
                           c->mode.jumping_stage, c->cycle_ms);
    update_velocity(c, dt_s);
}
