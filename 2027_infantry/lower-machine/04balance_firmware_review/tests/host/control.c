#include "main.h"
#include "can_service.h"
#include "chassis_task.h"
#include "chassis_types.h"
#include "chassis_mode.h"
#include "chassis_recovery.h"
#include "chassis_control.h"
#include "chassis_balance.h"
#include "chassis_climb.h"
#include "chassis_observer.h"
#include "chassis_position.h"
#include "chassis_diagnostics.h"
#include "motor_cmd.h"
#include "chassis_step.h"
#include "chassis_motion.h"
#include "chassis_tuning.h"
#include "chassis_contact.h"
#include "kalman_service.h"
#include "referee.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

chassis_move_t chassis_move;
chassis_joint_status_t chassis_joint_status;
chassis_odometry_t chassis_odometry;
volatile chassis_can_stats_t chassis_can_stats;
test_clock_t test_clock;
robot_status_t robot_state;
power_heat_data_t power_heat_data;
const chassis_velocity_kf_result_t *chassis_velocity_kf_get(void)
{
    static const chassis_velocity_kf_result_t invalid = {0};
    return &invalid;
}
void osDelay(unsigned ticks)
{
    assert(0);
}

static unsigned events[16], used;
static uint8_t modes[5] = {0, 1, 1, 1, 1}, pending[5], fail_enable, fail_stop;
static float drive[5];
static int16_t wheel_l, wheel_r;

static void record(unsigned event)
{
    assert(used < 16);
    events[used++] = event;
}

void vTaskDelay(unsigned ticks)
{
    assert(ticks == 1);
    record(9);
}
uint8_t CAN_dm_control_mode(uint16_t id)
{
    return modes[id];
}
uint8_t CAN_dm_control_mode_pending(uint16_t id)
{
    return pending[id];
}
void CAN_dm_request_control_mode(uint16_t id, uint8_t mode)
{
    record(id);
    pending[id] = mode;
}
uint8_t CAN_clear_dm_error(void)
{
    record(8);
    return 1;
}
uint8_t CAN_dm_enable(uint16_t id)
{
    id &= 0xff;
    record(id);
    return id != fail_enable;
}
uint8_t speed_ctrl(float v, uint16_t id)
{
    record(id);
    drive[id] = v;
    return id != fail_stop;
}
uint8_t MIT_CtrlMotor(float p, float v, float kp, float kd, float t, uint16_t id)
{
    record(id);
    drive[id] = t;
    return 1;
}
void CAN_cmd_chassis(int16_t a, int16_t b, int16_t c, int16_t d)
{
    wheel_l = a;
    wheel_r = b;
    record(7);
}

static void test_link(void)
{
    chassis_link_status_t status = {0};
    chassis_command_t command = {0};
    chassis_data_t frame = {.vx_set = 1, .high_set = .27f, .chassis_mode = CHASSIS_MOVE_ON, .jump_flag = 1};
    chassis_command_update(&command, &status, &frame, 0, 0, 50);
    assert(!status.fresh && !command.vx_set && command.chassis_mode == CHASSIS_MODE_OFF);
    chassis_command_update(&command, &status, &frame, 1, UINT32_MAX - 5, 2);
    assert(status.fresh && status.age_ms == 8 && command.vx_set == 1);
    frame.vx_set = NAN;
    chassis_command_update(&command, &status, &frame, 2, 3, 3);
    assert(status.invalid_frames == 1 && command.vx_set == 1 && status.age_ms == 9);
    chassis_command_update(&command, &status, &frame, 2, 3, 95);
    assert(!status.fresh && !command.vx_set && !command.jump_flag && command.high_set == .27f);
    assert(command.chassis_mode == CHASSIS_MOVE_ON && command.auto_flag);
    chassis_command_update(&command, &status, &frame, 2, 3, 96);
    assert(status.timeout_events == 1);
    chassis_command_update(&command, &status, &frame, 2, 3, 1);
    assert(!status.fresh); /* A wrapped clock cannot revive the last packet. */
    frame.chassis_mode = CHASSIS_MODE_OFF;
    chassis_command_update(&command, &status, &frame, 3, 99, 100);
    assert(command.chassis_mode == CHASSIS_MODE_OFF);
    frame.vx_set = 0;
    chassis_command_update(&command, &status, &frame, 4, 101, 101);
    assert(status.fresh && status.age_ms == 0);
}

static void test_timing(void)
{
    chassis_timing_init();
    test_clock.CYCCNT = UINT32_MAX - 100;
    chassis_timing_begin();
    test_clock.CYCCNT += 168 * 300;
    chassis_timing_before_send();
    test_clock.CYCCNT += 168 * 1000;
    chassis_diagnostics_finish(&chassis_move, 0u);
    test_clock.CYCCNT += 168 * 2700;
    chassis_timing_begin();
    test_clock.CYCCNT += 168 * 6000;
    chassis_timing_begin();
    assert(chassis_timing.samples == 2 && chassis_timing.min_us == 4000 && chassis_timing.max_us == 6000);
    assert(chassis_timing.compute_us == 300 && chassis_timing.send_us == 1000);
    assert(chassis_timing.over_budget == 1 && chassis_timing.histogram[1] == 1 &&
           chassis_timing.histogram[3] == 1);
}

