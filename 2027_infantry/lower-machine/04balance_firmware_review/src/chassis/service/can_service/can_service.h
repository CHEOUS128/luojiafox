#ifndef CAN_SERVICE_H
#define CAN_SERVICE_H

#include "firmware_types.h"
#include "detect_task.h"
#include "motor_protocol.h"
#include "super_power_protocol.h"

#define CHASSIS_CAN hcan1
#define REFEREE_CAN hcan2
#define DM_CAN hcan1
/* -----------------------dji_func------------------------ */
extern void CAN_cmd_chassis_reset_ID(void);
extern void CAN_cmd_chassis(int16_t motor1, int16_t motor2, int16_t motor3, int16_t motor4);
extern void CAN_cmd_gimbal(int16_t motor1, int16_t motor2, int16_t motor3, int16_t motor4);
extern void CAN_cmd_referee_data(uint8_t color);
extern void CAN_INIT_STATUS(uint8_t status);
/* -----------------------HT_func------------------------- */
void CAN_HT_CMD( uint8_t id, fp32 f_t );
void CAN_CMD_HT_Enable(uint8_t id, uint8_t unterleib_motor_send_data[8] );
void Joint_Motor_to_Init_Pos();
void HT_Motor_zero_set(void);
void Motor_Zero_CMD_Send(void);
/* -----------------------LK_func------------------------ */
extern void CAN_read_lkmotor_state(void);
extern void CAN_LK_START_control(uint16_t id);
extern void CAN_LK_CLOSE_control(uint16_t id);
extern void CAN_LK_POSITION_Control(int32_t angleControl);
extern void CAN_LK_SPEED_Control(int16_t iqControl,int32_t speedControl);
extern void CAN_LK_Torque_Control(uint16_t id,int16_t iqControl);
void CAN_LK_Boradcast_Control(int16_t iqControl_1,int16_t iqControl_2,int16_t iqControl_3,int16_t iqControl_4);
/* 计数仅表示 HAL 接收入队请求的结果，不代表驱动器已执行。 */
typedef struct
{
    uint32_t tx_rejected[2], last_rejected_id[2], malformed_joint_frames;
    uint32_t joint_sequence[4], joint_rx_ms[4], joint_rejected[4];
} chassis_can_stats_t;
extern volatile chassis_can_stats_t chassis_can_stats;
void CAN_joint_snapshot(dm_motor_measure_t out[4], uint32_t sequence[4], uint32_t received_ms[4]);
/* 返回 1 表示进入 CAN 发送邮箱；失败时由调用者决定下一拍动作。 */
uint8_t CAN_clear_dm_error(void);
uint8_t CAN_dm_enable(uint16_t motor_ID);
extern void CAN_dm_disable(uint16_t motor_ID);
uint8_t speed_ctrl(float vel,uint16_t motor_ID);
enum { DM_CONTROL_MIT = 1, DM_CONTROL_SPEED = 3 };
uint8_t CAN_dm_control_mode(uint16_t motor_ID);
uint8_t CAN_dm_control_mode_pending(uint16_t motor_ID);
void CAN_dm_request_control_mode(uint16_t motor_ID, uint8_t mode);
extern void pos_sped_ctrl(float p_des,float v_limit,uint16_t motor_ID);
uint8_t MIT_CtrlMotor(float _pos, float _vel,float _KP, float _KD, float _torq,uint16_t motor_ID);
extern void CAN_dm_save_0_point(uint16_t motor_ID);
/* -----------------------Setpower------------------------ */
extern void CAN_SuperPower_Control(super_power_t super_power_data);

/*------------------函数指针返回电机数据地址--------------------*/
extern const motor_measure_t *get_yaw_gimbal_motor_measure_point(void);
extern const motor_measure_t *get_pitch_gimbal_motor_measure_point(void);
extern const motor_measure_t *get_trigger_motor_measure_point(void);
motor_measure_t *get_chassis_motor_measure_point(uint8_t i);
HTmotor_measure_t *get_HT_motor_measure_point(uint8_t i);
lkmotor_measure_t *get_LK_motor_measure_point(uint8_t i);
dm_motor_measure_t *get_DM_motor_measure_point(uint8_t i);


float get_wheel_velocity_point(uint8_t index);
#endif
