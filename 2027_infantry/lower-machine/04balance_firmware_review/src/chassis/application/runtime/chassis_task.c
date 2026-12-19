#include "chassis_task.h"
#include "chassis_types.h"
#include "ins_task.h"
#include "chassis_step.h"
#include "chassis_observer.h"
#include "chassis_diagnostics.h"
#include "motor_cmd.h"
#include "uart_receive.h"
#include "FreeRTOS.h"
#include "task.h"

_Static_assert(configTICK_RATE_HZ == 1000, "Chassis timers require a 1 ms RTOS tick");

chassis_move_t chassis_move;
float chassis_control_dt_s;
#if INCLUDE_uxTaskGetStackHighWaterMark
uint32_t chassis_high_water;
#endif

/* 上电只执行一次，先准备驱动，再建立状态和反馈。 */
static void chassis_init(chassis_move_t *chassis)
{
    vTaskDelay(CHASSIS_TASK_INIT_MS);
    chassis_motor_init();
    chassis->chassis_data_ = get_Uart_Chassisdata_point();
    chassis_step_init(chassis);
    chassis->chassis_INS_angle = ins_get_angles();
    chassis->chassis_INS_gyro = get_gyro_data_point();
    chassis->chassis_INS_accel = get_accel_data_point();
    chassis_observer_init(chassis);
    chassis_timing_init();
}

/* 任务负责周期和硬件收发。控制算法的阅读入口是 chassis_step()。 */
void chassis_task(void const *pvParameters)
{
    chassis_move_t *const chassis = &chassis_move;
    chassis_init(chassis);
    TickType_t last_tick = xTaskGetTickCount();

    while (1)
    {
        /* 周期包含上一轮通信与调度耗时。 */
        chassis_timing_begin();
        const TickType_t now = xTaskGetTickCount();
        chassis_control_dt_s = (float)(now - last_tick) / configTICK_RATE_HZ;
        last_tick = now;
        chassis->cycle_ms = now;

        /* 采集本拍输入，计算一次，分组发送一次。 */
        uart_sample_motion(&chassis->command);
        chassis_odometry.imu_fresh = ins_feedback_fresh(CHASSIS_SENSOR_FRESH_MS);
        chassis_observer_update(chassis, chassis_control_dt_s);
        const uint8_t ready = chassis_motor_mit_ready_mask(chassis_joint_status.fresh_mask);
        chassis_step(chassis, chassis_control_dt_s, ready, chassis_link_status.fresh);

        chassis_timing_before_send();
        chassis_motor_send(chassis);
        chassis_diagnostics_finish(chassis, ready);

        vTaskDelay(CHASSIS_CONTROL_TIME_MS);
#if INCLUDE_uxTaskGetStackHighWaterMark
        chassis_high_water = uxTaskGetStackHighWaterMark(NULL);
#endif
    }
}