static void test_position(void)
{
    chassis_position_t state = {0};
    chassis_position_input_t input = {1, .004f, 0, .2f, .5f};
    for (unsigned i = 0; i < 100; ++i)
    {
        input.distance_m += .001f;
        chassis_position_step(&state, &input);
        assert(!state.locked && fabsf(state.reference_m - input.distance_m) < .06001f);
    }
    input.measured_speed_m_s = 0;
    for (unsigned i = 0; i < 40; ++i)
        chassis_position_step(&state, &input);
    assert(state.locked && state.reference_m == input.distance_m);
    input.dt_s = NAN;
    chassis_position_step(&state, &input);
    assert(!state.locked && !state.braking);
    input.dt_s = .004f;
    for (int i = 0; i < 99; ++i)
    {
        input.measured_speed_m_s = i % 2 ? .099f : .111f;
        chassis_position_step(&state, &input);
        assert(!state.locked);
    }
    input.measured_speed_m_s = .121f;
    chassis_position_step(&state, &input);
    assert(!state.locked && !state.creep_time_s);
    for (int i = 0; i < 105; ++i)
    {
        input.measured_speed_m_s = -.11f;
        input.distance_m -= .00044f;
        chassis_position_step(&state, &input);
    }
    assert(state.locked);
    const float captured = state.reference_m;
    input.measured_speed_m_s = .15f;
    input.distance_m += .01f;
    chassis_position_step(&state, &input);
    assert(state.locked && state.reference_m == captured);
    input.command_speed_m_s = .03f;
    chassis_position_step(&state, &input);
    assert(!state.locked && state.reference_m == input.distance_m && !state.creep_time_s);
}

static void transmit(chassis_move_t *c)
{
    used = 0;
    memset(drive, 0, sizeof drive);
    chassis_motor_send(c);
    const unsigned order[] = {1, 3, 9, 2, 4, 7};
    unsigned first = events[0] == 8;
    assert(used == 6 + first && !memcmp(events + first, order, sizeof order));
}

static void new_samples(void)
{
    for (unsigned i = 0; i < 4; ++i)
        chassis_joint_status.sequence[i] = ++chassis_can_stats.joint_sequence[i];
}

static void ack(unsigned id)
{
    assert(pending[id]);
    modes[id] = pending[id];
    pending[id] = 0;
}

static void assert_zero(void)
{
    assert(!wheel_l && !wheel_r);
    for (unsigned id = 1; id <= 4; ++id)
        assert(drive[id] == 0.0f);
}

static void step(chassis_move_t *c, uint8_t fresh)
{
    c->cycle_ms += 4;
    chassis_joint_status.fresh_mask = fresh;
    uint8_t ready = chassis_motor_mit_ready_mask(fresh);
    chassis_step(c, .004f, ready, 1u);
    transmit(c);
    chassis_diagnostics_finish(c, ready);
}

/* Real recovery, PID, LQR, mapping and grouped send. Only the hardware and observations are simulated. */
/* 调试镜像故意填入无效值。控制器必须使用 reference 和传入的里程观测。 */
static void test_control_inputs(const chassis_move_t *source)
{
    extern chassis_lqr_feedback_t chassis_lqr_feedback;
    chassis_move_t copy = *source;
    chassis_posture_info_t *p = &copy.chassis_posture_info;
    const chassis_odometry_t odom = {.sample_valid = 1, .speed_m_s = .1f, .distance_m = .2f};
    p->foot_speed_KF = p->foot_distance_K = p->foot_speed_set = p->foot_distance_set = NAN;
    p->yaw_angle_sett = p->yaw_gyro_set = p->roll_angle_set = NAN;
    p->chassis_posture_L.leg_angle_set = p->chassis_posture_R.leg_angle_set = NAN;
    p->chassis_posture_L.leg_length_set = p->chassis_posture_R.leg_length_set = NAN;
    assert(isnan(p->yaw_ref_rad));
    const chassis_control_frame_t frame = {
        .mode = &copy.mode,
        .flags = &copy.flag_info,
        .posture = p,
        .reference = &copy.reference,
        .policy = {.balance_scale = 1.0f, .balancing = 1u},
        .pid = &copy.controllers,
        .torque = &copy.torque_info,
    };
    chassis_control_calculate(&frame, &odom, &chassis_parameters, .004f);
    assert(isfinite(chassis_lqr_feedback.left_wheel.total_nm));
    assert(isfinite(chassis_lqr_feedback.right_leg.total_nm));
    assert(chassis_lqr_feedback.left_wheel.speed_nm != 0.0f);
    assert(copy.leg_L_length_pid.set == copy.reference.left_m);
    assert(copy.leg_R_length_pid.set == copy.reference.right_m);
}

