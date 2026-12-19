/**
  ****************************(C) COPYRIGHT 2019 DJI****************************
 * @file    can_receive.c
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

#include "can_receive.h"
#include "can.h"

#include "cmsis_os.h"

#include "main.h"

#include "gimbal_task.h"

#include "detect_task.h"

// motor data read
#define get_motor_measure(ptr, data)                                                                         \
    {                                                                                                        \
        (ptr)->last_ecd = (ptr)->ecd;                                                                        \
        (ptr)->ecd = (uint16_t)((data)[0] << 8 | (data)[1]);                                                 \
        (ptr)->speed_rpm = (uint16_t)((data)[2] << 8 | (data)[3]);                                           \
        (ptr)->given_current = (uint16_t)((data)[4] << 8 | (data)[5]);                                       \
        (ptr)->temperate = (data)[6];                                                                        \
    }
#define get_lkmotor_measure(ptr, data)                                                                       \
    {                                                                                                        \
        (ptr)->temp = (int8_t)data[1];                                                                       \
        (ptr)->iq = (int16_t)(data[3] << 8 | data[2]);                                                       \
        (ptr)->speed = (int16_t)(data[5] << 8 | data[4]);                                                    \
        (ptr)->encoder = (uint16_t)(data[7] << 8 | data[6]);                                                 \
        (ptr)->last_encoder = (ptr)->encoder;                                                                \
        (ptr)->angle = (float)(((float)(ptr)->last_encoder / 65536) * 360);                                  \
    }

/*
motor data,  0:chassis motor1 3508;1:chassis motor3 3508;2:chassis motor3 3508;3:chassis motor4 3508;
4:yaw gimbal motor 6020;5:pitch gimbal motor 6020;6:trigger motor 2006;
电机数据, 0:底盘电机1 3508电机,  1:底盘电机2 3508电机,2:底盘电机3 3508电机,3:底盘电机4 3508电机;
4:yaw云台电机 6020电机; 5:pitch云台电机 6020电机; 6:拨弹电机 2006电机*/
motor_measure_t motor_chassis[7];

static CAN_TxHeaderTypeDef gimbal_tx_message;
static uint8_t gimbal_can_send_data[8];
static CAN_TxHeaderTypeDef chassis_tx_message;
static uint8_t chassis_can_send_data[8];
static uint8_t color;
void CAN_receive_referee_data(uint8_t rxdata[]);

/**
 * @brief hal库CAN回调函数,接收电机数据
 * @param[in] hcan:CAN句柄指针
 */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
    CAN_RxHeaderTypeDef rx_header;
    uint8_t rx_data[8];

    HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &rx_header, rx_data);
    if (hcan == &hcan1)
    {
        switch (rx_header.StdId)
        {
        case CAN_3508_M1_ID:
        case CAN_3508_M2_ID:
        case CAN_3508_M3_ID:
        case CAN_3508_M4_ID:
        case CAN_PIT_MOTOR_ID:
        case CAN_FRICTION_LEFT_ID:
        case CAN_FRICTION_RIGHT_ID:
        {
            static uint8_t i = 0;
            // get motor id
            i = rx_header.StdId - CAN_3508_M1_ID;
            get_motor_measure(&motor_chassis[i], rx_data);
            detect_hook(CHASSIS_MOTOR1_TOE + i);
            break;
        }
        default:
        {
            break;
        }
        }
    }
    else if (hcan == &hcan2)
    {
        switch (rx_header.StdId)
        {
        case CAN_referee_data:
        {
            CAN_receive_referee_data(rx_data);
            break;
        }
        default:
        {
            break;
        }
        }
    }
}

/**
 * @brief 发送电机控制电流(0x205,0x206,0x207,0x208)
 * @param[in] yaw: (0x205) 6020电机控制电流, 范围 [-30000,30000]
 * @param[in] pitch: (0x206) 6020电机控制电流, 范围 [-30000,30000]
 * @param[in] shootL: (0x207) 3508左摩擦轮电机控制电流, 范围 [-16384,16384]
 * @param[in] shootR: (0x208) 3508左摩擦轮电机控制电流, 范围 [-16384,16384]
 */
