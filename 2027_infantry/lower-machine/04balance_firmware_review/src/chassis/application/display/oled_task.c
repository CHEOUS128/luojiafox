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
#include "oled_task.h"
#include "oled_assets.h"
#include "main.h"
#include "oled.h"

#include "cmsis_os.h"
#include "detect_task.h"
#include "battery_voltage_task.h"

#define OLED_CONTROL_TIME 10
#define REFRESH_RATE 10

static void poll_display(void)
{
    if (oled_check_ack())
        detect_hook(OLED_TOE);
}

static void draw_status(const error_t *errors)
{
    static const char names[][4] = {"GYR", "ACC", "MAG", "REF"};
    oled_operate_gram(PEN_CLEAR);
    oled_show_graphic(0, 1, &battery_box);

    const uint16_t percent = get_battery_percentage();
    const uint8_t column = percent < 10 ? 9 : (percent < 100 ? 6 : 3);
    oled_printf(column, 2, "%d", percent);
    oled_show_string(90, 30, "DBUS");
    oled_show_graphic(115, 30, &check_box[errors[DBUS_TOE].error_exist]);

    for (uint8_t i = CHASSIS_MOTOR1_TOE; i <= TRIGGER_MOTOR_TOE; ++i)
    {
        const uint8_t col = ((i - 1) * 32) % 128;
        const uint8_t row = 18 + (i - 1) / 4 * 12;
        oled_show_char(col, row, 'M');
        oled_show_char(col + 6, row, '0' + i);
        oled_show_graphic(col + 12, row, &check_box[errors[i].error_exist]);
    }

    for (uint8_t i = BOARD_GYRO_TOE; i <= REFEREE_TOE; ++i)
    {
        const uint8_t col = (i * 32) % 128;
        const uint8_t row = 18 + i / 4 * 12;
        oled_show_string(col, row, names[i - BOARD_GYRO_TOE]);
        oled_show_graphic(col + 18, row, &check_box[errors[i].error_exist]);
    }
    oled_refresh_gram();
}

void oled_task(void const *argument)
{
    const error_t *errors = get_error_list_point();
    uint8_t last_error = 0;
    uint8_t refresh_tick = 0;
    oled_init();
    oled_logo();
    for (uint8_t i = 0; i < 100; ++i)
    {
        poll_display();
        osDelay(OLED_CONTROL_TIME);
    }

    while (1)
    {
        poll_display();
        const uint8_t error = toe_is_error(OLED_TOE);
        if (last_error && !error)
            oled_init();

        /* 离线时暂停刷新计数，恢复后先初始化屏幕。 */
        if (!error && ++refresh_tick > configTICK_RATE_HZ / (OLED_CONTROL_TIME * REFRESH_RATE))
        {
            refresh_tick = 0;
            draw_status(errors);
        }
        last_error = error;
        osDelay(OLED_CONTROL_TIME);
    }
}
