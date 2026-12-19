/**
  ****************************(C) COPYRIGHT 2019 DJI****************************
  * @file       battery_voltage_task.c/h
  * @brief      24v power voltage ADC task, get voltage and calculate electricity
  *             percentage.24电源电压ADC任务,获取电压并且计算电量百分比.
  * @note       when power is not derectly link to delelopment, please change VOLTAGE_DROP
  *             当电源不直连开发板,请修改VOLTAGE_DROP
  * @history
  *  Version    Date            Author          Modification
  *  V1.0.0     Nov-11-2019     RM              1. done
  *
  ****************************(C) COPYRIGHT 2019 DJI****************************
  */
#ifndef BATTERY_VOLTAGE_TASK_H
#define BATTERY_VOLTAGE_TASK_H

#include "firmware_types.h"

/* 通过板载 ADC 周期采样，并更新电池电压与电量估计。 */
void battery_voltage_task(void const *argument);

/* 返回最近一次采样的估计电量，范围 0 至 100。 */
uint16_t get_battery_percentage(void);

/* 返回经过供电压降补偿的电压，单位 V。 */
float battery_voltage_get(void);

#endif