void CAN_cmd_gimbal(int16_t yaw, int16_t pitch, int16_t shootL, int16_t shootR)
{
    uint32_t send_mail_box;
    gimbal_tx_message.StdId = CAN_GIMBAL_ALL_ID;
    gimbal_tx_message.IDE = CAN_ID_STD;
    gimbal_tx_message.RTR = CAN_RTR_DATA;
    gimbal_tx_message.DLC = 0x08;
    gimbal_can_send_data[0] = (yaw >> 8);
    gimbal_can_send_data[1] = yaw;
    gimbal_can_send_data[2] = (pitch >> 8);
    gimbal_can_send_data[3] = pitch;
    gimbal_can_send_data[4] = (shootL >> 8);
    gimbal_can_send_data[5] = shootL;
    gimbal_can_send_data[6] = (shootR >> 8);
    gimbal_can_send_data[7] = shootR;
    HAL_CAN_AddTxMessage(&hcan1, &gimbal_tx_message, gimbal_can_send_data, &send_mail_box);
}

/* 发送底盘电机 ID 配置帧。 */
void CAN_cmd_chassis_reset_ID(void)
{
    uint32_t send_mail_box;
    chassis_tx_message.StdId = 0x700;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = 0;
    chassis_can_send_data[1] = 0;
    chassis_can_send_data[2] = 0;
    chassis_can_send_data[3] = 0;
    chassis_can_send_data[4] = 0;
    chassis_can_send_data[5] = 0;
    chassis_can_send_data[6] = 0;
    chassis_can_send_data[7] = 0;

    HAL_CAN_AddTxMessage(&CHASSIS_CAN, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}

/**
 * @brief 发送电机控制电流(0x201,0x202,0x203,0x204)
 * @param[in] motor1: (0x201) 3508电机控制电流, 范围 [-16384,16384]
 * @param[in] motor2: (0x202) 3508电机控制电流, 范围 [-16384,16384]
 * @param[in] motor3: (0x203) 3508电机控制电流, 范围 [-16384,16384]
 * @param[in] motor4: (0x204) 3508电机控制电流, 范围 [-16384,16384]
 */
void CAN_cmd_chassis(int16_t motor1, int16_t motor2, int16_t motor3, int16_t motor4)
{
    uint32_t send_mail_box;
    chassis_tx_message.StdId = CAN_CHASSIS_ALL_ID;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = motor1 >> 8;
    chassis_can_send_data[1] = motor1;
    chassis_can_send_data[2] = motor2 >> 8;
    chassis_can_send_data[3] = motor2;
    chassis_can_send_data[4] = motor3 >> 8;
    chassis_can_send_data[5] = motor3;
    chassis_can_send_data[6] = motor4 >> 8;
    chassis_can_send_data[7] = motor4;

    HAL_CAN_AddTxMessage(&CHASSIS_CAN, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}

void can_gimbal_chassis_data1(chassis_data_t *chassis_data)
{
    send_float_typedef temp[2];
    temp[0].float_t = chassis_data->vx_set;
    temp[1].float_t = chassis_data->high_set;
    uint32_t send_mail_box;
    chassis_tx_message.StdId = CAN_gmbial_chassis_data1;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = temp[0].uint8_t[0];
    chassis_can_send_data[1] = temp[0].uint8_t[1];
    chassis_can_send_data[2] = temp[0].uint8_t[2];
    chassis_can_send_data[3] = temp[0].uint8_t[3];
    chassis_can_send_data[4] = temp[1].uint8_t[0];
    chassis_can_send_data[5] = temp[1].uint8_t[1];
    chassis_can_send_data[6] = temp[1].uint8_t[2];
    chassis_can_send_data[7] = temp[1].uint8_t[3];
    while (HAL_CAN_GetTxMailboxesFreeLevel(&hcan2) == 0)
        ;
    HAL_CAN_AddTxMessage(&hcan2, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}

void can_gimbal_chassis_data2(chassis_data_t *chassis_data)
{
    send_float_typedef temp[2];
    temp[0].float_t = chassis_data->wz_set;
    temp[1].float_t = chassis_data->yaw_angle;
    uint32_t send_mail_box;
    chassis_tx_message.StdId = CAN_gmbial_chassis_data2;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = temp[0].uint8_t[0];
    chassis_can_send_data[1] = temp[0].uint8_t[1];
    chassis_can_send_data[2] = temp[0].uint8_t[2];
    chassis_can_send_data[3] = temp[0].uint8_t[3];
    chassis_can_send_data[4] = temp[1].uint8_t[0];
    chassis_can_send_data[5] = temp[1].uint8_t[1];
    chassis_can_send_data[6] = temp[1].uint8_t[2];
    chassis_can_send_data[7] = temp[1].uint8_t[3];
    while (HAL_CAN_GetTxMailboxesFreeLevel(&hcan2) == 0)
        ;
    HAL_CAN_AddTxMessage(&hcan2, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}

void can_gimbal_chassis_data3(chassis_data_t *chassis_data)
{
    send_float_typedef temp[1];
    uint32_t send_mail_box;
    temp[0].float_t = chassis_data->yaw_angle_set;
    chassis_tx_message.StdId = CAN_gmbial_chassis_data3;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = chassis_data->chassis_mode >> 8;
    chassis_can_send_data[1] = chassis_data->chassis_mode;
    chassis_can_send_data[2] = chassis_data->shoot_mode_rc >> 8;
    chassis_can_send_data[3] = chassis_data->shoot_mode_rc;
    chassis_can_send_data[4] = temp[0].uint8_t[0];
    chassis_can_send_data[5] = temp[0].uint8_t[1];
    chassis_can_send_data[6] = temp[0].uint8_t[2];
    chassis_can_send_data[7] = temp[0].uint8_t[3];
    while (HAL_CAN_GetTxMailboxesFreeLevel(&hcan2) == 0)
        ;
    HAL_CAN_AddTxMessage(&hcan2, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}

void can_gimbal_chassis_data4(chassis_data_t *chassis_data)
{
    uint32_t send_mail_box;
    chassis_tx_message.StdId = CAN_gimbal_chassis_data4;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x01;
    chassis_can_send_data[0] = chassis_data->jump_flag;
    while (HAL_CAN_GetTxMailboxesFreeLevel(&hcan2) == 0)
        ;
    HAL_CAN_AddTxMessage(&hcan2, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}

/**
 * @brief 返回yaw 6020电机数据指针
 * @retval 电机数据指针
 */
const motor_measure_t *get_yaw_gimbal_motor_measure_point(void)
{
    return &motor_chassis[4];
}

/**
 * @brief 返回pitch 6020电机数据指针
 * @retval 电机数据指针
 */
const motor_measure_t *get_pitch_gimbal_motor_measure_point(void)
{
    return &motor_chassis[5];
}

/**
 * @brief 返回左摩擦轮电机数据指针
 * @retval 电机数据指针
 */
const motor_measure_t *get_left_friction_motor_measure_point(void)
{
    return &motor_chassis[6];
}

/**
 * @brief 返回右摩擦轮电机数据指针
 * @retval 电机数据指针
 */
const motor_measure_t *get_right_friction_motor_measure_point(void)
{
    return &motor_chassis[7];
}

/**
 * @brief 返回底盘电机 3508电机数据指针
 * @param[in] i: 电机编号,范围[0,3]
 * @retval 电机数据指针
 */
const motor_measure_t *get_chassis_motor_measure_point(uint8_t i)
{
    return &motor_chassis[(i & 0x03)];
}

void CAN_receive_referee_data(uint8_t rxdata[])
{
    color = rxdata[0];
}

void get_enemy_color(uint8_t *enemy_color)
{
    *enemy_color = color;
}
