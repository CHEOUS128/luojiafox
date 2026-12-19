#include "chassis_config.h"
#include "user_lib.h"
#include "chassis_control.h"
#include "chassis_control_config.h"
#include "chassis_balance.h"
#include "chassis_leg_math.h"
#include "lqr.h"
#include <math.h>

chassis_feedforward_t chassis_feedforward;
chassis_balance_reference_t chassis_balance_reference;
chassis_lqr_feedback_t chassis_lqr_feedback;
static uint8_t startup_torque_ramp;

static void calculate_roll(const chassis_control_frame_t *c, float dt_s)
{
    pid_type_def *pid = &c->pid->roll;
    const chassis_posture_info_t *p = c->posture;
    const uint8_t blending = c->policy.recovering && c->policy.balance_scale > 0.0f;
    if ((!c->policy.balancing && !blending) || !isfinite(dt_s) || dt_s <= 0.0f || dt_s > 0.05f ||
        !isfinite(p->roll_angle) || !isfinite(c->reference->roll_rad) || !isfinite(p->roll_gyro))
    {
        PID_clear(pid);
        return;
    }
    pid->set = c->reference->roll_rad;
    pid->fdb = p->roll_angle;
    pid->error[0] = pid->set - pid->fdb;
    pid->Pout = pid->Kp * pid->error[0];
    pid->Dout = -pid->Kd * p->roll_gyro;
    const float delta_i = pid->Ki * pid->error[0] * dt_s / ROLL_PID_NOMINAL_DT_S;
    const float candidate = fp32_constrain(pid->Iout + delta_i, -pid->max_iout, pid->max_iout);
    const float raw_output = pid->Pout + candidate + pid->Dout;
    const uint8_t actuator_limited = c->actuator_limited;
    /* 饱和时只允许反向消除积分。 */
    if ((!actuator_limited && fabsf(raw_output) <= pid->max_out) ||
        (actuator_limited ? pid->Iout * delta_i < 0.0f : raw_output * delta_i <= 0.0f))
        pid->Iout = candidate;
    pid->out = fp32_constrain(pid->Pout + pid->Iout + pid->Dout, -pid->max_out, pid->max_out);
}

void chassis_control_init(chassis_pid_bank_t *pid)
{
    *pid = (chassis_pid_bank_t){0};
    chassis_feedforward = (chassis_feedforward_t){0};
    chassis_balance_reference = (chassis_balance_reference_t){0};
    chassis_lqr_feedback = (chassis_lqr_feedback_t){0};
    startup_torque_ramp = 0u;
    const fp32 leg_L_pid[3] = {LEG_L_SET_PID_KP, LEG_L_SET_PID_KI, LEG_L_SET_PID_KD};
    const fp32 leg_R_pid[3] = {LEG_R_SET_PID_KP, LEG_R_SET_PID_KI, LEG_R_SET_PID_KD};
    const fp32 roll_pid[3] = {ROLL_PID_KP, ROLL_PID_KI, ROLL_PID_KD};
    PID_init(&pid->left_length, PID_POSITION, leg_L_pid, LEG_SET_PID_OUT, LEG_L_SET_PID_IOUT);
    PID_init(&pid->right_length, PID_POSITION, leg_R_pid, LEG_SET_PID_OUT, LEG_R_SET_PID_IOUT);
    PID_init(&pid->roll, PID_POSITION, roll_pid, ROLL_PID_OUT, ROLL_PID_IOUT);
}

float chassis_control_get_leg_angle_reference(void)
{
    return chassis_balance_reference.leg_ground_rad;
}

static void apply_integral_tuning(pid_type_def *pid, fp32 ki, fp32 limit)
{
    if (!isfinite(ki) || !isfinite(limit) || ki < 0.0f || limit < 0.0f)
        return;
    /* 积分限幅不需要超过整个 PID 的输出限幅。 */
    limit = fminf(limit, pid->max_out);
    pid->Ki = ki;
    pid->max_iout = limit;
    if (pid->Iout > limit)
        pid->Iout = limit;
    else if (pid->Iout < -limit)
        pid->Iout = -limit;
}