static void confirm_off(chassis_move_t *c)
{
    c->command = (chassis_command_t){.high_set = .2f, .chassis_mode = CHASSIS_MODE_OFF};
    c->chassis_posture_info.z_accel = 9.81f;
    chassis_odometry.imu_fresh = chassis_odometry.wheels_fresh = 1u;
    for (unsigned i = 0; i < 40; ++i)
    {
        step(c, 15);
        assert_zero();
    }
    assert(!c->arm_blockers);
}

static void test_interlock(void)
{
    chassis_move_t *c = &chassis_move;
    chassis_step_init(c);
    c->command = (chassis_command_t){.high_set = .2f, .chassis_mode = CHASSIS_MOVE_ON};
    chassis_posture_info_t *p = &c->chassis_posture_info;
    p->pitch_angle = 1.0f;
    p->chassis_posture_L.leg_length = p->chassis_posture_R.leg_length = .18f;
    p->chassis_posture_L.leg_angle = p->chassis_posture_R.leg_angle = 0;
    for (int i = 0; i < 100; ++i)
    {
        step(c, 15);
        assert(c->mode.chassis_mode == DISABLE_CHASSIS && (c->arm_blockers & 8u));
        assert_zero();
    }
    confirm_off(c);
    chassis_odometry.imu_fresh = 0;
    step(c, 15);
    assert(c->arm_blockers & 2u);
    confirm_off(c);
    chassis_odometry.wheels_fresh = 0;
    c->command.chassis_mode = CHASSIS_MOVE_ON;
    step(c, 15);
    assert(c->mode.chassis_mode == DISABLE_CHASSIS && (c->arm_blockers & 2u));
    confirm_off(c);
    c->command.chassis_mode = CHASSIS_MOVE_ON;
    c->command.vx_set = .2f;
    step(c, 15);
    assert(c->mode.chassis_mode == DISABLE_CHASSIS && (c->arm_blockers & 4u));
    c->command.vx_set = 0;
    step(c, 15);
    assert(c->mode.chassis_mode == DISABLE_CHASSIS);
    confirm_off(c);
    c->command.chassis_mode = CHASSIS_MOVE_ON;
    step(c, 15);
    new_samples();
    step(c, 15);
    assert(chassis_recovery_stage() == REC_WAIT);
    assert_zero();
    c->command.recovery_flag = 1;
    step(c, 15);
    step(c, 15);
    assert(chassis_recovery_stage() == REC_SWING);
    step(c, 13);
    assert(chassis_recovery_stage() == REC_WAIT);
    assert_zero();
    step(c, 15);
    assert(chassis_recovery_stage() == REC_WAIT);
    c->command.recovery_flag = 0;
    p->pitch_angle = 0;
    step(c, 15);
    c->command.recovery_flag = 1;
    step(c, 15);
    new_samples();
    step(c, 15);
    assert(chassis_recovery_stage() == REC_IDLE && c->mode.chassis_balancing_mode == BALANCING_READY);
    c->command.recovery_flag = 0;
    p->pitch_angle = .81f;
    step(c, 15);
    assert(chassis_recovery_stage() == REC_WAIT);
    assert_zero();
    /* A timeout clears the key on the wire. A held key on reconnect must not start motion. */
    chassis_step(c, .004f, 15, 0u);
    c->command.recovery_flag = 1;
    step(c, 15);
    assert(chassis_recovery_stage() == REC_WAIT);
    assert_zero();
    c->command.recovery_flag = 0;
    p->chassis_posture_L.leg_angle = p->chassis_posture_R.leg_angle = 1.3f;
    step(c, 15);
    c->command.recovery_flag = 1;
    step(c, 15);
    step(c, 15);
    /* Pitch alone can put both ground angles in the rear window. No actual swing => stall. */
    assert(chassis_recovery_stage() == REC_SWING);
    for (unsigned i = 0; i < 400; ++i)
    {
        step(c, 15);
        assert(chassis_recovery_stage() == REC_SWING || chassis_recovery_stage() == REC_WAIT);
        assert(!wheel_l && !wheel_r);
    }
    assert(chassis_recovery_stage() == REC_WAIT);
    assert_zero();
    puts("PASS cold enable, missing sensors, neutral rearm, short-leg fall, rescue edge and stale swing");
    puts("PASS held rescue key on reconnect and stalled rescue without retraction");
}

