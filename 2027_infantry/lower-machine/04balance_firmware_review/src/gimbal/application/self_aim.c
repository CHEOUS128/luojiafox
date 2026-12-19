#include "self_aim.h"
#include "stm32f4xx_hal.h"
#include "main.h"
#include "usart.h"
#include "crc8_crc16.h"
#include "string.h"
#include "cmsis_os.h"
#include "gimbal_task.h"
#include "ins_task.h"
#include "usbd_cdc_if.h"
#include "can_receive.h"
#include "uart_task.h"
#include "video_forward.h"
#include "video_usb_mux.h"
uint8_t buffer[sizeof(RECEIVE_DATA)];//用于存储完整的数据包
uint8_t Usart_Receive[40]; //用于接收单个字节的数据
uint16_t received = 0;//当前接收到的数据长度
uint8_t Count=0;//接收状态标签
InputData inputdata;
SEND_DATA Send_Data;
uint32_t sendTick =0;
gimbal_control_t *gimbal_data;
referee_data_t *referee_data_get;

// uint32_t usb_rx_length = 0;
#include "gimbal_command.h"

static void self_aim_accept_control(const uint8_t *frame, uint16_t length)
{
    if (length == sizeof(RECEIVE_DATA) &&
        verify_CRC16_check_sum((uint8_t *)frame, length)) {
        memcpy(&inputdata, frame + sizeof(FrameHeader), sizeof(InputData));
    }
}

/* Consume the actual CDC byte count: USB packets are not application frames. */
void usbd_cdc_receive_handle(uint8_t *data, uint16_t length)
{
    VideoForward_NoteUsbBytes(length);
    video_usb_mux_feed(data, length, (uint16_t)sizeof(RECEIVE_DATA), self_aim_accept_control);
}




void data_transition(void)
{
    uint8_t enemy_color;
    get_enemy_color(&enemy_color);
    Send_Data.frame_header.s = FRAME_HEADER_S; 
    Send_Data.frame_header.p = FRAME_HEADER_P;
    gimbal_data = get_gimbal_data();
    referee_data_get = get_referee_data();
    Send_Data.output_data.mode = gimbal_command_auto_aim_enabled();
    Send_Data.output_data.q[0] = INS.q[0];
    Send_Data.output_data.q[1] = INS.q[1];
    Send_Data.output_data.q[2] = INS.q[2];
    Send_Data.output_data.q[3] = INS.q[3];
    Send_Data.output_data.yaw = gimbal_data->gimbal_yaw_motor.absolute_angle / 180 * 3.1415926;
    Send_Data.output_data.yaw_vel = 0;
    Send_Data.output_data.pitch = gimbal_data->gimbal_pitch_motor.absolute_angle;
    Send_Data.output_data.pitch_vel = 0;
    Send_Data.output_data.bullet_speed = referee_data_get->shoot_speed;
    if(Send_Data.output_data.bullet_speed != 0)
    {
        Send_Data.output_data.bullet_speed = referee_data_get->shoot_speed;
    }
    else {Send_Data.output_data.bullet_speed = 19.9;}


    uint8_t *data_ptr = (uint8_t *)&Send_Data;                                    
    uint32_t data_length = sizeof(SEND_DATA) - sizeof(Send_Data.frame_tailer.crc16); 
    Send_Data.frame_tailer.crc16 = get_CRC16_check_sum(data_ptr, data_length, FRAME_TAILER_CRC16_init);
}
void USART1_SEND(void)
{
    if (uwTick - sendTick < 5)
        return;
    data_transition();
    sendTick = uwTick;
    uint8_t *data_ptr = (uint8_t *)&Send_Data;
    uint16_t data_length = sizeof(SEND_DATA);
    CDC_Transmit_FS(data_ptr, data_length);     //使用虚拟串口发送数据
}

void Self_aim_task(void const *pvParameters)
{
    //使用micro usb通信，中断在usbd_cdc_if.c中
	VideoForward_Init();
	while(1)
	{
		USART1_SEND();
		VideoForward_Task();
		osDelay(5);
	}
}
InputData *get_selfaim_data(void)
{
	return &inputdata;
}
