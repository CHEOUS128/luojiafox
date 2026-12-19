#ifndef UART_TASK_H
#define UART_TASK_H

#include "robot_link_frames.h"

void uart_task(void const *pvParameters);
referee_data_t *get_referee_data(void);

#endif
