#ifndef UART_RECEIVE_H
#define UART_RECEIVE_H

#include "robot_link_frames.h"
#include "chassis_command.h"

extern chassis_link_status_t chassis_link_status;
void uart_sample_motion(chassis_command_t *command);

/* 最近收到的完整板间指令帧。 */
extern uart_data_t uart_data;

void uart_start_task(void const *pvParameters);
const chassis_data_t *get_Uart_Chassisdata_point(void);

#endif
