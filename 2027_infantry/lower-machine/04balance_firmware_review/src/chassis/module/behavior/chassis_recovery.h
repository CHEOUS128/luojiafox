#ifndef CHASSIS_RECOVERY_H
#define CHASSIS_RECOVERY_H

#include "chassis_io.h"

typedef enum
{
    REC_IDLE,    /* 正常控制 */
    REC_WAIT,    /* 倒地/动作超时，卸力等待恢复键 */
    REC_SWING,   /* 普通起立用驱动器速度环，倒地自救用 MIT 摆腿扶正 */
    REC_RETRACT, /* 保持后摆角缩腿，双腿在各自终点稳定后交接 */
    REC_BLEND,   /* 从缩腿控制平滑交给 LQR，同时腿角回站立参考 */
    REC_SYNC     /* 等待四路 MIT 就绪，保留已有状态编号。 */
} chassis_recovery_stage_e;
chassis_recovery_stage_e chassis_recovery_stage(void);

/* 借用本拍数据。平衡参考取自上一拍，不向控制器回查。 */
typedef struct
{
    const chassis_posture_info_t *posture;
    const chassis_command_t *command;
    float previous_balance_rad;
    uint8_t startup_inhibited, motion_requested, joints_fresh;
    chassis_mode_state_t *mode;
    chassis_reference_t *reference;
    chassis_pid_bank_t *pid;
    torque_info_t *torque;
    chassis_swing_t *swing;
} chassis_recovery_frame_t;

void chassis_recovery_reset(void);

/* 先规划恢复目标，常规控制计算后再混合输出，最后统一执行一次映射。 */
void chassis_recovery_update(const chassis_recovery_frame_t *frame, float dt_s, uint8_t mit_ready_mask);
void chassis_recovery_apply(const chassis_recovery_frame_t *frame);
uint8_t chassis_recovery_is_active(void);
float chassis_recovery_balance_scale(void);
float chassis_recovery_joint_torque_limit(void);

#endif