/* 误差只从已提交的目标和本拍观测形成。旧调试字段不再参与目标计算。 */
static void calculate_lqr_feedback(const chassis_posture_info_t *posture, const chassis_odometry_t *odom,
                                   const chassis_reference_t *ref, const float gain[4][10],
                                   float cross_leg_scale)
{
    const chassis_leg_posture_t *left = &posture->chassis_posture_L;
    const chassis_leg_posture_t *right = &posture->chassis_posture_R;
    /* 数组下标与 K 的列一一对应；全部采用“目标 - 测量”。 */
    const float state_error[CHASSIS_LQR_STATE_COUNT] = {
        [LQR_X_POSITION] = odom->sample_valid ? ref->distance_m - odom->distance_m : 0.0f,
        [LQR_X_SPEED] = odom->sample_valid ? ref->speed_m_s - odom->speed_m_s : 0.0f,
        [LQR_X_YAW] = ref->yaw_rad - posture->yaw_angle_total,
        [LQR_X_YAW_RATE] = ref->yaw_rate_rad_s - posture->yaw_gyro,
        [LQR_X_LEG_L_ANGLE] = ref->left_rad + chassis_balance_reference.leg_ground_rad - left->leg_angle,
        [LQR_X_LEG_L_RATE] = -left->leg_gyro,
        [LQR_X_LEG_R_ANGLE] = ref->right_rad + chassis_balance_reference.leg_ground_rad - right->leg_angle,
        [LQR_X_LEG_R_RATE] = -right->leg_gyro,
        [LQR_X_BODY_PITCH] =
            posture->pitch_angle_set + chassis_balance_reference.pitch_rad - posture->pitch_angle,
        [LQR_X_BODY_PITCH_RATE] = posture->pitch_gyro_set - posture->pitch_gyro};
    chassis_lqr_feedback_calculate(gain, state_error, cross_leg_scale, &chassis_lqr_feedback);
}

static void chassis_apply_com_feedforward(const chassis_control_frame_t *chassis,
                                          const chassis_balance_params_t *balance, float dt_s)
{
    const uint8_t allowed = balance->com_moment_valid && chassis->policy.balancing;
    chassis_feedforward_step(&chassis_feedforward, allowed, balance->com_enabled, balance->com_moment_kg_m,
                             chassis->posture->pitch_angle, dt_s);
    /* 模型坐标下左右同号，右腿镜像仍只在 VMC 内进行一次。
     * 不向轮端加恒定驱动力，不绕过原有关节输出限幅。 */
    chassis->torque->joint_balancing_torque_L += chassis_feedforward.applied_per_leg_nm;
    chassis->torque->joint_balancing_torque_R += chassis_feedforward.applied_per_leg_nm;
}

static void apply_airborne_torque(const chassis_control_frame_t *chassis)
{
    /* 离地侧保留摆腿角反馈，清零轮端力矩。 */
    if (chassis->flags->suspend_flag_R == OFF_GROUND)
    {
        chassis->torque->joint_balancing_torque_R =
            (+LQR[LQR_U_LEG_R][LQR_X_LEG_R_ANGLE] *
                 (chassis->reference->right_rad - chassis->posture->chassis_posture_R.leg_angle) +
             LQR[LQR_U_LEG_R][LQR_X_LEG_R_RATE] * (0.0f - chassis->posture->chassis_posture_R.leg_gyro));
        chassis->torque->joint_moving_torque_R = 0.0f;
        chassis->torque->foot_balancing_torque_R = 0.0f;
        chassis->torque->foot_moving_torque_R = 0.0f;
    }

    if (chassis->flags->suspend_flag_L == OFF_GROUND)
    {
        chassis->torque->joint_balancing_torque_L =
            (+LQR[LQR_U_LEG_L][LQR_X_LEG_L_ANGLE] *
                 (chassis->reference->left_rad - chassis->posture->chassis_posture_L.leg_angle) +
             LQR[LQR_U_LEG_L][LQR_X_LEG_L_RATE] * (0.0f - chassis->posture->chassis_posture_L.leg_gyro));
        chassis->torque->joint_moving_torque_L = 0.0f;
        chassis->torque->foot_balancing_torque_L = 0.0f;
        chassis->torque->foot_moving_torque_L = 0.0f;
    }
}