/* Symmetric joint angles with a common rotation, mirrored on the right. */
static void set_rescue_pose(chassis_posture_info_t *p, float pitch, float local)
{
    chassis_leg_posture_t *l = &p->chassis_posture_L, *r = &p->chassis_posture_R;
    chassis_leg_forward_kinematics(l, -2.55f + local, 0, 2.55f + local, 0);
    chassis_leg_forward_kinematics(r, -2.55f - local, 0, 2.55f - local, 0);
    p->pitch_angle = pitch;
    l->leg_angle = l->leg_angle_local + pitch;
    r->leg_angle = -r->leg_angle_local + pitch;
}

static void start_fallen_swing(chassis_move_t *c)
{
    chassis_step_init(c);
    chassis_posture_info_t *p = &c->chassis_posture_info;
    *p = (chassis_posture_info_t){0};
    set_rescue_pose(p, 1.3f, 0);
    assert(fabsf(p->chassis_posture_L.leg_angle - 1.3f) < .001f &&
           fabsf(p->chassis_posture_R.leg_angle - 1.3f) < .001f);
    confirm_off(c);
    c->command.chassis_mode = CHASSIS_MOVE_ON;
    step(c, 15);
    new_samples();
    step(c, 15);
    assert(chassis_recovery_stage() == REC_WAIT);
    assert_zero();
    c->command.recovery_flag = 1;
    step(c, 15);
    step(c, 15);
    assert(chassis_recovery_stage() == REC_SWING);
    c->command.recovery_flag = 0;
}

static void test_fallen_swing(void)
{
    chassis_move_t *c = &chassis_move;
    chassis_posture_info_t *p = &c->chassis_posture_info;
    start_fallen_swing(c);
    /* Matching the requested speed must cancel the rate error on both mirrored sides. */
    chassis_leg_forward_kinematics(&p->chassis_posture_L, -2.55f, -.8f, 2.55f, -.8f);
    chassis_leg_forward_kinematics(&p->chassis_posture_R, -2.55f, .8f, 2.55f, .8f);
    step(c, 15);
    assert(fabsf(c->torque_info.joint_balancing_torque_L) < .001f);
    assert(fabsf(c->torque_info.joint_balancing_torque_R) < .001f);
    for (int i = 0; i < 80; ++i)
    {
        set_rescue_pose(p, 1.3f, -.001f * i);
        step(c, 15);
        assert(chassis_recovery_stage() == REC_SWING && !c->swing.active);
        assert(!wheel_l && !wheel_r);
        assert(!c->torque_info.joint_stand_torque_L && !c->torque_info.joint_stand_torque_R);
        assert(drive[1] < 0 && drive[2] < 0 && drive[3] > 0 && drive[4] > 0);
    }
    /* Crossing +/-pi in the local coordinates must not reverse the commanded swing. */
    for (int i = 1; i <= 1500; ++i)
    {
        set_rescue_pose(p, i < 1300 ? 1.0f : .1f, -.08f - .0032f * i);
        step(c, 15);
        assert(chassis_recovery_stage() == REC_SWING && !wheel_l && !wheel_r);
        assert(drive[1] < 0 && drive[2] < 0 && drive[3] > 0 && drive[4] > 0);
    }
    for (int i = 0; i < 100 && chassis_recovery_stage() == REC_SWING; ++i)
    {
        set_rescue_pose(p, .1f, 1.25f);
        step(c, 15);
    }
    assert(chassis_recovery_stage() == REC_SYNC);
    step(c, 15);
    assert(chassis_recovery_stage() == REC_RETRACT);
    for (int i = 0; i < 300 && chassis_recovery_stage() == REC_RETRACT; ++i)
    {
        p->chassis_posture_L.leg_length = c->reference.left_m;
        p->chassis_posture_R.leg_length = c->reference.right_m;
        step(c, 15);
    }
    assert(chassis_recovery_stage() == REC_BLEND);
    for (int i = 0; i < 510; ++i)
        step(c, 15);
    assert(chassis_recovery_stage() == REC_IDLE);
    puts("PASS fallen enable, rear-window rescue swing, upright retraction and balance");
}

static void test_fallen_stops(void)
{
    chassis_move_t *c = &chassis_move;
    chassis_posture_info_t *p = &c->chassis_posture_info;
    start_fallen_swing(c);
    for (int i = 1; i <= 2000 && chassis_recovery_stage() == REC_SWING; ++i)
    {
        set_rescue_pose(p, 1.3f, -.0032f * i);
        step(c, 15);
        if (i < 1950)
            assert(chassis_recovery_stage() == REC_SWING);
    }
    assert(chassis_recovery_stage() == REC_WAIT);
    assert_zero();

    start_fallen_swing(c);
    for (int i = 0; i < 37; ++i)
    {
        set_rescue_pose(p, .1f, 1.25f);
        step(c, 15);
        assert(chassis_recovery_stage() == REC_SWING);
    }
    step(c, 15);
    assert(chassis_recovery_stage() == REC_SYNC);
    set_rescue_pose(p, .6f, .75f);
    step(c, 15);
    assert(chassis_recovery_stage() == REC_WAIT);
    assert_zero();
    start_fallen_swing(c);
    set_rescue_pose(p, .1f, 1.25f);
    for (int i = 0; i < 39; ++i)
        step(c, 15);
    assert(chassis_recovery_stage() == REC_RETRACT);
    set_rescue_pose(p, 1.0f, 1.25f);
    step(c, 15);
    assert(chassis_recovery_stage() == REC_WAIT);
    assert_zero();
    puts("PASS one-turn rescue stop and tilt recheck before retraction");
}

