/* 只链接控制算法与通用数学库，不提供任务、行为或设备桩函数。 */
#include "chassis_control.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    chassis_pid_bank_t pid = {0};
    chassis_mode_state_t mode = {.chassis_mode = DISABLE_CHASSIS};
    chassis_swing_t swing = {0};
    chassis_output_t output = {.left_wheel_nm = 1.0f, .joint_nm = {1, 2, 3, 4}};
    chassis_posture_info_t posture = {0};
    flag_info_t flags = {0};
    torque_info_t torque = {0};
    mapping_info_t mapping = {0};
    chassis_reference_t ref = {0};
    chassis_control_frame_t frame = {.mode = &mode,
                                     .swing = &swing,
                                     .pid = &pid,
                                     .output = &output,
                                     .posture = &posture,
                                     .flags = &flags,
                                     .reference = &ref,
                                     .torque = &torque,
                                     .mapping = &mapping};
    chassis_control_init(&pid);
    chassis_control_map(&frame, .004f);
    assert(!output.velocity_mode && !output.left_wheel_nm);
    for (unsigned i = 0; i < 4; ++i)
        assert(output.joint_nm[i] == 0.0f);

    mode.chassis_mode = ENABLE_CHASSIS;
    frame.policy.block_torque = 1u;
    output.right_wheel_nm = 1.0f;
    chassis_control_map(&frame, .004f);
    assert(output.right_wheel_nm == 0.0f);
    pid.roll.Iout = 1.0f;
    pid.left_length.Iout = 1.0f;
    chassis_control_init(&pid);
    assert(!pid.roll.Iout && !pid.left_length.Iout);
    assert(chassis_control_get_leg_angle_reference() == 0.0f);
    puts("PASS controller-only link, output clearing and PID reset");
}
