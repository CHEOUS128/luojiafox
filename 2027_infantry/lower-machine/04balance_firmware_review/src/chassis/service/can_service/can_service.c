#include "can_service.h"
#include "can.h"
#include "cmsis_os.h"
#include "main.h"
#include "user_lib.h"

volatile chassis_can_stats_t chassis_can_stats;

static HAL_StatusTypeDef can_submit(CAN_HandleTypeDef *bus, CAN_TxHeaderTypeDef *header, uint8_t *data,
                                     uint32_t *mailbox)
{
    const HAL_StatusTypeDef result = HAL_CAN_AddTxMessage(bus, header, data, mailbox);
    if (result != HAL_OK)
    {
        const unsigned index = bus == &hcan1 ? 0u : 1u;
        ++chassis_can_stats.tx_rejected[index];
        chassis_can_stats.last_rejected_id[index] = header->StdId;
        if (bus == &DM_CAN)
        {
            const uint32_t id = header->StdId == 0x7FFu ? data[0] : (header->StdId & 0x1ffu);
            if (id >= 1u && id <= 4u)
                ++chassis_can_stats.joint_rejected[id - 1u];
        }
    }
    return result;
}

static CAN_TxHeaderTypeDef gimbal_tx_message;
static uint8_t gimbal_can_send_data[8];
static CAN_TxHeaderTypeDef chassis_tx_message;
static uint8_t chassis_can_send_data[8];
static CAN_TxHeaderTypeDef referee_tx_message;
static uint8_t referee_can_send_data[1];
static CAN_TxHeaderTypeDef dm_tx_message;
static uint8_t dm_can_send_data[8];
static uint8_t dm_speed_ctrl_data[4];
/* Existing startup enables MIT. Only acknowledged writes change this cache. */
static volatile uint8_t dm_control_modes[4] = {DM_CONTROL_MIT, DM_CONTROL_MIT, DM_CONTROL_MIT,
                                               DM_CONTROL_MIT};
static volatile uint8_t dm_requested_modes[4];
static TickType_t dm_mode_request_ticks[4];

motor_measure_t motor_chassis[7];
lkmotor_measure_t lkmotor_data[2];
HTmotor_measure_t htmotor_data[4];
dm_motor_measure_t dm_motor[4];
super_power_receive_t super_power_data;

