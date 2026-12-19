#include "uart_receive.h"
#include "robot_link_rx.h"
#include "usart.h"
#include "cmsis_os.h"
#include "referee.h"
#include <string.h>

static robot_link_rx_t link_rx;
static uint8_t rx_byte;
uart_data_t uart_data;
static volatile uint32_t chassisPacketTickMs = 0u;
static volatile uint32_t packet_sequence;
chassis_link_status_t chassis_link_status;
volatile uint32_t chassis_uart_arm_errors, chassis_uart_rx_errors;

static void arm_receiver(void)
{
    if (HAL_UART_Receive_IT(&huart1, &rx_byte, 1) != HAL_OK)
        ++chassis_uart_arm_errors;
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance != USART1)
        return;
    ++chassis_uart_rx_errors;
    link_rx.used = 0u;
    if (huart->RxState == HAL_UART_STATE_READY)
        arm_receiver();
}

/* USART1 的抢占优先级为 5，受 FreeRTOS 临界区屏蔽。只在复制时屏蔽中断。 */
void uart_sample_motion(chassis_command_t *command)
{
    chassis_data_t frame;
    taskENTER_CRITICAL();
    frame = uart_data.receive_chassis_data;
    const uint32_t sequence = packet_sequence;
    const uint32_t received_ms = chassisPacketTickMs;
    taskEXIT_CRITICAL();
    chassis_command_update(command, &chassis_link_status, &frame, sequence, received_ms, HAL_GetTick());
}

shoot_data_t *shoot_data_get;
/*发送数据结构体*/
referee_data_t referee_data;

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance != USART1)
        return;

    if (robot_link_rx_push(&link_rx, rx_byte, &uart_data))
    {
        chassisPacketTickMs = HAL_GetTick();
        ++packet_sequence;
    }
    arm_receiver();
}

void uart_start_task(void const *pvParameters)
{
    referee_data.header.sof1 = ROBOT_LINK_SOF1;
    referee_data.header.sof2 = ROBOT_LINK_SOF2;
    arm_receiver();
    while (1)
    {
        get_shoot_speed(&referee_data.shoot_speed);
        HAL_UART_Transmit(&huart1, (uint8_t *)&referee_data, sizeof(referee_data_t), 100);
        osDelay(100);
    }
}

const chassis_data_t *get_Uart_Chassisdata_point(void)
{
    return &uart_data.receive_chassis_data;
}