static void test_startup(const char *dump)
{
    chassis_move_t *c = &chassis_move;
    chassis_step_init(c);
    chassis_leg_posture_t *l = &c->chassis_posture_info.chassis_posture_L;
    chassis_leg_posture_t *r = &c->chassis_posture_info.chassis_posture_R;
    chassis_leg_forward_kinematics(l, -.5f, 0, .5f, 0);
    *r = *l;
    l->leg_length = r->leg_length = .32f;
    l->leg_angle = r->leg_angle = 0;
    confirm_off(c);
    c->command.chassis_mode = CHASSIS_MOVE_ON;
    c->command.high_set = .2f;

    fail_enable = 2;
    step(c, 15);
    assert(events[0] == 8 && chassis_recovery_stage() == REC_SYNC);
    assert_zero();
    new_samples();
    fail_enable = 0;
    step(c, 15);
    assert(chassis_recovery_stage() == REC_SYNC && events[0] == 1);
    step(c, 15);
    assert(chassis_recovery_stage() == REC_SYNC);
    new_samples();
    step(c, 15);
    assert(chassis_recovery_stage() == REC_SWING);
    step(c, 15);
    ack(1);
    ack(3);
    ack(4);
    step(c, 15);
    assert_zero();
    ack(2);
    new_samples();
    step(c, 15);
    assert_zero();
    new_samples();
    step(c, 15);
    assert(drive[1] != 0 && drive[1] == drive[2] && drive[1] == -drive[3] && drive[3] == drive[4]);
    l->leg_angle = 1.3f;
    step(c, 15);
    assert(!drive[1] && !drive[2] && drive[3] != 0);
    r->leg_angle = 1.3f;
    fail_stop = 2;
    step(c, 15);
    assert(chassis_recovery_stage() == REC_SYNC);
    assert_zero();
    fail_stop = 0;
    step(c, 15);
    assert(!pending[2] && pending[1]);
    ack(1);
    ack(3);
    ack(4);
    step(c, 15);
    new_samples();
    for (int i = 0; i < 20; ++i)
    {
        step(c, 15);
        assert(chassis_recovery_stage() == REC_SYNC);
        assert_zero();
    }
    ack(2);
    fail_enable = 2;
    step(c, 15);
    assert_zero();
    fail_enable = 0;
    step(c, 15);
    assert_zero();
    step(c, 15);
    assert(chassis_recovery_stage() == REC_SYNC);
    new_samples();
    step(c, 13);
    assert(chassis_recovery_stage() == REC_SYNC);
    l->leg_length = .26f;
    r->leg_length = .31f;
    step(c, 15);
    assert(chassis_recovery_stage() == REC_RETRACT);
    assert(c->reference.left_m == .26f && c->reference.right_m == .31f);
    assert(c->reference.length_owner == REF_RECOVERY);
    assert(c->reference.angle_owner == REF_RECOVERY && c->reference.position_owner == REF_RECOVERY);
    assert(c->reference.yaw_owner == REF_RECOVERY && c->reference.yaw_rate_owner == REF_RECOVERY);
    for (int i = 0; i < 300; ++i)
    {
        float prev_l = c->reference.left_m, prev_r = c->reference.right_m;
        l->leg_length = prev_l;
        r->leg_length = prev_r;
        step(c, 15);
        if (chassis_recovery_stage() == REC_BLEND)
            break;
        assert(c->reference.left_m <= prev_l && c->reference.right_m <= prev_r);
        assert(c->torque_info.joint_stand_torque_L <= 0 && c->torque_info.joint_stand_torque_R <= 0);
    }
    assert(chassis_recovery_stage() == REC_BLEND);
    for (int i = 0; i < 510; ++i)
        step(c, 15);
    assert(chassis_recovery_stage() == REC_IDLE);
    FILE *file = fopen(dump, "wb");
    assert(file);
    assert(fwrite((const void *)&chassis_startup_trace, sizeof chassis_startup_trace, 1, file) == 1);
    assert(fclose(file) == 0);
    Plimit = .5f;
    c->command.vx_set = 1.0f;
    step(c, 15);
    assert(c->reference.speed_owner == REF_MOTION && c->chassis_posture_info.foot_speed_set == .5f);
    test_control_inputs(c);
    /* 主动关闭保留斜率限制。无效的质心力矩必须立刻清空残留输出。 */
    extern chassis_feedforward_t chassis_feedforward;
    const float saved_moment = tune_com_ff_moment;
    tune_com_ff_enable = 1;
    tune_com_ff_moment = .04f;
    for (unsigned i = 0; i < 4; ++i)
        step(c, 15);
    const float applied = chassis_feedforward.applied_per_leg_nm;
    tune_com_ff_enable = 0;
    step(c, 15);
    assert(chassis_feedforward.applied_per_leg_nm > 0 && chassis_feedforward.applied_per_leg_nm < applied);
    tune_com_ff_moment = NAN;
    step(c, 15);
    assert(chassis_tuning_status.rejected_mask == TUNING_COM && chassis_feedforward.applied_per_leg_nm == 0);
    tune_com_ff_moment = saved_moment;

    chassis_step(c, .004f, 15, 0u);
    assert(c->reference.yaw_owner == REF_MOTION && c->reference.yaw_rate_owner == REF_LINK_HOLD);
    assert(c->reference.speed_owner == REF_LINK_HOLD && !c->chassis_posture_info.foot_speed_set);
    c->command.chassis_mode = CHASSIS_MODE_OFF;
    step(c, 15);
    assert_zero();
    c->command.chassis_mode = CHASSIS_MOVE_ON;
    step(c, 15);
    assert(c->mode.chassis_mode == DISABLE_CHASSIS && (c->arm_blockers & 4u));
    assert_zero();
    confirm_off(c);
    c->command.chassis_mode = CHASSIS_MOVE_ON;
    for (unsigned i = 0; i < 260; ++i)
    {
        step(c, 13);
        if (!i)
            assert(chassis_recovery_stage() == REC_SYNC);
        new_samples();
        assert_zero();
    }
    assert(chassis_recovery_stage() == REC_WAIT);
}