/* 伸腿、收腿阶段使用各自的 PD 参数，常规支撑由腿长 PID 和前馈合成。 */
static void calculate_leg_support(const chassis_control_frame_t *chassis, const chassis_jump_params_t *jump)
{
    const chassis_leg_posture_t *left = &chassis->posture->chassis_posture_L;
    const chassis_leg_posture_t *right = &chassis->posture->chassis_posture_R;
    const jumping_stage_e stage = chassis->mode->jumping_stage;
    if (stage == EXTENDING_LEGS || stage == RETRACTING_AFTER_EXTENSION)
    {
        const chassis_pd_t l = stage == EXTENDING_LEGS ? jump->extend_left : jump->retract_left;
        const chassis_pd_t r = stage == EXTENDING_LEGS ? jump->extend_right : jump->retract_right;
        chassis->torque->joint_stand_torque_L = l.kp * (chassis->reference->left_m - left->leg_length) +
                                                l.kd * (0.0f - left->leg_dlength_jacobian);
        chassis->torque->joint_stand_torque_R = r.kp * (chassis->reference->right_m - right->leg_length) +
                                                r.kd * (0.0f - right->leg_dlength_jacobian);
    }
    else
    {
        PID_calc(&chassis->pid->left_length, left->leg_length, chassis->reference->left_m);
        PID_calc(&chassis->pid->right_length, right->leg_length, chassis->reference->right_m);
        chassis->torque->joint_stand_torque_L =
            chassis->pid->left_length.out + (chassis->flags->suspend_flag_L == OFF_GROUND
                                                 ? 0.6f * LEG_SUPPORT_FEEDFORWARD_N
                                                 : LEG_SUPPORT_FEEDFORWARD_N);
        chassis->torque->joint_stand_torque_R =
            chassis->pid->right_length.out + (chassis->flags->suspend_flag_R == OFF_GROUND
                                                  ? 0.6f * LEG_SUPPORT_FEEDFORWARD_N
                                                  : LEG_SUPPORT_FEEDFORWARD_N);
    }
}

static void apply_leg_feedback(const chassis_control_frame_t *chassis)
{
    const chassis_leg_posture_t *left = &chassis->posture->chassis_posture_L;
    const chassis_leg_posture_t *right = &chassis->posture->chassis_posture_R;
    if (chassis->mode->jumping_stage == RETRACTING_AFTER_EXTENSION)
    {
        /* 空中收腿阶段只保留各腿自身的角度和角速度反馈。 */
        chassis->torque->joint_balancing_torque_L =
            (+LQR[LQR_U_LEG_L][LQR_X_LEG_L_ANGLE] * (chassis->reference->left_rad - left->leg_angle) +
             LQR[LQR_U_LEG_L][LQR_X_LEG_L_RATE] * (0.0f - left->leg_gyro));
        chassis->torque->joint_balancing_torque_R =
            (+LQR[LQR_U_LEG_R][LQR_X_LEG_R_ANGLE] * (chassis->reference->right_rad - right->leg_angle) +
             LQR[LQR_U_LEG_R][LQR_X_LEG_R_RATE] * (0.0f - right->leg_gyro));

        chassis->torque->joint_moving_torque_L = 0.0f;
        chassis->torque->joint_moving_torque_R = 0.0f;
    }
    else
    {
        /* 虚拟腿摆动力矩：后续再与腿长支撑力一起经 VMC 分配到关节电机。 */
        chassis->torque->joint_balancing_torque_L = chassis_lqr_feedback.left_leg.balance_nm;
        chassis->torque->joint_balancing_torque_R = chassis_lqr_feedback.right_leg.balance_nm;
        chassis->torque->joint_moving_torque_L = chassis_lqr_feedback.left_leg.motion_nm;
        chassis->torque->joint_moving_torque_R = chassis_lqr_feedback.right_leg.motion_nm;
    }
}

