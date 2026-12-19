#ifndef CHASSIS_CONFIG_H
#define CHASSIS_CONFIG_H

/* 板上由 CMake 选择车型。普通主机编译默认使用现车配置。 */
#ifndef CHASSIS_PROFILE_HEADER
#define CHASSIS_PROFILE_HEADER "profiles/balance_04.h"
#endif
#include CHASSIS_PROFILE_HEADER
#ifndef CHASSIS_PROFILE_NAME
#error "A chassis profile must define CHASSIS_PROFILE_NAME"
#endif

/* 公共默认参数。复位会恢复默认，在线 RAM 写入不会修改源码。
 * tune_* 保持为独立标量，便于调试器按 ELF/DWARF 名称安全读写。 */
/* 平衡俯仰参考初值，单位 rad。 */
#define BALANCE_PITCH_DEFAULT_RAD 0.0f
#define CHASSIS_DEFAULT_MOVE_SCALE 1.0f
#define CHASSIS_DEFAULT_TRANSLATION_SCALE 1.0f
#define CHASSIS_DEFAULT_YAW_SCALE 1.0f
#define CHASSIS_DEFAULT_CROSS_LEG_SCALE 1.0f
#define CHASSIS_DEFAULT_COM_FF_ENABLE 0u
#define CHASSIS_DEFAULT_COM_MOMENT_KG_M 0.0f

#define BALANCE_LEG_GROUND_DEFAULT_RAD 0.2002f /* 无有效测量时的初始参考。 */
#define BALANCE_PITCH_LIMIT_RAD 0.15f
#define BALANCE_LEG_GROUND_LIMIT_RAD 0.31f /* 标定表最大参考为 0.302 rad。 */
#define BALANCE_LEG_LOCAL_LIMIT_RAD 0.31f
#define BALANCE_BIAS_SLEW_RAD_S 0.01f
#define BALANCE_LEG_GROUND_SLEW_RAD_S 0.5f
#define BALANCE_LEG_LENGTH_FILTER_TAU_S 0.04f
#define COM_FF_MAX_MOMENT_KG_M 0.10f
#define COM_FF_MAX_LEG_TORQUE_NM 0.50f
#define COM_FF_SLEW_NM_S 0.50f

/* 启动等待和循环尾延时均传给 vTaskDelay，单位为 tick。 */
#define CHASSIS_TASK_INIT_MS 357
#define CHASSIS_DRIVE_STARTUP_MS 3000u
#define CHASSIS_DRIVE_INIT_GAP_MS 2u
#define CHASSIS_CONTROL_TIME_MS 2
#define CHASSIS_COMMAND_TIMEOUT_MS 100u
#define CHASSIS_JOINT_FRESH_MS 20u
#define CHASSIS_SENSOR_FRESH_MS 20u
#define CHASSIS_ARM_NEUTRAL_S 0.15f
#define CHASSIS_ARM_MAX_GYRO_RAD_S 0.35f
#define CHASSIS_ARM_MAX_WHEEL_M_S 0.12f
#define CHASSIS_PERIOD_BUDGET_US 5000u /* 统计阈值，不控制调度。 */

/* 跟随模式的旋转输入死区。 */
#define CHASSIS_RC_WZ_DEADLINE 0.5f

/* 角度换算，单位 rad。 */
#define PI2 6.28318530717959f
#define PI 3.14159265358979f
#define PI_2 1.57079632679489f

#endif
