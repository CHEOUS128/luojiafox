#ifndef CHASSIS_CLIMB_CONFIG_H
#define CHASSIS_CLIMB_CONFIG_H

/* 攀爬的编译期参数。 */
/* -------------------------- 腿长参数 -------------------------- */

#define CLIMB_DEFAULT_LENGTH_M 0.19f
#define CLIMB_HIGH_LENGTH_M 0.40f
#define CLIMB_PULL_LENGTH_M 0.14f
#define CLIMB_LENGTH_ERROR_M 0.08f
#define CLIMB_EXTEND_LENGTH_ERROR_M 0.040f

/* -------------------------- 速度参数 -------------------------- */

/* 攀爬阶段限制操作手的最大前进速度 */
#define CLIMB_APPROACH_SPEED_MAX 1.5f

/* -------------------------- 姿态参数 -------------------------- */

#define CLIMB_READY_PITCH_RAD 0.20f
#define CLIMB_READY_ROLL_RAD 0.10f

/* 向前接近时，机身正向俯仰超过门限并持续确认，才判定撞阶。 */
#define CLIMB_HIT_PITCH_RAD 0.22f

#define CLIMB_ABORT_PITCH_RAD 0.55f
#define CLIMB_ABORT_ROLL_RAD 0.30f

#define CLIMB_PITCH_GYRO_STABLE 0.5f

/* -------------------------- 时间参数 -------------------------- */

#define CLIMB_READY_STABLE_MS 20u
#define CLIMB_READY_TIMEOUT_MS 8000u

#define CLIMB_EXTEND_TIME_MS 900u
#define CLIMB_EXTEND_STABLE_MS 100u
#define CLIMB_EXTEND_TIMEOUT_MS 10000u

#define CLIMB_HIT_CONFIRM_MS 100u

#define CLIMB_PULL_TIME_MS 300u
#define CLIMB_PULL_STABLE_MS 10u
#define CLIMB_PULL_TIMEOUT_MS 5000u

#define CLIMB_STAND_TIME_MS 500u
#define CLIMB_STAND_STABLE_MS 200u
#define CLIMB_STAND_TIMEOUT_MS 6000u

#define CLIMB_FINISHED_STABLE_MS 200u
#define CLIMB_ABORT_RESET_MS 300u
#define CLIMB_RETURN_TIME_MS 1500u

#endif
