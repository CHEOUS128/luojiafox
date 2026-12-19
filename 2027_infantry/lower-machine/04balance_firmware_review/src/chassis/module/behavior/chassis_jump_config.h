#ifndef CHASSIS_JUMP_CONFIG_H
#define CHASSIS_JUMP_CONFIG_H

/* 站立跳跃。伸腿目标也是阶段切换门槛，收腿单独保留到位余量。 */
#define CHASSIS_DEFAULT_JUMP_ANGLE_RAD 0.174532f
#define CHASSIS_JUMP_EXTEND_PD {30000000.0f, 10.0f}
#define CHASSIS_JUMP_RETRACT_PD {30000000.0f, 10.0f}
#define JUMP_PREPARE_M 0.13f
#define JUMP_EXTEND_M 0.34f
#define JUMP_RETRACT_M 0.10f
#define JUMP_RETRACT_READY_M 0.11f
#define JUMP_LAND_M 0.15f
#define JUMP_EXTEND_MIN_MS 50u
#define JUMP_EXTEND_TIMEOUT_MS 500u
/* 收腿和落地均从开始收腿时计时。 */
#define JUMP_RETRACT_TIMEOUT_MS 300u
#define JUMP_LAND_MIN_MS 500u
#define JUMP_LAND_TIMEOUT_MS 2000u

#endif