/* Same-side start. Replay the observed overshoot, then perturb both legs during takeover. */
static void test_recovery_handoff(void)
{
    chassis_move_t *c = &chassis_move;
    chassis_step_init(c);
    chassis_posture_info_t *p = &c->chassis_posture_info;
    *p = (chassis_posture_info_t){0};
    chassis_leg_posture_t *l = &p->chassis_posture_L, *r = &p->chassis_posture_R;
    l->leg_length = .402f;
    r->leg_length = .379f;
    l->leg_angle = l->leg_angle_local = 1.422f;
    r->leg_angle = 1.449f;
    r->leg_angle_local = -r->leg_angle;
    confirm_off(c);
    c->command.high_set = .19f;
    c->command.chassis_mode = CHASSIS_MOVE_ON;
    step(c, 15);
    new_samples();
    step(c, 15);
    assert(chassis_recovery_stage() == REC_RETRACT);
    for (int i = 0; i < 200; ++i)
    {
        l->leg_length = c->reference.left_m;
        r->leg_length = c->reference.right_m;
        step(c, 15);
    }
    r->leg_length = .214f;
    for (int i = 0; i < 40; ++i)
    {
        l->leg_length = .219f - .002f * i;
        l->leg_dlength_jacobian = -.5f;
        step(c, 15);
        assert(chassis_recovery_stage() == REC_RETRACT);
    }
    l->leg_length = .139f;
    l->leg_dlength_jacobian = 0;
    for (int i = 0; i < 40; ++i)
    {
        step(c, 15);
        assert(chassis_recovery_stage() == REC_RETRACT);
        assert(c->torque_info.joint_stand_torque_L == 0.0f);
    }
    l->leg_length = r->leg_length = .19f;
    r->leg_dlength_jacobian = .3f;
    for (int i = 0; i < 40; ++i)
    {
        step(c, 15);
        assert(chassis_recovery_stage() == REC_RETRACT);
    }
    r->leg_dlength_jacobian = 0;
    for (int i = 0; i < 37; ++i)
    {
        step(c, 15);
        assert(chassis_recovery_stage() == REC_RETRACT);
    }
    step(c, 15);
    assert(chassis_recovery_stage() == REC_BLEND);
    const float integral = c->controllers.left_length.Iout;
    l->leg_length = .23f;
    l->leg_angle = l->leg_angle_local = 1.60f;
    r->leg_angle = 1.60f;
    r->leg_angle_local = -r->leg_angle;
    l->leg_gyro_local = 1.f;
    r->leg_gyro_local = -1.f;
    step(c, 15);
    assert(fabsf(c->controllers.left_length.Iout - (integral - .04f * c->controllers.left_length.Ki)) < 1e-5f);
    assert(c->torque_info.joint_stand_torque_L < -10.f);
    assert(c->torque_info.joint_balancing_torque_L < -1.f && c->torque_info.joint_balancing_torque_R < -1.f);
    l->leg_angle = l->leg_angle_local = 2.258f;
    step(c, 15);
    assert(chassis_recovery_stage() == REC_WAIT);
    assert_zero();
    /* Retry with an already short right leg. Its own endpoint must remain reachable. */
    l->leg_angle = l->leg_angle_local = 1.432f;
    r->leg_angle = 1.237f;
    r->leg_angle_local = -r->leg_angle;
    l->leg_gyro_local = r->leg_gyro_local = 0;
    l->leg_length = .383f;
    r->leg_length = .128f;
    c->command.recovery_flag = 1;
    step(c, 15);
    step(c, 15);
    for (int i = 0; i < 250 && chassis_recovery_stage() == REC_RETRACT; ++i)
    {
        l->leg_length = c->reference.left_m;
        assert(fabsf(c->reference.right_m - .128f) < 1e-6f);
        step(c, 15);
    }
    assert(chassis_recovery_stage() == REC_BLEND);
    p->roll_angle = .71f;
    step(c, 15);
    assert(chassis_recovery_stage() == REC_WAIT);
    p->roll_angle = 0;
    step(c, 15);
    assert(chassis_recovery_stage() == REC_WAIT);
    assert_zero();
    puts("PASS same-side overshoot, live mirrored feedback, single PID update and split-leg stop");
}

