#ifndef CHASSIS_CLIMB_H
#define CHASSIS_CLIMB_H

#include "chassis_behavior.h"
#include "chassis_reference.h"

typedef enum
{
    CLIMB_IDLE = 0,      // 正常控制，等待云台攀爬指令
    CLIMB_READY,         // 检查底盘状态是否允许攀爬
    CLIMB_EXTEND,        // 自动升腿
    CLIMB_APPROACH,      // 等待操作手主动向前，检测台阶立面
    CLIMB_PULL_UP = 6,   // 撞阶确认后立即停车收腿；保留编号，便于对照历史波形
    CLIMB_WHEEL_CONFIRM, // 旧状态编号保留；正常流程收腿到位后直接起立
    CLIMB_STAND_UP,      // 轮子上台阶后重新伸腿到正常站立高度
    CLIMB_FINISHED,      // 攀爬完成，稳定后自动复位
    CLIMB_ABORT,         // 严重异常时保持，稳定后平滑退出
    CLIMB_RETURN_NORMAL  // 超时/再次按 F 后平滑交回普通高度控制
} climb_state_e;

/*
 * 必须放在 chassis_motion_update() 之后、
 * chassis_reference_commit() 之前调用。
 */
void chassis_climb_reset(void);
void chassis_climb_update(const chassis_behavior_input_t *input, chassis_reference_t *ref);

/* 方便调试器或者上位机查看当前状态。 */
climb_state_e chassis_climb_get_state(void);

/* 准备、伸腿和返回阶段允许锁位，移动指令仍可释放停车点。 */
uint8_t chassis_climb_allows_position_hold(void);

/* 收腿/等待轮子落地时，只允许腿长控制；由控制模块执行输出策略。 */
uint8_t chassis_climb_is_length_only(void);

#endif