/* CAN1 RX0 中断优先级 6。一次取走四个关节的数据和对应序号，计算放在临界区外。 */
void CAN_joint_snapshot(dm_motor_measure_t out[4], uint32_t sequence[4], uint32_t received_ms[4])
{
    taskENTER_CRITICAL();
    for (unsigned i = 0; i < 4; ++i)
    {
        out[i] = dm_motor[i];
        sequence[i] = chassis_can_stats.joint_sequence[i];
        received_ms[i] = chassis_can_stats.joint_rx_ms[i];
    }
    taskEXIT_CRITICAL();
}

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
    CAN_RxHeaderTypeDef rx_header;
    uint8_t rx_data[8];
    if (hcan == &hcan1)
    {
        if (HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &rx_header, rx_data) != HAL_OK)
        {
            return;
        }
        if ((rx_header.IDE != CAN_ID_STD) || (rx_header.RTR != CAN_RTR_DATA))
        {
            return;
        }
        /* Register replies must not be decoded as position/velocity feedback. */
        if (rx_header.DLC == 8u && rx_data[0] >= 1u && rx_data[0] <= 4u && rx_data[1] == 0u &&
            (rx_header.StdId == 0x7FFu || rx_header.StdId == CAN_DM_MOTOR_ID1 + rx_data[0] - 1u) &&
            rx_data[2] == 0x55u && rx_data[3] == 0x0Au && rx_data[5] == 0u && rx_data[6] == 0u &&
            rx_data[7] == 0u && (rx_data[4] == DM_CONTROL_MIT || rx_data[4] == DM_CONTROL_SPEED))
        {
            dm_control_modes[rx_data[0] - 1u] = rx_data[4];
            if (rx_data[4] == dm_requested_modes[rx_data[0] - 1u])
                dm_requested_modes[rx_data[0] - 1u] = 0u;
            return;
        }
        switch (rx_header.StdId)
        {
        case CAN_3508_M1_ID:
        case CAN_3508_M2_ID:
        case CAN_3508_M3_ID:
        {
            if (rx_header.DLC != 8u)
                break;
            uint8_t i = rx_header.StdId - CAN_3508_M1_ID;
            get_motor_measure(&motor_chassis[i], rx_data);
            detect_hook(CHASSIS_MOTOR1_TOE + i);
            motor_chassis[i].last_update_time = xTaskGetTickCountFromISR();
            break;
        }
        case CAN_SuperPower_ID:
        {
            get_superpower_measure(&super_power_data, rx_data);
            break;
        }
        case CAN_DM_MOTOR_ID1:
        case CAN_DM_MOTOR_ID2:
        case CAN_DM_MOTOR_ID3:
        case CAN_DM_MOTOR_ID4:
        {
            uint8_t i = rx_header.StdId - CAN_DM_MOTOR_ID1;
            if (rx_header.DLC != 8u)
            {
                ++chassis_can_stats.malformed_joint_frames;
                break;
            }
            get_dm_measure(&dm_motor[i], rx_data);
            chassis_can_stats.joint_rx_ms[i] = HAL_GetTick();
            ++chassis_can_stats.joint_sequence[i];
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
        if (HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &rx_header, rx_data) != HAL_OK)
        {
            return;
        }
        if ((rx_header.IDE != CAN_ID_STD) || (rx_header.RTR != CAN_RTR_DATA))
        {
            return;
        }
        switch (rx_header.StdId)
        {
        case CAN_3508_M1_ID:
        case CAN_3508_M2_ID:
        {
            if (rx_header.DLC != 8u)
                break;
            uint8_t i = rx_header.StdId - CAN_3508_M1_ID;
            get_motor_measure(&motor_chassis[i], rx_data);
            detect_hook(CHASSIS_MOTOR1_TOE + i);
            motor_chassis[i].last_update_time = xTaskGetTickCountFromISR();
            break;
        }
        case CAN_YAW_MOTOR_ID:
        {
            if (rx_header.DLC != 8u)
                break;
            uint8_t i = rx_header.StdId - CAN_3508_M1_ID;
            get_motor_measure(&motor_chassis[i], rx_data);
            motor_chassis[i].last_update_time = xTaskGetTickCountFromISR();
            break;
        }
        case CAN_TRIGGER_MOTOR_ID:
        {
            uint8_t i = rx_header.StdId - CAN_3508_M1_ID;
            get_motor_measure(&motor_chassis[i], rx_data);
            detect_hook(CHASSIS_MOTOR1_TOE + i);
            break;
        }
        // case CAN_DISTANCE_ID:
        // {
        //   uint8_t dis_status = rx_data[3];

        //   if (dis_status == 0)
        //   {
        //     chassis_move.distance = TOFSense_ParseDistanceM(
        //         rx_data[0], rx_data[1], rx_data[2]);
        //   }
        //   break;
        // }
        default:
        {
            break;
        }
        }
    }
}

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

    can_submit(&REFEREE_CAN, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}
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

    can_submit(&hcan2, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}
