#include "motor_cmd.h"
#include "chassis_types.h"
#include "can_service.h"
#include "cmsis_os.h"
#include "chassis_observer.h"

typedef struct
{
    uint8_t transition[4];
    uint8_t clear_pending, enable_mask, await_feedback;
    uint32_t enable_sequence[4];
} joint_switch_t;

static joint_switch_t drive;

/* 上电依次选定关节模式并使能，沿用原来的等待时序。 */
void chassis_motor_init(void)
{
    drive = (joint_switch_t){0};
    vTaskDelay(CHASSIS_DRIVE_STARTUP_MS);
    for (uint8_t id = 1; id <= 4; ++id)
    {
        /* 上电先选择 MIT，摆腿时由发送模块成组切换。 */
        CAN_dm_request_control_mode(id, DM_CONTROL_MIT);
        vTaskDelay(CHASSIS_DRIVE_INIT_GAP_MS);
        CAN_dm_enable(id);
        vTaskDelay(CHASSIS_DRIVE_INIT_GAP_MS);
    }
}

/* 先读完四路状态。同一轮内即使收到后两路 ACK，也只能在下一周期统一放行。 */
static uint8_t mode_ready_mask(uint8_t mode)
{
    uint8_t mask = 0u;
    if (drive.clear_pending)
        return 0u;
    for (unsigned i = 0; i < 4; ++i)
    {
        const uint8_t bit = 1u << i;
        if (chassis_joint_status.sequence[i] != drive.enable_sequence[i])
            drive.await_feedback &= (uint8_t)~bit;
        if (CAN_dm_control_mode(i + 1u) == mode && !CAN_dm_control_mode_pending(i + 1u) &&
            !drive.transition[i] && !(drive.enable_mask & bit) && !(drive.await_feedback & bit))
            mask |= bit;
    }
    return mask;
}

uint8_t chassis_motor_mit_ready_mask(uint8_t fresh_mask)
{
    return mode_ready_mask(DM_CONTROL_MIT) & fresh_mask;
}

static void send_joint(const joint_motor_t *motor, uint16_t id, uint8_t all_ready)
{
    const unsigned i = id - 1u;
    const uint8_t bit = 1u << i;
    const uint8_t mode = CAN_dm_control_mode(id);
    const uint8_t force_enabled = motor->motor_mode == MOTOR_FORCE;
    const uint8_t target = force_enabled && motor->velocity_native ? DM_CONTROL_SPEED : DM_CONTROL_MIT;
    if (mode != target || CAN_dm_control_mode_pending(id))
    {
        /* 一次只提交一帧。停车帧入队失败时保留本阶段，下拍重试。 */
        if (drive.transition[i] != target)
        {
            const uint8_t stopped =
                mode == DM_CONTROL_SPEED ? speed_ctrl(0.0f, id) : MIT_CtrlMotor(0, 0, 0, 0, 0, id);
            if (stopped)
                drive.transition[i] = target;
        }
        else
            CAN_dm_request_control_mode(id, target);
        return;
    }
    if (drive.transition[i] || (drive.enable_mask & bit))
    {
        if (drive.clear_pending)
            return;
        if (CAN_dm_enable(id + (mode == DM_CONTROL_SPEED ? 0x200u : 0u)))
        {
            drive.transition[i] = 0u;
            drive.enable_mask &= (uint8_t)~bit;
            drive.enable_sequence[i] = chassis_can_stats.joint_sequence[i];
            drive.await_feedback |= bit;
        }
        return;
    }
    if (mode == DM_CONTROL_SPEED)
        speed_ctrl(force_enabled && all_ready ? motor->velocity_set : 0.0f, id);
    else
        MIT_CtrlMotor(0.0f, 0.0f, 0.0f, 0.0f, force_enabled && all_ready ? motor->torque_out : 0.0f, id);
}

void chassis_motor_send(chassis_move_t *chassis)
{
    /* 发送关节 1/3 -> 等待 1 tick -> 关节 2/4 -> 轮毂，保持原顺序。 */
    if (chassis->foot_motor_R.motor_mode != MOTOR_FORCE)
        chassis->foot_motor_R.torque_out = 0.0f;
    if (chassis->foot_motor_L.motor_mode != MOTOR_FORCE)
        chassis->foot_motor_L.torque_out = 0.0f;

    /* 使能沿只额外提交一次清错。四个使能帧复用原有的两组发送时隙。 */
    if (chassis->mode.chassis_mode != ENABLE_CHASSIS)
    {
        drive.enable_mask = 0u;
        drive.clear_pending = 0u;
    }
    else if (chassis->mode.last_chassis_mode != ENABLE_CHASSIS)
    {
        drive.clear_pending = 1u;
        drive.enable_mask = 0x0fu;
    }
    if (drive.clear_pending && CAN_clear_dm_error())
        drive.clear_pending = 0u;
    const uint8_t target = chassis->swing_velocity_active ? DM_CONTROL_SPEED : DM_CONTROL_MIT;
    const uint8_t all_ready = mode_ready_mask(target) == 0x0fu;
    /* 实车依赖此分组及 1 tick 间隔；不在切换或错误路径跳过等待。 */
    send_joint(&chassis->joint_motor_1, 0x01, all_ready);
    send_joint(&chassis->joint_motor_3, 0x03, all_ready);
    vTaskDelay(1);
    send_joint(&chassis->joint_motor_2, 0x02, all_ready);
    send_joint(&chassis->joint_motor_4, 0x04, all_ready);

    const int16_t cmd_L = !all_ready ? 0
                                     : (int16_t)fp32_constrain(((-1.0f) * chassis->foot_motor_L.torque_out *
                                                                CHASSIS_WHEEL_CURRENT_PER_NM),
                                                               -16384.0f, 16384.0f);

    const int16_t cmd_R = !all_ready ? 0
                                     : (int16_t)fp32_constrain(((-1.0f) * chassis->foot_motor_R.torque_out *
                                                                CHASSIS_WHEEL_CURRENT_PER_NM),
                                                               -16384.0f, 16384.0f);
    CAN_cmd_chassis(cmd_L, cmd_R, 0, 0);
}