static void test_tuning(void)
{
    const chassis_parameters_t *params = chassis_tuning_sample();
    const chassis_parameters_t defaults = *params;
    assert(chassis_tuning_status.rejected_mask == 0 && isnan(params->balance.leg_ground_rad));

    /* 采样后修改调试变量，本拍仍使用先前的值。 */
    tune_follow_kp = .25f;
    assert(params->motion.follow_kp == defaults.motion.follow_kp);
    params = chassis_tuning_sample();
    assert(params->motion.follow_kp == .25f);

    tune_follow_kp = .75f;
    tune_follow_accel = NAN;
    tune_roll_ki = -1.0f;
    tune_gimbal_forward_deg = 181.0f;
    tune_balance_pitch_rad = INFINITY;
    tune_lqr_cross_leg_scale = 1.2f;
    tune_com_ff_enable = 2;
    Plimit = NAN;
    jump_stand_PD_L[0] = 1.0f;
    jump_stand_PD_R[1] = NAN;
    params = chassis_tuning_sample();
    assert(chassis_tuning_status.rejected_mask == 0xffu && chassis_tuning_status.rejected_cycles == 1u);
    assert(params->motion.follow_kp == .25f &&
           params->motion.translation_scale == defaults.motion.translation_scale);
    assert(params->balance.roll_ki == defaults.balance.roll_ki && params->balance.cross_leg_scale == 0.0f);
    assert(!params->balance.com_enabled && params->jump.extend_left.kp == defaults.jump.extend_left.kp);

    tune_follow_kp = defaults.motion.follow_kp;
    tune_follow_accel = defaults.motion.accel_rad_s2;
    tune_roll_ki = defaults.balance.roll_ki;
    tune_gimbal_forward_deg = defaults.motion.forward_deg;
    tune_balance_pitch_rad = defaults.balance.pitch_rad;
    tune_lqr_cross_leg_scale = defaults.balance.cross_leg_scale;
    tune_com_ff_enable = defaults.balance.com_enabled;
    Plimit = defaults.motion.translation_scale;
    jump_stand_PD_L[0] = defaults.jump.extend_left.kp;
    jump_stand_PD_R[1] = defaults.jump.extend_right.kd;
    chassis_tuning_sample();
    assert(chassis_tuning_status.rejected_mask == 0 && chassis_tuning_status.rejected_cycles == 1u);
}