static void apply_wheel_feedback_and_limits(const chassis_control_frame_t *chassis)
{
    /* 轮端力矩：LQR 输出为模型坐标，在这里保留原有右轮镜像。 */
    chassis->torque->foot_balancing_torque_L = chassis_lqr_feedback.left_wheel.balance_nm;
    chassis->torque->foot_moving_torque_L = chassis_lqr_feedback.left_wheel.motion_nm;
    chassis->torque->foot_balancing_torque_R = -chassis_lqr_feedback.right_wheel.balance_nm;
    chassis->torque->foot_moving_torque_R = -chassis_lqr_feedback.right_wheel.motion_nm;

    if (chassis->flags->suspend_flag_R == OFF_GROUND || chassis->flags->suspend_flag_L == OFF_GROUND)
    {
        // 离地状态统一处理
        apply_airborne_torque(chassis);
    }
    chassis->torque->foot_moving_torque_L =
        fp32_constrain(chassis->torque->foot_moving_torque_L, -WHEEL_MOTION_LIMIT_NM, WHEEL_MOTION_LIMIT_NM);
    chassis->torque->foot_moving_torque_R =
        fp32_constrain(chassis->torque->foot_moving_torque_R, -WHEEL_MOTION_LIMIT_NM, WHEEL_MOTION_LIMIT_NM);
    chassis->torque->joint_moving_torque_L =
        fp32_constrain(chassis->torque->joint_moving_torque_L, -JOINT_MOTION_LIMIT_NM, JOINT_MOTION_LIMIT_NM);
    chassis->torque->joint_moving_torque_R =
        fp32_constrain(chassis->torque->joint_moving_torque_R, -JOINT_MOTION_LIMIT_NM, JOINT_MOTION_LIMIT_NM);
}

void chassis_control_calculate(const chassis_control_frame_t *chassis, const chassis_odometry_t *odometry,
                               const chassis_parameters_t *params, float dt_s)
{
    const chassis_leg_posture_t *left = &chassis->posture->chassis_posture_L;
    const chassis_leg_posture_t *right = &chassis->posture->chassis_posture_R;
    const chassis_balance_params_t *balance = &params->balance;
    apply_integral_tuning(&chassis->pid->roll, balance->roll_ki, balance->roll_i_limit);
    const float leg_length_m = 0.5f * (left->leg_length + right->leg_length);
    chassis_balance_reference_step(&chassis_balance_reference, chassis->mode->chassis_mode == ENABLE_CHASSIS,
                                   balance->pitch_rad, leg_length_m, balance->leg_ground_rad, dt_s);

    chassis_lqr_gain_calculate(left->leg_length, right->leg_length, LQR);
    /* 预起立阶段由恢复控制器输出速度/PID，先不计算大角度 LQR 力矩。 */
    if (chassis->mode->chassis_balancing_mode == FOOT_LAUNCHING ||
        (chassis->policy.recovering && chassis->policy.balance_scale == 0.0f))
    {
        PID_clear(&chassis->pid->roll);
        chassis_lqr_feedback = (chassis_lqr_feedback_t){0};
        return;
    }
    calculate_roll(chassis, dt_s);
    chassis->torque->joint_roll_torque_R = -chassis->pid->roll.out;
    chassis->torque->joint_roll_torque_L = chassis->pid->roll.out;

    calculate_leg_support(chassis, &params->jump);
    const uint8_t blending = chassis->policy.recovering && chassis->policy.balance_scale > 0.0f;
    const float cross_scale = chassis->policy.balancing || blending ? balance->cross_leg_scale : 0.0f;
    calculate_lqr_feedback(chassis->posture, odometry, chassis->reference, LQR, cross_scale);
    apply_leg_feedback(chassis);
    apply_wheel_feedback_and_limits(chassis);
    chassis_apply_com_feedforward(chassis, balance, dt_s);
}

/* 起立力矩先按每台电机限幅，再限制变化率；正常运动保留原限幅。 */
static float limit_joint_torque(const chassis_control_policy_t *policy, float request, float previous,
                                float dt_s)
{
    const float limit = policy->joint_limit_nm;
    request = fp32_constrain(request, -limit, limit);
    if ((!policy->recovering && !startup_torque_ramp) || limit == 0.0f)
        return request;
    const float step = policy->slew_nm_s * dt_s;
    previous = isfinite(previous) ? fp32_constrain(previous, -limit, limit) : 0.0f;
    return previous + fp32_constrain(request - previous, -step, step);
}

