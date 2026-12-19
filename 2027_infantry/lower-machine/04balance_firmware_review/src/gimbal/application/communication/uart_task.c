#include "uart_task.h"
#include "robot_link_rx.h"
#include "string.h"
#include "gimbal_task.h"
#include "usart.h"
#include "cmsis_os.h"
#include "can_receive.h"

uart_data_t uart_data;
chassis_data_t *chassis_data_get;
static robot_link_rx_t link_rx;
static uint8_t rx_byte;
referee_data_t referee_data;

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance != USART1)
        return;

    robot_link_rx_push(&link_rx, rx_byte, &referee_data);
    HAL_UART_Receive_IT(&huart1, &rx_byte, 1);
}

void uart_task(void const *pvParameters)
{
    uart_data.header.sof1 = ROBOT_LINK_SOF1;
    uart_data.header.sof2 = ROBOT_LINK_SOF2;
    chassis_data_get = get_chassis_data_point();
    HAL_UART_Receive_IT(&huart1, &rx_byte, 1);
    while (1)
    {
        memcpy((uint8_t *)&(uart_data.send_chassis_data), chassis_data_get, sizeof(chassis_data_t));
        HAL_UART_Transmit_DMA(&huart1, (uint8_t *)&uart_data, sizeof(uart_data_t));
        osDelay(10);
    }
}

referee_data_t *get_referee_data(void)
{
    return &referee_data;
}