static void test_jump_stages(void)
{
    chassis_move_t c = {0};
    c.command.chassis_mode = CHASSIS_MOVE_ON;
    c.command.jump_flag = 1;
    c.mode.chassis_mode = ENABLE_CHASSIS;
    c.mode.chassis_balancing_mode = BALANCING_READY;
    c.mode.sport_mode = NORMAL_MOVING_MODE;
    chassis_mode_update(&c.mode, &c.flag_info, &c.command, &c.chassis_posture_info, 1);
    assert(c.mode.jumping_stage == READY_TO_JUMP);
    c.command.jump_flag = 0;
    chassis_mode_update(&c.mode, &c.flag_info, &c.command, &c.chassis_posture_info, 2);
    assert(c.mode.jumping_stage == PREPARING_STAND_JUMPING);
    chassis_mode_set_targets(&c.mode, .12f, &c.reference);
    assert(c.reference.angle_owner == REF_JUMP && c.reference.length_owner == REF_JUMP);
    assert(c.reference.left_rad == .12f && c.reference.right_rad == .12f);
    chassis_mode_update(&c.mode, &c.flag_info, &c.command, &c.chassis_posture_info, 3);
    assert(c.mode.jumping_stage == EXTENDING_LEGS);
    c.chassis_posture_info.chassis_posture_L.leg_length = .34f;
    c.chassis_posture_info.chassis_posture_R.leg_length = .34f;
    chassis_mode_update(&c.mode, &c.flag_info, &c.command, &c.chassis_posture_info, 53);
    assert(c.mode.jumping_stage == EXTENDING_LEGS);
    chassis_mode_update(&c.mode, &c.flag_info, &c.command, &c.chassis_posture_info, 54);
    assert(c.mode.jumping_stage == CONSTACTING_LEGS_2);
    /* 未缩到位时等待超时，落地计时仍从收腿开始算。 */
    chassis_mode_update(&c.mode, &c.flag_info, &c.command, &c.chassis_posture_info, 354);
    assert(c.mode.jumping_stage == CONSTACTING_LEGS_2);
    chassis_mode_update(&c.mode, &c.flag_info, &c.command, &c.chassis_posture_info, 355);
    assert(c.mode.jumping_stage == PREPARING_LANDING);
    c.flag_info.suspend_flag_L = c.flag_info.suspend_flag_R = ON_GROUND;
    chassis_mode_update(&c.mode, &c.flag_info, &c.command, &c.chassis_posture_info, 554);
    assert(c.mode.jumping_stage == PREPARING_LANDING);
    chassis_mode_update(&c.mode, &c.flag_info, &c.command, &c.chassis_posture_info, 555);
    assert(c.mode.jumping_stage == FINISHED);
}

static void test_contact(void)
{
    chassis_contact_t timers = {0};
    chassis_posture_info_t posture = {0};
    torque_info_t torque = {0};
    flag_info_t flags = {0};
    posture.chassis_posture_L.leg_length = posture.chassis_posture_R.leg_length = .24f;
    torque.joint_vertical_torque_L = -20.0f;
    torque.joint_vertical_torque_R = 20.0f;
    chassis_contact_update(&timers, &posture, &torque, &flags, FINISHED, 1);
    chassis_contact_update(&timers, &posture, &torque, &flags, FINISHED, 20);
    assert(flags.suspend_flag_L == ON_GROUND);
    chassis_contact_update(&timers, &posture, &torque, &flags, FINISHED, 21);
    assert(flags.suspend_flag_L == OFF_GROUND && flags.suspend_flag_R == ON_GROUND);
    chassis_contact_update(&timers, &posture, &torque, &flags, EXTENDING_LEGS, 22);
    assert(flags.suspend_flag_L == ON_GROUND && timers.left_off_ms == 0);
}

static void test_step_reset(void)
{
    /* 在已有状态上复位两次。保留采集数据及外设指针，不继承控制历史。 */
    chassis_move_t *c = &chassis_move;
    const float measured = c->chassis_posture_info.chassis_posture_L.leg_length;
    const float saved_limit = Plimit;
    const float angles[] = {0.f, 0.f, 0.f};
    c->chassis_INS_angle = angles;
    c->controllers.left_length.Iout = 7.f;
    c->joint_motor_1.torque_out = 1.f;
    c->joint_motor_2.velocity_native = 1;
    chassis_position.locked = 1;
    chassis_follow.initialized = 1;
    chassis_collision.events = 9;
    chassis_tuning_status.rejected_cycles = 1;
    for (int i = 0; i < 2; ++i)
    {
        chassis_step_init(c);
        assert(c->mode.chassis_mode == DISABLE_CHASSIS && chassis_recovery_stage() == REC_IDLE);
        assert(chassis_climb_get_state() == CLIMB_IDLE && !chassis_collision.events);
        assert(!chassis_follow.initialized && !chassis_position.locked);
        assert(!c->controllers.left_length.Iout && !c->joint_motor_1.torque_out);
        assert(!c->joint_motor_2.velocity_native && c->joint_motor_2.motor_mode == MOTOR_NO_FORCE);
        assert(!c->reference.speed_m_s && !chassis_tuning_status.rejected_cycles);
        assert(c->chassis_INS_angle == angles &&
               c->chassis_posture_info.chassis_posture_L.leg_length == measured);
        assert(Plimit == saved_limit);
    }
    c->chassis_INS_angle = NULL;
    puts("PASS repeatable control reset, borrowed sensors and live tuning preserved");
}

int main(int argc, char **argv)
{
    test_tuning();
    test_contact();
    test_jump_stages();
    puts("PASS parameter snapshots, eight rejection groups, independent contact timers, jump stage timing");
    test_link();
    test_timing();
    test_position();
    assert(argc == 2);
    test_startup(argv[1]);
    test_recovery_handoff();
    test_fallen_swing();
    test_fallen_stops();
    test_interlock();
    test_step_reset();
    puts("PASS link, period, position, grouped TX, staggered ACK, retry, sync, retract, blend, timeout");
}