/* 调试波形沿用原有字段名。左右两侧的 first/second 分别对应电机 1/2 与 4/3，
 * 各分量记录限幅前的电机侧力矩，单位 N·m。 */
static void record_joint_torque_components(torque_info_t *record, const chassis_leg_motor_torque_t *left,
                                           const chassis_leg_motor_torque_t *right)
{
    record->joint_vertical_torque_temp1_L = left->support_first_nm;
    record->joint_vertical_torque_temp2_L = left->support_second_nm;
    record->joint_horizontal_torque_temp1_L = left->balance_first_nm;
    record->joint_horizontal_torque_temp2_L = left->balance_second_nm;
    record->joint_vertical_torque_temp1_R = right->support_first_nm;
    record->joint_vertical_torque_temp2_R = right->support_second_nm;
    record->joint_horizontal_torque_temp1_R = right->balance_first_nm;
    record->joint_horizontal_torque_temp2_R = right->balance_second_nm;
}

static void compose_wheel_and_leg_torques(const chassis_control_frame_t *chassis, uint8_t climb_length_only)
{
    chassis->torque->foot_horizontal_torque_L =
        chassis->torque->foot_balancing_torque_L + chassis->torque->foot_moving_torque_L;
    chassis->torque->foot_horizontal_torque_R =
        chassis->torque->foot_balancing_torque_R + chassis->torque->foot_moving_torque_R; // 足端轮子水平力矩

    chassis->output->left_wheel_nm = chassis->torque->foot_horizontal_torque_L;
    chassis->output->right_wheel_nm = chassis->torque->foot_horizontal_torque_R;
    chassis->output->left_wheel_nm =
        fp32_constrain(chassis->output->left_wheel_nm, -WHEEL_OUTPUT_LIMIT_NM, WHEEL_OUTPUT_LIMIT_NM);
    chassis->output->right_wheel_nm =
        fp32_constrain(chassis->output->right_wheel_nm, -WHEEL_OUTPUT_LIMIT_NM, WHEEL_OUTPUT_LIMIT_NM);
    /* 只控腿长时同步切掉固定前馈，防止再次引入摆腿力矩。 */
    const fp32 forward_torque =
        climb_length_only || chassis->swing->active || chassis->mode->chassis_mode != ENABLE_CHASSIS
            ? 0.0f
            : LEG_FORWARD_TORQUE_NM * chassis->policy.balance_scale;
    chassis->torque->joint_horizontal_torque_L =
        chassis->torque->joint_balancing_torque_L + chassis->torque->joint_moving_torque_L + forward_torque;
    chassis->torque->joint_horizontal_torque_R =
        chassis->torque->joint_balancing_torque_R + chassis->torque->joint_moving_torque_R + forward_torque;

    chassis->torque->joint_vertical_torque_L =
        chassis->torque->joint_stand_torque_L + chassis->torque->joint_roll_torque_L;
    chassis->torque->joint_vertical_torque_R =
        chassis->torque->joint_stand_torque_R + chassis->torque->joint_roll_torque_R;
}

