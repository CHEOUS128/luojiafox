#ifndef CHASSIS_CONTROL_CONFIG_H
#define CHASSIS_CONTROL_CONFIG_H

/* 左右腿分别保存腿长 PID 默认值。 */
#define LEG_L_SET_PID_KP 350.0f
#define LEG_L_SET_PID_KI 1.05f
#define LEG_L_SET_PID_KD 380.0f
#define LEG_L_SET_PID_IOUT 30.0f

#define LEG_R_SET_PID_KP 350.0f
#define LEG_R_SET_PID_KI 1.05f
#define LEG_R_SET_PID_KD 380.0f
#define LEG_R_SET_PID_IOUT 30.0f

#define LEG_SET_PID_OUT 60.0f

/* 机体横滚 PID。 */
#define ROLL_PID_KP 220.0f
#define ROLL_PID_KI 0.08f
#define ROLL_PID_KD 1.0f /* Measured-rate damping, N/(rad/s). */
#define ROLL_PID_OUT 10.0f
#define ROLL_PID_IOUT 2.5f
/* Keep Ki's original per-4ms tuning convention, integrate using measured dt.
 * D uses measured roll rate, N/(rad/s), instead of differencing the angle. */
#define ROLL_PID_NOMINAL_DT_S 0.004f

/* 轮腿控制限幅与支撑前馈。 */
#define WHEEL_MOTION_LIMIT_NM 13000.0f
#define JOINT_MOTION_LIMIT_NM 18.0f
#define WHEEL_OUTPUT_LIMIT_NM 6.3
#define LEG_SUPPORT_FEEDFORWARD_N 0.0f
#define LEG_FORWARD_TORQUE_NM (-2.5f)

#endif
