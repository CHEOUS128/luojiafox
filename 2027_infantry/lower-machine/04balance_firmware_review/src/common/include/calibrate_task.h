/* (C) COPYRIGHT 2019 DJI */
#ifndef CALIBRATE_TASK_H
#define CALIBRATE_TASK_H

#include <stdint.h>

/* 从 Flash 读取各设备的标定参数。 */
void cali_param_init(void);
/* 温控目标，单位为摄氏度。 */
int8_t get_control_temperature(void);
/* 将保存的纬度写入调用方提供的变量。 */
void get_flash_latitude(float *latitude);
/* FreeRTOS 周期任务入口。 */
void calibrate_task(void const *pvParameters);

#endif
