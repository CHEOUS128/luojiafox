/* 独立行为回放。每拍重新填入普通目标，检查覆盖时机和返回交接。 */
#include "chassis_climb.h"
#include "chassis_collision.h"
#include "chassis_motion.h"
#include "chassis_recovery.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static chassis_command_t command;
static chassis_posture_info_t posture;
static chassis_mode_state_t mode = {.chassis_mode = ENABLE_CHASSIS,
                                    .chassis_balancing_mode = BALANCING_READY,
                                    .sport_mode = NORMAL_MOVING_MODE};
static chassis_odometry_t odom = {.sample_valid = 1u, .fusion_valid = 1u};
static chassis_behavior_input_t input = {.mode = &mode,
                                         .command = &command,
                                         .posture = &posture,
                                         .odometry = &odom,
                                         .both_ground = 1u,
                                         .balancing = 1u,
                                         .dt_s = .004f};

static chassis_reference_t climb_sample(uint32_t ms, float length_m, float pitch_rad, uint8_t pressed,
                                        climb_state_e expected)
{
    chassis_reference_t ref = {
        .height_m = .24f, .left_m = .23f, .right_m = .25f, .speed_m_s = .3f, .lock = 1u, .lock_state = 1u};
    input.now_ms = ms;
    command.climb_flag = pressed;
    posture.chassis_posture_L.leg_length = posture.chassis_posture_R.leg_length = length_m;
    posture.pitch_angle = pitch_rad;
    chassis_climb_update(&input, &ref);
    assert(chassis_climb_get_state() == expected);
    return ref;
}

static void test_climb(void)
{
    /* 上电长按不触发。 */
    climb_sample(1, .24f, 0, 1, CLIMB_IDLE);
    climb_sample(2, .24f, 0, 0, CLIMB_IDLE);
    climb_sample(10, .24f, 0, 1, CLIMB_READY);
    climb_sample(11, .24f, 0, 0, CLIMB_READY);
    climb_sample(31, .24f, 0, 0, CLIMB_EXTEND);
    climb_sample(931, .40f, 0, 0, CLIMB_EXTEND);
    climb_sample(1031, .40f, 0, 0, CLIMB_APPROACH);
    climb_sample(1032, .39f, .24f, 0, CLIMB_APPROACH);
    chassis_reference_t ref = climb_sample(1132, .39f, .24f, 0, CLIMB_PULL_UP);
    assert(ref.position_owner == REF_CLIMB && ref.lock_owner == REF_CLIMB && ref.hold_owner == REF_MOTION);
    assert(ref.speed_m_s == 0 && ref.left_m == .39f && !ref.lock && chassis_climb_is_length_only());
    climb_sample(1422, .14f, 0, 0, CLIMB_PULL_UP);
    climb_sample(1432, .14f, 0, 0, CLIMB_STAND_UP);
    climb_sample(1932, .24f, 0, 0, CLIMB_STAND_UP);
    climb_sample(2132, .24f, 0, 0, CLIMB_FINISHED);
    climb_sample(2133, .24f, 0, 0, CLIMB_FINISHED);
    climb_sample(2333, .24f, 0, 0, CLIMB_RETURN_NORMAL);
    ref = climb_sample(3833, .24f, 0, 0, CLIMB_IDLE);
    assert(fabsf(ref.left_m - .23f) < 1e-6f && fabsf(ref.right_m - .25f) < 1e-6f);

    /* 观测异常进入保持。持续按键不能触发下一轮。 */
    climb_sample(4000, .24f, 0, 1, CLIMB_READY);
    ref = climb_sample(4001, NAN, 0, 1, CLIMB_ABORT);
    assert(ref.left_m == .24f && ref.right_m == .24f && ref.speed_m_s == 0);
    climb_sample(4002, .24f, 0, 1, CLIMB_ABORT);
    climb_sample(4302, .24f, 0, 1, CLIMB_RETURN_NORMAL);
    climb_sample(5802, .24f, 0, 1, CLIMB_IDLE);
    climb_sample(5803, .24f, 0, 1, CLIMB_IDLE);
    climb_sample(5804, .24f, 0, 0, CLIMB_IDLE);
    climb_sample(5805, .24f, 0, 1, CLIMB_READY);
    climb_sample(5806, .24f, 0, 0, CLIMB_READY);
    ref = climb_sample(5807, .24f, 0, 1, CLIMB_RETURN_NORMAL);
    assert(ref.left_m == .23f && ref.right_m == .25f);
    climb_sample(7307, .24f, 0, 0, CLIMB_IDLE);
}

