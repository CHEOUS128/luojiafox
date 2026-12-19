/**
  ****************************(C) COPYRIGHT 2019 DJI****************************
  * @file       detect_task.c/h
  * @brief      detect error task, judged by receiving data time. provide detect
                hook function, error exist function.
  *             检测错误任务， 通过接收数据时间来判断.提供 检测钩子函数,错误存在函数.
  * @note
  * @history
  *  Version    Date            Author          Modification
  *  V1.0.0     Dec-26-2018     RM              1. done
  *  V1.1.0     Nov-11-2019     RM              1. add oled, gyro accel and mag sensors
  *
  */
#include "robot_board.h"
#include "detect_task.h"
#include "cmsis_os.h"

#define DETECT_TASK_INIT_TIME 57
#define DETECT_CONTROL_TIME 10

static void detect_init(uint32_t time);

/* 末项为全局离线标志，设备下标只覆盖前 ERROR_LIST_LENGTH 项。 */
error_t error_list[ERROR_LIST_LENGTH + 1];

#if INCLUDE_uxTaskGetStackHighWaterMark
uint32_t detect_task_stack;
#endif

void detect_task(void const *pvParameters)
{
    detect_init(xTaskGetTickCount());
    vTaskDelay(DETECT_TASK_INIT_TIME);

    while (1)
    {
        const uint32_t system_time = xTaskGetTickCount();
        error_list[ERROR_LIST_LENGTH].is_lost = 0;
        error_list[ERROR_LIST_LENGTH].error_exist = 0;

        for (int i = 0; i < ERROR_LIST_LENGTH; i++)
        {
            if (error_list[i].enable == 0)
            {
                continue;
            }

            if (system_time - error_list[i].new_time > error_list[i].set_offline_time)
            {
                if (error_list[i].error_exist == 0)
                {
                    error_list[i].is_lost = 1;
                    error_list[i].error_exist = 1;
                    error_list[i].lost_time = system_time;
                }

                error_list[ERROR_LIST_LENGTH].is_lost = 1;
                error_list[ERROR_LIST_LENGTH].error_exist = 1;
                if (error_list[i].solve_lost_fun != NULL)
                {
                    error_list[i].solve_lost_fun();
                }
            }
            /* 恢复通信后，等在线时间达到门限再采信数据。 */
            else if (system_time - error_list[i].work_time < error_list[i].set_online_time)
            {
                error_list[i].is_lost = 0;
                error_list[i].error_exist = 1;
            }
            else
            {
                error_list[i].is_lost = 0;
                error_list[i].error_exist = error_list[i].data_is_error;
                if (error_list[i].new_time > error_list[i].last_time)
                {
                    error_list[i].frequency =
                        configTICK_RATE_HZ / (fp32)(error_list[i].new_time - error_list[i].last_time);
                }
            }
        }

        vTaskDelay(DETECT_CONTROL_TIME);
#if INCLUDE_uxTaskGetStackHighWaterMark
        detect_task_stack = uxTaskGetStackHighWaterMark(NULL);
#endif
    }
}

bool_t toe_is_error(uint8_t toe)
{
    return (error_list[toe].error_exist == 1);
}

void detect_hook(uint8_t toe)
{
    error_list[toe].last_time = error_list[toe].new_time;
    error_list[toe].new_time = xTaskGetTickCount();

    if (error_list[toe].is_lost)
    {
        error_list[toe].is_lost = 0;
        error_list[toe].work_time = error_list[toe].new_time;
    }

    if (error_list[toe].data_is_error_fun != NULL)
    {
        if (error_list[toe].data_is_error_fun())
        {
            error_list[toe].error_exist = 1;
            error_list[toe].data_is_error = 1;

            if (error_list[toe].solve_data_error_fun != NULL)
            {
                error_list[toe].solve_data_error_fun();
            }
        }
        else
        {
            error_list[toe].data_is_error = 0;
        }
    }
    else
    {
        error_list[toe].data_is_error = 0;
    }
}

const error_t *get_error_list_point(void)
{
    return error_list;
}

static void detect_init(uint32_t time)
{
    /* 表项按设备枚举指定，避免新增设备时错位。时间单位为 RTOS tick。 */
    static const struct
    {
        uint16_t offline_ticks;
        uint16_t online_ticks;
        uint16_t priority;
    } set_item[ERROR_LIST_LENGTH] = {
#if defined(ROBOT_BOARD_GIMBAL)
        [DBUS_TOE] = {1000, 40, 15},
#else
        [DBUS_TOE] = {30, 40, 15},
#endif
        [CHASSIS_MOTOR1_TOE] = {10, 10, 11}, [CHASSIS_MOTOR2_TOE] = {10, 10, 10},
        [CHASSIS_MOTOR3_TOE] = {10, 10, 9},  [CHASSIS_MOTOR4_TOE] = {10, 10, 8},
        [YAW_GIMBAL_MOTOR_TOE] = {2, 3, 14}, [PITCH_GIMBAL_MOTOR_TOE] = {2, 3, 13},
        [TRIGGER_MOTOR_TOE] = {10, 10, 12},  [BOARD_GYRO_TOE] = {2, 3, 7},
        [BOARD_ACCEL_TOE] = {5, 5, 7},       [BOARD_MAG_TOE] = {40, 200, 7},
        [REFEREE_TOE] = {100, 100, 5},       [RM_IMU_TOE] = {10, 10, 7},
        [OLED_TOE] = {100, 100, 1},
    };

    for (uint8_t i = 0; i < ERROR_LIST_LENGTH; i++)
    {
        error_list[i].set_offline_time = set_item[i].offline_ticks;
        error_list[i].set_online_time = set_item[i].online_ticks;
        error_list[i].priority = set_item[i].priority;
        error_list[i].data_is_error_fun = NULL;
        error_list[i].solve_lost_fun = NULL;
        error_list[i].solve_data_error_fun = NULL;

        error_list[i].enable = 1;
        error_list[i].error_exist = 1;
        error_list[i].is_lost = 1;
        error_list[i].data_is_error = 1;
        error_list[i].frequency = 0.0f;
        error_list[i].new_time = time;
        error_list[i].last_time = time;
        error_list[i].lost_time = time;
        error_list[i].work_time = time;
    }
}
