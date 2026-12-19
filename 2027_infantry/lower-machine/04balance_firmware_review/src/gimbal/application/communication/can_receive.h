/**
  ****************************(C) COPYRIGHT 2019 DJI****************************
 * @file    can_receive.h
 * @brief   there is CAN interrupt function  to receive motor data,
 *             and CAN send function to send motor current to control motor.
 *             这里是CAN中断接收函数，接收电机数据,CAN发送函数发送电机电流控制电机.
 * @history
 *  Version    Date            Author          Modification
 *  V1.0.0     Dec-26-2018     RM              1. done
 *  V1.1.0     Nov-11-2019     RM              1. support hal lib
 *
  ****************************(C) COPYRIGHT 2019 DJI****************************
 */

#ifndef CAN_RECEIVE_H
#define CAN_RECEIVE_H

#include "firmware_types.h"
#include "user_lib.h"

#define CHASSIS_CAN hcan1
#define GIMBAL_CAN hcan2

/* CAN send and receive ID */
typedef enum
{
    CAN_CHASSIS_ALL_ID = 0x200,
    CAN_3508_M1_ID = 0x201,
    CAN_3508_M2_ID = 0x202,
    CAN_3508_M3_ID = 0x203,
    CAN_3508_M4_ID = 0x204,
    CAN_FRICTION_LEFT_ID = 0x207,
    CAN_FRICTION_RIGHT_ID = 0x208,
    CAN_YAW_MOTOR_ID = 0x205,
    CAN_PIT_MOTOR_ID = 0x206,
    CAN_GIMBAL_ALL_ID = 0x1FF,
    CAN_gmbial_chassis_data1 = 0x01,
    CAN_gmbial_chassis_data2 = 0x02,
    CAN_gmbial_chassis_data3 = 0x03,
    CAN_gimbal_chassis_data4 = 0x04,
    CAN_referee_data = 0x05,

} can_msg_id_e;
typedef union
{
    float float_t;
    uint8_t uint8_t[4];
} send_float_typedef;
#include "robot_link_types.h"

typedef RC_chassis_mode_e chassis_mode_e;
#define CHASSIS_MODE_ON CHASSIS_MOVE_ON

// rm motor data
typedef struct
{
    uint16_t ecd;
    int16_t speed_rpm;
    int16_t given_current;
    uint8_t temperate;
    int16_t last_ecd;
    uint32_t last_time;
    fp32 angle;
} motor_measure_t;

/**
 * @brief 发送电机控制电流(0x205,0x206,0x207,0x208)
 * @param[in] yaw: (0x205) 6020电机控制电流, 范围 [-30000,30000]
 * @param[in] pitch: (0x206) 6020电机控制电流, 范围 [-30000,30000]
 * @param[in] shoot: (0x207) 2006电机控制电流, 范围 [-10000,10000]
 * @param[in] rev: (0x208) 保留，电机控制电流
 */
extern void CAN_cmd_gimbal(int16_t yaw, int16_t pitch, int16_t shoot, int16_t rev);

/**
 * @brief 发送角速度控制瓴控电机
 * @param[in] iqControl 控制电流，数值范围围[-2048, 2048]
 * @param[in] speedControl控制角速度，对应实际转速为 0.01dps/LSB
 */

/**
 * @brief 发送ID为0x700的CAN包,它会设置3508电机进入快速设置ID
 */
extern void CAN_cmd_chassis_reset_ID(void);

/**
 * @brief 发送电机控制电流(0x201,0x202,0x203,0x204)
 * @param[in] motor1: (0x201) 3508电机控制电流, 范围 [-16384,16384]
 * @param[in] motor2: (0x202) 3508电机控制电流, 范围 [-16384,16384]
 * @param[in] motor3: (0x203) 3508电机控制电流, 范围 [-16384,16384]
 * @param[in] motor4: (0x204) 3508电机控制电流, 范围 [-16384,16384]
 */
extern void CAN_cmd_chassis(int16_t motor1, int16_t motor2, int16_t motor3, int16_t motor4);

/**
 * @brief 发送底盘速度设定值vxvy
 */

/**
 * @brief 返回yaw 6020电机数据指针
 * @retval 电机数据指针
 */
extern const motor_measure_t *get_yaw_gimbal_motor_measure_point(void);

/**
 * @brief 返回pitch 6020电机数据指针
 * @retval 电机数据指针
 */
extern const motor_measure_t *get_pitch_gimbal_motor_measure_point(void);

/**
 * @brief 返回pitch 瓴控电机数据指针
 * @retval 电机数据指针
 */

/**
 * @brief 返回左摩擦轮电机数据指针
 * @retval 电机数据指针
 */
extern const motor_measure_t *get_left_friction_motor_measure_point(void);

/**
 * @brief 返回右摩擦轮电机数据指针
 * @retval 电机数据指针
 */
extern const motor_measure_t *get_right_friction_motor_measure_point(void);

/**
 * @brief 返回底盘电机 3508电机数据指针
 * @param[in] i: 电机编号,范围[0,3]
 * @retval 电机数据指针
 */
extern const motor_measure_t *get_chassis_motor_measure_point(uint8_t i);

extern void get_enemy_color(uint8_t *enemy_color);

#endif