static void test_collision(void)
{
    chassis_collision_t state = {0};
    chassis_reference_t ref = {0};
    command = (chassis_command_t){0};
    for (int i = 0; i < 80; ++i)
        chassis_collision_update(&state, &input, &ref);

    odom.forward_accel_m_s2 = -6.0f;
    chassis_collision_update(&state, &input, &ref);
    assert(state.state == COLLISION_IDLE);
    chassis_collision_update(&state, &input, &ref);
    assert(state.state == COLLISION_RETREAT && state.events == 1 && ref.speed_m_s < 0);
    assert(ref.speed_owner == REF_COLLISION && !ref.lock);
    assert(ref.position_owner == REF_COLLISION && ref.lock_owner == REF_COLLISION);
    odom.fusion_valid = 0;
    chassis_collision_update(&state, &input, &ref);
    assert(state.state == COLLISION_HOLD && ref.speed_m_s == 0);
    odom.fusion_valid = 1;
    odom.forward_accel_m_s2 = 0;
    for (int i = 0; i < 51; ++i)
        chassis_collision_update(&state, &input, &ref);
    assert(state.state == COLLISION_IDLE && state.events == 1);

    /* 持续顶推先制动。满足制动条件的当拍就输出退离目标。 */
    odom.forward_accel_m_s2 = -1.6f;
    for (int i = 0; i < 110 && state.state == COLLISION_IDLE; ++i)
    {
        ref.speed_m_s = .3f;
        chassis_collision_update(&state, &input, &ref);
    }
    assert(state.state == COLLISION_BRAKE && state.events == 2);
    odom.forward_accel_m_s2 = 0;
    for (int i = 0; i < 35 && state.state == COLLISION_BRAKE; ++i)
        chassis_collision_update(&state, &input, &ref);
    assert(state.state == COLLISION_RETREAT && ref.speed_m_s < 0);
    odom.distance_m = -.21f;
    chassis_collision_update(&state, &input, &ref);
    assert(state.state == COLLISION_HOLD && ref.speed_m_s == 0);
}

static void test_motion_instances(void)
{
    chassis_follow_t follow[2] = {0};
    chassis_position_t position[2] = {0};
    chassis_collision_t collision[2] = {0};
    const chassis_motion_state_t a = {follow, position, collision};
    const chassis_motion_state_t b = {follow + 1, position + 1, collision + 1};
    chassis_reference_t ref = {0};
    const chassis_motion_params_t params = {
        .move_scale = 1, .translation_scale = 1, .yaw_scale = 1, .accel_rad_s2 = 1, .rate_limit_rad_s = 1};
    command = (chassis_command_t){.vx_set = .4f, .high_set = .25f};
    input.any_ground = input.both_ground = 1;
    posture = (chassis_posture_info_t){0};
    odom = (chassis_odometry_t){0};
    chassis_motion_update(&a, &input, &params, &ref);
    assert(follow[0].initialized && !follow[1].initialized);
    assert(ref.speed_owner == REF_MOTION && ref.length_owner == REF_MOTION);
    assert(ref.yaw_owner == REF_MOTION && ref.speed_m_s > 0);
    odom.sample_valid = odom.fusion_valid = 1;
    collision[0].state = COLLISION_HOLD;
    collision[0].heading_rad = .7f;
    chassis_motion_update(&a, &input, &params, &ref);
    assert(ref.yaw_owner == REF_COLLISION && ref.yaw_rad == .7f && ref.yaw_rate_owner == REF_MOTION);
    assert(ref.position_owner == REF_MOTION && ref.speed_owner == REF_COLLISION);
    collision[1].events = 2;
    chassis_motion_reset(&a);
    assert(!follow[0].initialized && collision[1].events == 2);
    chassis_motion_reset(&b);
    assert(!collision[1].events);
}

static void test_recovery_reset(void)
{
    chassis_mode_state_t local_mode = {.chassis_mode = ENABLE_CHASSIS,
                                       .chassis_balancing_mode = FOOT_LAUNCHING};
    chassis_reference_t ref = {0};
    chassis_pid_bank_t pid = {0};
    torque_info_t torque = {0};
    chassis_swing_t swing = {0};
    const chassis_recovery_frame_t frame = {.mode = &local_mode,
                                            .posture = &posture,
                                            .command = &command,
                                            .reference = &ref,
                                            .pid = &pid,
                                            .torque = &torque,
                                            .swing = &swing};
    chassis_recovery_reset();
    chassis_recovery_update(&frame, .004f, 0u);
    assert(chassis_recovery_stage() == REC_SYNC);
    assert(ref.position_owner == REF_RECOVERY && ref.speed_owner == REF_RECOVERY);
    chassis_recovery_reset();
    assert(chassis_recovery_stage() == REC_IDLE && !chassis_recovery_is_active());
}

int main(void)
{
    chassis_climb_reset();
    test_climb();
    test_collision();
    test_motion_instances();
    test_recovery_reset();
    puts("PASS independent motion instances");
    puts("PASS climb, abort, cancel, impact, brake, retreat and release");
}