void CAN_cmd_referee_data(uint8_t color)
{
    uint32_t send_mail_box;
    referee_tx_message.StdId = CAN_referee_data;
    referee_tx_message.IDE = CAN_ID_STD;
    referee_tx_message.RTR = CAN_RTR_DATA;
    referee_tx_message.DLC = 0x01;
    referee_can_send_data[0] = color;
    can_submit(&REFEREE_CAN, &referee_tx_message, referee_can_send_data, &send_mail_box);
}
void CAN_INIT_STATUS(uint8_t status)
{
    uint32_t send_mail_box;
    referee_tx_message.StdId = CAN_chassis_gimbal_ID;
    referee_tx_message.IDE = CAN_ID_STD;
    referee_tx_message.RTR = CAN_RTR_DATA;
    referee_tx_message.DLC = 0x01;
    referee_can_send_data[0] = status;
    can_submit(&REFEREE_CAN, &referee_tx_message, referee_can_send_data, &send_mail_box);
}
/*------------------------6020电机---------------------*/
void CAN_cmd_gimbal(int16_t motor1, int16_t motor2, int16_t motor3, int16_t motor4)
{
    uint32_t send_mail_box;
    gimbal_tx_message.StdId = CAN_GIMBAL_ALL_ID;
    gimbal_tx_message.IDE = CAN_ID_STD;
    gimbal_tx_message.RTR = CAN_RTR_DATA;
    gimbal_tx_message.DLC = 0x08;
    gimbal_can_send_data[0] = motor1 >> 8;
    gimbal_can_send_data[1] = motor1;
    gimbal_can_send_data[2] = motor2 >> 8;
    gimbal_can_send_data[3] = motor2;
    gimbal_can_send_data[4] = motor3 >> 8;
    gimbal_can_send_data[5] = motor3;
    gimbal_can_send_data[6] = motor4 >> 8;
    gimbal_can_send_data[7] = motor4;

    can_submit(&hcan2, &gimbal_tx_message, gimbal_can_send_data, &send_mail_box);
}
/* ------------------------海泰电机------------------------- */
void CAN_HT_CMD(uint8_t id, fp32 f_t)
{
    float t1, t2, t3, t4;
    uint32_t can_tx_mailbox;

    fp32 f_p = 0.0f, f_v = 0.0f, f_kp = 0.0f, f_kd = 0.0f;
    uint16_t p, v, kp, kd, t;
    uint8_t buf[8];
    LIMIT_MIN_MAX(f_p, HT_P_MIN, HT_P_MAX);
    LIMIT_MIN_MAX(f_v, HT_V_MIN, HT_V_MAX);
    LIMIT_MIN_MAX(f_kp, HT_KP_MIN, HT_KP_MAX);
    LIMIT_MIN_MAX(f_kd, HT_KD_MIN, HT_KD_MAX);
    LIMIT_MIN_MAX(f_t, HT_T_MIN, HT_T_MAX);

    p = float_to_uint(f_p, HT_P_MIN, HT_P_MAX, 16);
    v = float_to_uint(f_v, HT_V_MIN, HT_V_MAX, 12);
    kp = float_to_uint(f_kp, HT_KP_MIN, HT_KP_MAX, 12);
    kd = float_to_uint(f_kd, HT_KD_MIN, HT_KD_MAX, 12);
    t = float_to_uint(f_t, HT_T_MIN, HT_T_MAX, 12);

    switch (id)
    {
    case 0x01:
    {
        t1 = f_t;
        break;
    }
    case 0x02:
    {
        t2 = f_t;
        break;
    }
    case 0x03:
    {
        t3 = f_t;
        break;
    }
    case 0x04:
    {
        t4 = f_t;
        break;
    }
    }
    buf[0] = p >> 8;
    buf[1] = p & 0xFF;
    buf[2] = v >> 4;
    buf[3] = ((v & 0xF) << 4) | (kp >> 8);
    buf[4] = kp & 0xFF;
    buf[5] = kd >> 4;
    buf[6] = ((kd & 0xF) << 4) | (t >> 8);
    buf[7] = t & 0xff;

    chassis_tx_message.StdId = id;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;

    can_submit(&hcan1, &chassis_tx_message, buf, &can_tx_mailbox);
}
void CAN_CMD_HT_Enable(uint8_t id, uint8_t unterleib_motor_send_data[8])
{
    uint32_t can_tx_mailbox;

    chassis_tx_message.StdId = id;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;

    can_submit(&hcan1, &chassis_tx_message, unterleib_motor_send_data, &can_tx_mailbox);
}
void Joint_Motor_to_Init_Pos(void)
{
    static int Init_Time = 0;
    while (Init_Time < 200)
    {
        CAN_HT_CMD(0x01, 0.8);
        vTaskDelay(2);
        CAN_HT_CMD(0x02, -0.8);
        vTaskDelay(2);
        CAN_HT_CMD(0x03, -0.8);
        vTaskDelay(2);
        CAN_HT_CMD(0x04, 0.8);
        vTaskDelay(2);
        Init_Time++;
    }
}
void HT_Motor_zero_set(void)
{
    uint8_t tx_buff[8];
    for (int i = 0; i < 7; i++)
        tx_buff[i] = 0xFF;
    tx_buff[7] = 0xfc;

    CAN_CMD_HT_Enable(0x01, tx_buff);
    vTaskDelay(50);
    CAN_CMD_HT_Enable(0x02, tx_buff);
    vTaskDelay(50);
    CAN_CMD_HT_Enable(0x03, tx_buff);
    vTaskDelay(50);
    CAN_CMD_HT_Enable(0x04, tx_buff);
    vTaskDelay(50);

    Joint_Motor_to_Init_Pos();
    // Set zero init point
    tx_buff[7] = 0xfe;

    CAN_CMD_HT_Enable(0x01, tx_buff);
    vTaskDelay(50);
    CAN_CMD_HT_Enable(0x02, tx_buff);
    vTaskDelay(50);
    CAN_CMD_HT_Enable(0x03, tx_buff);
    vTaskDelay(50);
    CAN_CMD_HT_Enable(0x04, tx_buff);

    vTaskDelay(50);
}
void Motor_Zero_CMD_Send(void)
{
    CAN_HT_CMD(0x01, 0.0);
    vTaskDelay(1);
    CAN_HT_CMD(0x02, 0.0);
    vTaskDelay(1);
    CAN_HT_CMD(0x03, 0.0);
    vTaskDelay(1);
    CAN_HT_CMD(0x04, 0.0);
    vTaskDelay(1);
}

