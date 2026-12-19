/**
  ****************************(C) COPYRIGHT 2019 DJI****************************
  * @file       oled_task.c/h
  * @brief      OLED show error value.oled屏幕显示错误码
  * @note
  * @history
  *  Version    Date            Author          Modification
  *  V1.0.0     Nov-11-2019     RM              1. done
  *
  ****************************(C) COPYRIGHT 2019 DJI****************************
  */
#ifndef OLED_TASK_H
#define OLED_TASK_H

/* 显示电量及设备状态，屏幕恢复在线时重新初始化。 */
void oled_task(void const *argument);

#endif