/* 左右腿局部坐标系不同，映射结果按实际电机顺序 1、2、3、4 返回。 */
static void map_joint_requests(const chassis_control_frame_t *chassis, float request_nm[4])
{
    /* N=d(phi1,phi2)/d(length,Q0) 是逆运动学雅可比。
     * phi1=-q_first, phi2=q_second，故电机力矩为
     * diag(-1,+1)*N^(-T)*[F,T_local]，不能遗漏电机坐标变换。
     * 左腿电机顺序为 (1,2)，theta_L=Q0；右腿为 (4,3)，theta_R=-Q0。
     * 因此 T_local_L=T_model_L，T_local_R=-T_model_R。
     */
    const chassis_leg_jacobian_t left_jacobian =
        chassis_leg_inverse_jacobian(&chassis->posture->chassis_posture_L);
    const chassis_leg_jacobian_t right_jacobian =
        chassis_leg_inverse_jacobian(&chassis->posture->chassis_posture_R);
    chassis->mapping->invJ1_L = left_jacobian.n11;
    chassis->mapping->invJ2_L = left_jacobian.n21;
    chassis->mapping->invJ3_L = left_jacobian.n12;
    chassis->mapping->invJ4_L = left_jacobian.n22;
    chassis->mapping->invJ1_R = right_jacobian.n11;
    chassis->mapping->invJ2_R = right_jacobian.n21;
    chassis->mapping->invJ3_R = right_jacobian.n12;
    chassis->mapping->invJ4_R = right_jacobian.n22;

    const chassis_leg_motor_torque_t left_torque =
        chassis_leg_map_wrench(left_jacobian, chassis->torque->joint_vertical_torque_L,
                               chassis->torque->joint_horizontal_torque_L, 0);
    const chassis_leg_motor_torque_t right_torque =
        chassis_leg_map_wrench(right_jacobian, chassis->torque->joint_vertical_torque_R,
                               chassis->torque->joint_horizontal_torque_R, 1);
    record_joint_torque_components(chassis->torque, &left_torque, &right_torque);

    request_nm[0] = left_torque.support_first_nm + left_torque.balance_first_nm;
    request_nm[1] = left_torque.support_second_nm + left_torque.balance_second_nm;
    request_nm[2] = right_torque.support_second_nm + right_torque.balance_second_nm;
    request_nm[3] = right_torque.support_first_nm + right_torque.balance_first_nm;
}

void chassis_control_map(const chassis_control_frame_t *chassis, float dt_s)
{
    if (chassis->policy.recovering)
        startup_torque_ramp = 1u;
    chassis_output_t *out = chassis->output;
    *out = (chassis_output_t){0};
    const uint8_t climb_length_only = chassis->policy.length_only;
    out->velocity_mode =
        chassis->swing->active && !climb_length_only && chassis->mode->chassis_mode == ENABLE_CHASSIS;
    if (out->velocity_mode)
    {
        out->left_rate_rad_s = chassis->swing->left_rad_s;
        out->right_rate_rad_s = -chassis->swing->right_rad_s;
        return;
    }
    if (chassis->mode->chassis_mode == DISABLE_CHASSIS || chassis->policy.block_torque)
        return;

    if (climb_length_only)
    {
        torque_info_t *torque = chassis->torque;
        torque->joint_stand_torque_L = chassis->pid->left_length.out;
        torque->joint_stand_torque_R = chassis->pid->right_length.out;
        torque->foot_balancing_torque_L = torque->foot_balancing_torque_R = 0.0f;
        torque->foot_moving_torque_L = torque->foot_moving_torque_R = 0.0f;
        torque->joint_balancing_torque_L = torque->joint_balancing_torque_R = 0.0f;
        torque->joint_moving_torque_L = torque->joint_moving_torque_R = 0.0f;
        torque->joint_roll_torque_L = torque->joint_roll_torque_R = 0.0f;

        chassis_lqr_feedback = (chassis_lqr_feedback_t){0};
        chassis_feedforward.target_per_leg_nm = 0.0f;
        chassis_feedforward.applied_per_leg_nm = 0.0f;
    }

    compose_wheel_and_leg_torques(chassis, climb_length_only);
    float request_nm[4];
    map_joint_requests(chassis, request_nm);

    /* LQR 交接后仍需等四路都追上请求，再退出变化率限制。 */
    uint8_t settled = !chassis->policy.recovering;
    for (unsigned i = 0; i < 4; ++i)
    {
        out->joint_nm[i] = limit_joint_torque(&chassis->policy, request_nm[i], chassis->previous_nm[i], dt_s);
        const float target_nm =
            fp32_constrain(request_nm[i], -CHASSIS_JOINT_LIMIT_NM, CHASSIS_JOINT_LIMIT_NM);
        settled = settled && fabsf(out->joint_nm[i] - target_nm) < 0.0001f;
    }
    if (settled)
        startup_torque_ramp = 0u;
}