/* ------------------------LK 电机控制------------------------- */
void CAN_LK_START_control(uint16_t id)
{
    uint32_t send_mail_box;
    chassis_tx_message.StdId = id;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = 0x88;
    chassis_can_send_data[1] = 0x00;
    chassis_can_send_data[2] = 0x00;
    chassis_can_send_data[3] = 0x00;
    chassis_can_send_data[4] = 0x00;
    chassis_can_send_data[5] = 0x00;
    chassis_can_send_data[6] = 0x00;
    chassis_can_send_data[7] = 0x00;
    can_submit(&CHASSIS_CAN, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}
void CAN_LK_CLOSE_control(uint16_t id)
{
    uint32_t send_mail_box;
    chassis_tx_message.StdId = id;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = 0x80;
    chassis_can_send_data[1] = 0x00;
    chassis_can_send_data[2] = 0x00;
    chassis_can_send_data[3] = 0x00;
    chassis_can_send_data[4] = 0x00;
    chassis_can_send_data[5] = 0x00;
    chassis_can_send_data[6] = 0x00;
    chassis_can_send_data[7] = 0x00;
    can_submit(&CHASSIS_CAN, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}
void CAN_read_lkmotor_state(void)
{
    uint32_t send_mail_box;
    chassis_tx_message.StdId = CAN_LK_MOTOR_ID1;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = 0x9C;
    chassis_can_send_data[1] = 0x00;
    chassis_can_send_data[2] = 0x00;
    chassis_can_send_data[3] = 0x00;
    chassis_can_send_data[4] = 0x00;
    chassis_can_send_data[5] = 0x00;
    chassis_can_send_data[6] = 0x00;
    chassis_can_send_data[7] = 0x00;
    can_submit(&hcan1, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}
void CAN_LK_POSITION_Control(int32_t angleControl)
{
    uint32_t send_mail_box;
    chassis_tx_message.StdId = CAN_LK_MOTOR_ID1;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = 0xA3;
    chassis_can_send_data[1] = 0x00;
    chassis_can_send_data[2] = 0x00;
    chassis_can_send_data[3] = 0x00;
    chassis_can_send_data[4] = *((uint8_t *)(&angleControl));
    chassis_can_send_data[5] = *((uint8_t *)(&angleControl) + 1);
    chassis_can_send_data[6] = *((uint8_t *)(&angleControl) + 2);
    chassis_can_send_data[7] = *((uint8_t *)(&angleControl) + 3);
    can_submit(&CHASSIS_CAN, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}
void CAN_LK_SPEED_Control(int16_t iqControl, int32_t speedControl)
{
    uint32_t send_mail_box;
    chassis_tx_message.StdId = CAN_LK_MOTOR_ID1;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = 0xA2;
    chassis_can_send_data[1] = 0x00;
    chassis_can_send_data[2] = *((uint8_t *)(&iqControl));
    chassis_can_send_data[3] = *((uint8_t *)(&iqControl) + 1);
    chassis_can_send_data[4] = *((uint8_t *)(&speedControl));
    chassis_can_send_data[5] = *((uint8_t *)(&speedControl) + 1);
    chassis_can_send_data[6] = *((uint8_t *)(&speedControl) + 2);
    chassis_can_send_data[7] = *((uint8_t *)(&speedControl) + 3);
    can_submit(&hcan1, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}
void CAN_LK_Torque_Control(uint16_t id, int16_t iqControl)
{
    uint32_t send_mail_box;
    chassis_tx_message.StdId = id;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = 0xA1;
    chassis_can_send_data[1] = 0x00;
    chassis_can_send_data[2] = 0x00;
    chassis_can_send_data[3] = 0x00;
    chassis_can_send_data[4] = *((uint8_t *)(&iqControl));
    chassis_can_send_data[5] = *((uint8_t *)(&iqControl) + 1);
    chassis_can_send_data[6] = 0x00;
    chassis_can_send_data[7] = 0x00;
    can_submit(&hcan1, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}
void CAN_LK_Boradcast_Control(int16_t iqControl_1, int16_t iqControl_2, int16_t iqControl_3,
                              int16_t iqControl_4)
{
    uint32_t send_mail_box;
    chassis_tx_message.StdId = 0x280;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    chassis_can_send_data[0] = *(uint8_t *)(&iqControl_1);
    chassis_can_send_data[1] = *((uint8_t *)(&iqControl_1) + 1);
    chassis_can_send_data[2] = *(uint8_t *)(&iqControl_2);
    chassis_can_send_data[3] = *((uint8_t *)(&iqControl_2) + 1);
    chassis_can_send_data[4] = *(uint8_t *)(&iqControl_3);
    chassis_can_send_data[5] = *((uint8_t *)(&iqControl_3) + 1);
    chassis_can_send_data[6] = *(uint8_t *)(&iqControl_4);
    chassis_can_send_data[7] = *((uint8_t *)(&iqControl_4) + 1);
    can_submit(&hcan2, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}
/* -----------------以下为 DM 电机控制函数----------------- */
uint8_t CAN_clear_dm_error(void)
{
    uint32_t send_mail_box;
    dm_tx_message.StdId = CAN_DM_CLEAR_ERROR_ID;
    dm_tx_message.IDE = CAN_ID_STD;
    dm_tx_message.RTR = CAN_RTR_DATA;
    dm_tx_message.DLC = 0x08;
    dm_can_send_data[0] = 0x06;
    dm_can_send_data[1] = (0x06 >> 8);
    dm_can_send_data[2] = 0x55;
    dm_can_send_data[3] = 0x3C;
    dm_can_send_data[4] = 0;
    dm_can_send_data[5] = 0;
    dm_can_send_data[6] = 0;
    dm_can_send_data[7] = 0;
    return can_submit(&DM_CAN, &dm_tx_message, dm_can_send_data, &send_mail_box) == HAL_OK;
}
uint8_t CAN_dm_enable(uint16_t motor_ID)
{
    uint32_t send_mail_box;
    dm_tx_message.StdId = motor_ID;
    dm_tx_message.IDE = CAN_ID_STD;
    dm_tx_message.RTR = CAN_RTR_DATA;
    dm_tx_message.DLC = 0x08;
    dm_can_send_data[0] = 0xFF;
    dm_can_send_data[1] = 0xFF;
    dm_can_send_data[2] = 0xFF;
    dm_can_send_data[3] = 0xFF;
    dm_can_send_data[4] = 0xFF;
    dm_can_send_data[5] = 0xFF;
    dm_can_send_data[6] = 0xFF;
    dm_can_send_data[7] = 0xFC;
    return can_submit(&DM_CAN, &dm_tx_message, dm_can_send_data, &send_mail_box) == HAL_OK;
}
void CAN_dm_disable(uint16_t motor_ID)
{
    uint32_t send_mail_box;
    dm_tx_message.StdId = motor_ID;
    dm_tx_message.IDE = CAN_ID_STD;
    dm_tx_message.RTR = CAN_RTR_DATA;
    dm_tx_message.DLC = 0x08;
    dm_can_send_data[0] = 0xFF;
    dm_can_send_data[1] = 0xFF;
    dm_can_send_data[2] = 0xFF;
    dm_can_send_data[3] = 0xFF;
    dm_can_send_data[4] = 0xFF;
    dm_can_send_data[5] = 0xFF;
    dm_can_send_data[6] = 0xFF;
    dm_can_send_data[7] = 0xFD;
    can_submit(&DM_CAN, &dm_tx_message, dm_can_send_data, &send_mail_box);
}
void CAN_dm_save_0_point(uint16_t motor_ID)
{
    uint32_t send_mail_box;
    dm_tx_message.StdId = motor_ID;
    dm_tx_message.IDE = CAN_ID_STD;
    dm_tx_message.RTR = CAN_RTR_DATA;
    dm_tx_message.DLC = 0x08;
    dm_can_send_data[0] = 0xFF;
    dm_can_send_data[1] = 0xFF;
    dm_can_send_data[2] = 0xFF;
    dm_can_send_data[3] = 0xFF;
    dm_can_send_data[4] = 0xFF;
    dm_can_send_data[5] = 0xFF;
    dm_can_send_data[6] = 0xFF;
    dm_can_send_data[7] = 0xFE;
    can_submit(&DM_CAN, &dm_tx_message, dm_can_send_data, &send_mail_box);
}

/**
  * @brief:         位置速度控制函数
  * @param[in]:     p_des: 目标位置
  * @param[in]:     v_limit: 速度限制
  * @param[in]:     motor_ID: 电机标识，发送 CAN ID 为 motor_ID - 0x100
  * @retval:     	void
  */
void pos_sped_ctrl(float p_des, float v_limit, uint16_t motor_ID)
{
    uint32_t send_mail_box;
    dm_tx_message.StdId = motor_ID + 0x100;
    dm_tx_message.IDE = CAN_ID_STD;
    dm_tx_message.RTR = CAN_RTR_DATA;
    dm_tx_message.DLC = 0x08;

    uint8_t *p_des_temp, *v_limit_temp;
    p_des_temp = (uint8_t *)&p_des;
    v_limit_temp = (uint8_t *)&v_limit;

    dm_can_send_data[0] = *p_des_temp;
    ;
    dm_can_send_data[1] = *(p_des_temp + 1);
    dm_can_send_data[2] = *(p_des_temp + 2);
    dm_can_send_data[3] = *(p_des_temp + 3);

    dm_can_send_data[4] = *v_limit_temp;
    dm_can_send_data[5] = *(v_limit_temp + 1);
    dm_can_send_data[6] = *(v_limit_temp + 2);
    dm_can_send_data[7] = *(v_limit_temp + 3);
    can_submit(&DM_CAN, &dm_tx_message, dm_can_send_data, &send_mail_box);
}

uint8_t CAN_dm_control_mode(uint16_t motor_ID)
{
    return motor_ID >= 1u && motor_ID <= 4u ? dm_control_modes[motor_ID - 1u] : 0u;
}

uint8_t CAN_dm_control_mode_pending(uint16_t motor_ID)
{
    return motor_ID >= 1u && motor_ID <= 4u ? dm_requested_modes[motor_ID - 1u] : 0u;
}

void CAN_dm_request_control_mode(uint16_t motor_ID, uint8_t mode)
{
    if (motor_ID < 1u || motor_ID > 4u || (mode != DM_CONTROL_MIT && mode != DM_CONTROL_SPEED))
        return;
    const unsigned index = motor_ID - 1u;
    const TickType_t now = xTaskGetTickCount();
    if (dm_requested_modes[index] == mode &&
        (TickType_t)(now - dm_mode_request_ticks[index]) < pdMS_TO_TICKS(20))
        return;

    /* Volatile CTRL_MODE (0x0A), uint32 little endian; never store to flash. */
    CAN_TxHeaderTypeDef header = {0};
    header.StdId = 0x7FFu;
    header.IDE = CAN_ID_STD;
    header.RTR = CAN_RTR_DATA;
    header.DLC = 8u;
    uint8_t data[8] = {(uint8_t)motor_ID, 0u, 0x55u, 0x0Au, mode, 0u, 0u, 0u};
    uint32_t mailbox;
    dm_requested_modes[index] = mode;
    if (can_submit(&DM_CAN, &header, data, &mailbox) == HAL_OK)
        dm_mode_request_ticks[index] = now;
    else
        dm_requested_modes[index] = 0u;
}

uint8_t speed_ctrl(float vel, uint16_t motor_ID)
{
    uint32_t send_mail_box;
    dm_tx_message.StdId = motor_ID + 0x200;
    dm_tx_message.IDE = CAN_ID_STD;
    dm_tx_message.RTR = CAN_RTR_DATA;
    dm_tx_message.DLC = 0x04;

    uint8_t *vbuf;
    vbuf = (uint8_t *)&vel;

    dm_speed_ctrl_data[0] = *vbuf;
    dm_speed_ctrl_data[1] = *(vbuf + 1);
    dm_speed_ctrl_data[2] = *(vbuf + 2);
    dm_speed_ctrl_data[3] = *(vbuf + 3);

    return can_submit(&DM_CAN, &dm_tx_message, dm_speed_ctrl_data, &send_mail_box) == HAL_OK;
}

/**
  * @brief          dm j4310motor ctrl
  * @param[in]      _pos: expecteed position
  * @param[in]      _vel: expecteed velocity
  * @param[in]      _KP:  propotional argument for p
  * @param[in]      _KD:  propotional argument for p
  * @param[in]      _torq: 前馈力矩
  * @retval         none
  */
uint8_t MIT_CtrlMotor(float _pos, float _vel, float _KP, float _KD, float _torq, uint16_t motor_ID)
{
    uint32_t send_mail_box;
    uint16_t pos_tmp, vel_tmp, kp_tmp, kd_tmp, tor_tmp;

    pos_tmp = float_to_uint(_pos, DM_P_MIN, DM_P_MAX, 16);  // 将目标位置映射为 16 位无符号整数
    vel_tmp = float_to_uint(_vel, DM_V_MIN, DM_V_MAX, 12);  //velocity
    kp_tmp = float_to_uint(_KP, DM_KP_MIN, DM_KP_MAX, 12);  //kp
    kd_tmp = float_to_uint(_KD, DM_KD_MIN, DM_KD_MAX, 12);  //kd
    tor_tmp = float_to_uint(_torq, DM_T_MIN, DM_T_MAX, 12); // 将前馈力矩映射为 12 位无符号整数

    dm_tx_message.StdId = motor_ID;
    dm_tx_message.IDE = CAN_ID_STD;
    dm_tx_message.RTR = CAN_RTR_DATA;
    dm_tx_message.DLC = 0x08;

    dm_can_send_data[0] = (pos_tmp >> 8);
    dm_can_send_data[1] = pos_tmp;
    dm_can_send_data[2] = (vel_tmp >> 4);
    dm_can_send_data[3] = ((vel_tmp & 0xF) << 4) | (kp_tmp >> 8);

    dm_can_send_data[4] = kp_tmp;
    dm_can_send_data[5] = (kd_tmp >> 4);
    dm_can_send_data[6] = ((kd_tmp & 0xF) << 4) | (tor_tmp >> 8);
    dm_can_send_data[7] = tor_tmp;

    return can_submit(&DM_CAN, &dm_tx_message, dm_can_send_data, &send_mail_box) == HAL_OK;
}
/* -----------------超级电容控制数据发送----------------- */
void CAN_SuperPower_Control(super_power_t super_power_data)
{
    uint32_t send_mail_box;
    uint8_t *p_data = (uint8_t *)&super_power_data;
    uint8_t i;

    chassis_tx_message.StdId = 0x61;
    chassis_tx_message.IDE = CAN_ID_STD;
    chassis_tx_message.RTR = CAN_RTR_DATA;
    chassis_tx_message.DLC = 0x08;
    // 将结构体的前 8 个字节复制到 CAN 发送缓冲区
    for (i = 0; i < 8U; i++)
    {
        chassis_can_send_data[i] = p_data[i];
    }
    can_submit(&CHASSIS_CAN, &chassis_tx_message, chassis_can_send_data, &send_mail_box);
}

//==============以下函数返回电机反馈数据指针或速度数据=================
const motor_measure_t *get_yaw_gimbal_motor_measure_point(void)
{
    return &motor_chassis[4];
}

const motor_measure_t *get_pitch_gimbal_motor_measure_point(void)
{
    return &motor_chassis[5];
}

const motor_measure_t *get_trigger_motor_measure_point(void)
{
    return &motor_chassis[6];
}
motor_measure_t *get_chassis_motor_measure_point(uint8_t i)
{
    return &motor_chassis[(i & 0x03)];
}

HTmotor_measure_t *get_HT_motor_measure_point(uint8_t i)
{
    return &htmotor_data[i & 0x03U];
}
lkmotor_measure_t *get_LK_motor_measure_point(uint8_t i)
{
    return &lkmotor_data[i & 0x01U];
}
dm_motor_measure_t *get_DM_motor_measure_point(uint8_t i)
{
    return &dm_motor[i & 0x03U];
}

//轮毂电机数据返回
float get_wheel_velocity_point(uint8_t index)
{
    return (float)motor_chassis[index].speed_rpm * 2 * PI / 60.0 / (268 / 17.0f); //rad/s
}
