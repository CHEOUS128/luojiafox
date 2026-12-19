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
#include "battery_voltage_task.h"
#include "main.h"
#include "cmsis_os.h"

#include "bsp_adc.h"
#include "user_lib.h"

#define VOLTAGE_DROP 0.00f /* 电源线压降补偿，单位 V。 */

static fp32 calc_battery_percentage(float voltage);

fp32 battery_voltage;
fp32 electricity_percentage;

/* 参考电压校准完成后每 100 ms 更新一次电池读数。 */
void battery_voltage_task(void const *argument)
{
    osDelay(1000);
    //use inner 1.2v to calbrate
    init_vrefint_reciprocal();
    while (1)
    {
        battery_voltage = get_battery_voltage() + VOLTAGE_DROP;
        electricity_percentage = calc_battery_percentage(battery_voltage);
        osDelay(100);
    }
}

/* 分段拟合电压与电量的关系，返回值限制在 [0, 1]。 */
static fp32 calc_battery_percentage(float voltage)
{
    fp32 percentage;
    fp32 voltage_2 = voltage * voltage;
    fp32 voltage_3 = voltage_2 * voltage;

    if (voltage < 19.5f)
    {
        percentage = 0.0f;
    }
    else if (voltage < 21.9f)
    {
        percentage = 0.005664f * voltage_3 - 0.3386f * voltage_2 + 6.765f * voltage - 45.17f;
    }
    else if (voltage < 25.5f)
    {
        percentage = 0.02269f * voltage_3 - 1.654f * voltage_2 + 40.34f * voltage - 328.4f;
    }
    else
    {
        percentage = 1.0f;
    }
    if (percentage < 0.0f)
    {
        percentage = 0.0f;
    }
    else if (percentage > 1.0f)
    {
        percentage = 1.0f;
    }
    return percentage;
}

uint16_t get_battery_percentage(void)
{
    return (uint16_t)(electricity_percentage * 100.0f);
}

float battery_voltage_get(void)
{
    return battery_voltage;
}
