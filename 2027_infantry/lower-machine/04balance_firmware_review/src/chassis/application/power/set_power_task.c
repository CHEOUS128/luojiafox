#include "set_power_task.h"
#include "chassis_task.h"
#include "chassis_types.h"
#include "cmsis_os.h"
#include "referee.h"

/* 保留 FreeRTOS 注册名。此任务只维护超级电容数据，关节发送由底盘任务负责。 */
void motor_cmd_task(void const *pvParameters)
{
    osDelay(500);
    chassis_move.super_power.enableDCDC = 1;
    chassis_move.super_power.systemRestart = 0;
    chassis_move.super_power.useNewFeedbackMessage = 1;
    chassis_move.super_power.enableActiveChargingLimit = 1;
    while (1)
    {
        chassis_move.super_power.refereePowerLimit = robot_state.chassis_power_limit;
        chassis_move.super_power.refereeEnergyBuffer = power_heat_data.buffer_energy;
        chassis_move.super_power.activeChargingLimitRatio = 80;
        osDelay(1);
    }
}
