#include "buzzer_alarm_task.h"
#include "sound_player.h"
#include "bsp_buzzer.h"
#include "main.h"
#include "cmsis_os.h"
#include "robot_board.h"
#include "can.h"
#include "usart.h"

static volatile uint32_t led_updates;

void sound_led_heartbeat(void)
{
    /* 只有灯效任务写入。0 保留给从未运行的任务。 */
    uint32_t count = led_updates + 1u;
    led_updates = count ? count : 1u;
}

/* 只读当前错误状态。避免读取串口数据寄存器、清除标志或改动收发中断。 */
static uint32_t can_errors(const CAN_HandleTypeDef *bus, uint32_t rx, uint32_t tx)
{
    if (!bus->Instance)
        return 0;
    const uint32_t status = bus->Instance->ESR;
    const uint32_t receive = (status & CAN_ESR_REC) >> CAN_ESR_REC_Pos;
    const uint32_t transmit = (status & CAN_ESR_TEC) >> CAN_ESR_TEC_Pos;
    const uint32_t warning_count = 96u;
    uint32_t errors = 0;
    if (receive >= warning_count)
        errors |= rx;
    if (transmit >= warning_count || (status & CAN_ESR_BOFF))
        errors |= tx;
    return errors;
}

static bool dma_error(const DMA_HandleTypeDef *dma)
{
    const uint32_t mask = HAL_DMA_ERROR_TE | HAL_DMA_ERROR_FE | HAL_DMA_ERROR_DME | HAL_DMA_ERROR_TIMEOUT;
    return dma && (dma->ErrorCode & mask);
}

static uint32_t uart_errors(const UART_HandleTypeDef *port, uint32_t rx, uint32_t tx)
{
    if (!port->Instance)
        return 0;
    const uint32_t rx_mask = HAL_UART_ERROR_ORE | HAL_UART_ERROR_FE | HAL_UART_ERROR_NE | HAL_UART_ERROR_PE;
    uint32_t errors = 0;
    if ((port->ErrorCode & rx_mask) || dma_error(port->hdmarx))
        errors |= rx;
    if (dma_error(port->hdmatx))
        errors |= tx;
    return errors;
}

static uint32_t port_errors(void)
{
    return can_errors(&hcan1, SOUND_CAN1_RX, SOUND_CAN1_TX) |
           can_errors(&hcan2, SOUND_CAN2_RX, SOUND_CAN2_TX) |
           uart_errors(&huart1, SOUND_UART1_RX, SOUND_UART1_TX) |
           uart_errors(&huart3, SOUND_UART3_RX, SOUND_UART3_TX) |
           uart_errors(&huart6, SOUND_UART6_RX, SOUND_UART6_TX);
}

void buzzer_alarm_task(void const *argument)
{
    (void)argument;
    static sound_player_t player;
#if defined(ROBOT_BOARD_GIMBAL)
    const bool upper_board = true;
#else
    const bool upper_board = false;
#endif
    sound_player_init(&player, upper_board, HAL_GetTick());
    for (;;)
    {
        buzzer_render_hz(sound_player_step(&player, HAL_GetTick(), port_errors(), led_updates));
        osDelay(10);
    }
}
