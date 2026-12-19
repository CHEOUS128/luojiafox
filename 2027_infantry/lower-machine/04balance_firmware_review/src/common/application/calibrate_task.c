/* (C) COPYRIGHT 2019 DJI
 * 两板共用校准任务和存储格式。设备序号同时决定 Flash 中的记录顺序。 */
#include "calibrate_task.h"
#include "robot_board.h"
#if defined(ROBOT_BOARD_CHASSIS)
#include "can_service.h"
#else
#include "can_receive.h"
#endif
#include "calibration_internal.h"
#include <stddef.h>
#include <string.h>
#include "cmsis_os.h"

#include "bsp_buzzer.h"
#include "bsp_flash.h"

#include "remote_control.h"
#include "ins_task.h"

#define FLASH_USER_ADDR ADDR_FLASH_SECTOR_9
#define SELF_ID 0
#define FIRMWARE_VERSION 12345
#define CALI_TEMPERATURE_C 40
#define CALI_DEFAULT_LATITUDE_DEG 22.0f
_Static_assert(CALI_TEMPERATURE_C <= 45, "Gyro temperature exceeds calibration limit");

/* 任务每轮延时 1 tick。手势和蜂鸣器按执行次数计数，窗口按系统 tick 计时。 */
#define CALIBRATE_CONTROL_TIME 1
#define CALIBRATE_END_TICKS 20000
#define RC_CALI_BUZZER_MIDDLE_TICKS 10000
#define RC_CMD_HOLD_COUNT 2000
#define RC_CALI_BUZZER_CYCLE_COUNT 400
#define RC_CALI_BUZZER_PAUSE_COUNT 200
#define RC_CALI_THRESHOLD 600
#define GYRO_CALIBRATE_COUNT 20000

static void calibration_low_tone(void)
{
    buzzer_on(95, 10000);
}

static void calibration_high_tone(void)
{
    buzzer_on(31, 19999);
}

/* 旧记录依次存放数据、3 字节名称、1 字节完成标志，长度以字计算。 */
#define CALIBRATION_BYTES                                                                                    \
    (sizeof(head_cali_t) + sizeof(gimbal_cali_t) + 3 * sizeof(imu_cali_t) +                                  \
     CALI_LIST_LENGTH * sizeof(uint32_t))
_Static_assert(sizeof(head_cali_t) == 8 && sizeof(gimbal_cali_t) == 20 && sizeof(imu_cali_t) == 24,
               "Calibration payload layout changed");
_Static_assert(offsetof(cali_sensor_t, cali_done) == 3 && CALIBRATION_BYTES == 120,
               "Calibration record layout changed");

static void calibration_handle_rc_command(void);
static void cali_data_read(void);
static bool_t cali_data_write(void);

static bool_t cali_head_hook(uint32_t *cali, bool_t cmd); //header device cali function

#if defined(ROBOT_BOARD_CHASSIS)
static bool_t cali_gyro_hook(uint32_t *cali, bool_t cmd);
#endif

static bool_t cali_gimbal_hook(uint32_t *cali, bool_t cmd); //gimbal device cali function

#if INCLUDE_uxTaskGetStackHighWaterMark
uint32_t calibrate_task_stack;
#endif

static const RC_ctrl_t *calibrate_rc;            //remote control point
static _Alignas(uint32_t) head_cali_t head_cali; //head cali data
static gimbal_cali_t gimbal_cali;                //gimbal cali data
static imu_cali_t accel_cali;                    //accel cali data
static imu_cali_t gyro_cali;                     //gyro cali data
static imu_cali_t mag_cali;                      //mag cali data

static uint32_t flash_write_buf[CALIBRATION_BYTES / sizeof(uint32_t)];

cali_sensor_t cali_sensor[CALI_LIST_LENGTH];

/* 设备名、缓冲区、字数和回调在同一处登记，空回调仍占用原有存储槽位。 */
static const struct
{
    uint8_t name[3];
    uint32_t *data;
    uint8_t words;
    calibration_hook_t hook;
} records[CALI_LIST_LENGTH] = {
    [CALI_HEAD] = {"HD", (uint32_t *)&head_cali, sizeof(head_cali) / 4, cali_head_hook},
    [CALI_GIMBAL] = {"GM", (uint32_t *)&gimbal_cali, sizeof(gimbal_cali) / 4, cali_gimbal_hook},
    [CALI_GYRO] = {"GYR", (uint32_t *)&gyro_cali, sizeof(gyro_cali) / 4,
#if defined(ROBOT_BOARD_CHASSIS)
                   cali_gyro_hook
#else
                   NULL
#endif
    },
    [CALI_ACC] = {"ACC", (uint32_t *)&accel_cali, sizeof(accel_cali) / 4, NULL},
    [CALI_MAG] = {"MAG", (uint32_t *)&mag_cali, sizeof(mag_cali) / 4, NULL},
};

void calibrate_task(void const *pvParameters)
{
    calibrate_rc = get_remote_control_point();
    while (1)
    {
        calibration_handle_rc_command();
        for (uint8_t i = 0; i < CALI_LIST_LENGTH; ++i)
        {
            cali_sensor_t *sensor = &cali_sensor[i];
            if (!sensor->cali_cmd || !sensor->cali_hook)
                continue;
            if (!sensor->cali_hook(records[i].data, CALI_FUNC_CMD_ON))
                continue;

            memcpy(sensor->name, records[i].name, sizeof(sensor->name));
            sensor->cali_done = CALI_DONE_FLAG;
            sensor->cali_cmd = 0;
            /* 写入失败时撤销当前记录的完成标志，避免每个 tick 重复擦写。 */
            if (!cali_data_write())
                sensor->cali_done = 0;
        }
        osDelay(CALIBRATE_CONTROL_TIME);
#if INCLUDE_uxTaskGetStackHighWaterMark
        calibrate_task_stack = uxTaskGetStackHighWaterMark(NULL);
#endif
    }
}

int8_t get_control_temperature(void)
{
    return head_cali.temperature;
}

void get_flash_latitude(float *latitude)
{
    if (latitude == NULL)
    {
        return;
    }
    if (cali_sensor[CALI_HEAD].cali_done == CALI_DONE_FLAG)
    {
        *latitude = head_cali.latitude;
    }
    else
    {
        *latitude = CALI_DEFAULT_LATITUDE_DEG;
    }
}

static void calibration_handle_rc_command(void)
{
    enum
    {
        BEGIN_FLAG = 1,
        GIMBAL_FLAG,
        GYRO_FLAG,
        CHASSIS_FLAG
    };

    uint8_t i;
    static uint32_t rc_start_tick = 0;
    static uint16_t buzzer_time = 0;
    static uint16_t rc_cmd_time = 0;
    static uint8_t rc_action_flag = 0;

    /* 已有设备校准时，清除新命令的计时。 */
    for (i = 0; i < CALI_LIST_LENGTH; i++)
    {
        if (cali_sensor[i].cali_cmd)
        {
            buzzer_time = 0;
            rc_cmd_time = 0;
            rc_action_flag = 0;

            return;
        }
    }

    if (rc_action_flag == 0 && rc_cmd_time > RC_CMD_HOLD_COUNT)
    {
        rc_start_tick = xTaskGetTickCount();
        rc_action_flag = BEGIN_FLAG;
        rc_cmd_time = 0;
    }
    else if (rc_action_flag == GIMBAL_FLAG && rc_cmd_time > RC_CMD_HOLD_COUNT)
    {

        rc_action_flag = 0;
        rc_cmd_time = 0;
        cali_sensor[CALI_GIMBAL].cali_cmd = 1;
        buzzer_off();
    }
    else if (rc_action_flag == GYRO_FLAG && rc_cmd_time > RC_CMD_HOLD_COUNT)
    {

        rc_action_flag = 0;
        rc_cmd_time = 0;
        cali_sensor[CALI_GYRO].cali_cmd = 1;

        head_cali.temperature = CALI_TEMPERATURE_C;
        buzzer_off();
    }
    else if (rc_action_flag == CHASSIS_FLAG && rc_cmd_time > RC_CMD_HOLD_COUNT)
    {
        rc_action_flag = 0;
        rc_cmd_time = 0;

        //发送CAN重设ID命令到3508
        CAN_cmd_chassis_reset_ID();
        CAN_cmd_chassis_reset_ID();
        CAN_cmd_chassis_reset_ID();
        buzzer_off();
    }

    if (calibrate_rc->rc.ch[0] < -RC_CALI_THRESHOLD && calibrate_rc->rc.ch[1] < -RC_CALI_THRESHOLD &&
        calibrate_rc->rc.ch[2] > RC_CALI_THRESHOLD && calibrate_rc->rc.ch[3] < -RC_CALI_THRESHOLD &&
        switch_is_down(calibrate_rc->rc.s[0]) && switch_is_down(calibrate_rc->rc.s[1]) && rc_action_flag == 0)
    {

        //两个摇杆打成 \../,保持2s
        rc_cmd_time++;
    }
    else if (calibrate_rc->rc.ch[0] > RC_CALI_THRESHOLD && calibrate_rc->rc.ch[1] > RC_CALI_THRESHOLD &&
             calibrate_rc->rc.ch[2] < -RC_CALI_THRESHOLD && calibrate_rc->rc.ch[3] > RC_CALI_THRESHOLD &&
             switch_is_down(calibrate_rc->rc.s[0]) && switch_is_down(calibrate_rc->rc.s[1]) &&
             rc_action_flag != 0)
    {

        //两个摇杆打成'\/',保持2s
        rc_cmd_time++;
        rc_action_flag = GIMBAL_FLAG;
    }
    else if (calibrate_rc->rc.ch[0] > RC_CALI_THRESHOLD && calibrate_rc->rc.ch[1] < -RC_CALI_THRESHOLD &&
             calibrate_rc->rc.ch[2] < -RC_CALI_THRESHOLD && calibrate_rc->rc.ch[3] < -RC_CALI_THRESHOLD &&
             switch_is_down(calibrate_rc->rc.s[0]) && switch_is_down(calibrate_rc->rc.s[1]) &&
             rc_action_flag != 0)
    {

        //两个摇杆打成./\.,保持2s
        rc_cmd_time++;
        rc_action_flag = GYRO_FLAG;
    }
    else if (calibrate_rc->rc.ch[0] < -RC_CALI_THRESHOLD && calibrate_rc->rc.ch[1] > RC_CALI_THRESHOLD &&
             calibrate_rc->rc.ch[2] > RC_CALI_THRESHOLD && calibrate_rc->rc.ch[3] > RC_CALI_THRESHOLD &&
             switch_is_down(calibrate_rc->rc.s[0]) && switch_is_down(calibrate_rc->rc.s[1]) &&
             rc_action_flag != 0)
    {

        //两个摇杆打成/''\,保持2s
        rc_cmd_time++;
        rc_action_flag = CHASSIS_FLAG;
    }
    else
    {
        rc_cmd_time = 0;
    }

    const uint32_t now_tick = xTaskGetTickCount();

    if (now_tick - rc_start_tick > CALIBRATE_END_TICKS)
    {

        //超过20s,停止
        rc_action_flag = 0;
        return;
    }
    else if (now_tick - rc_start_tick > RC_CALI_BUZZER_MIDDLE_TICKS && rc_start_tick != 0 &&
             rc_action_flag != 0)
    {
        calibration_high_tone();
    }
    else if (now_tick - rc_start_tick > 0 && rc_start_tick != 0 && rc_action_flag != 0)
    {
        calibration_low_tone();
    }

    if (rc_action_flag != 0)
    {
        buzzer_time++;
    }

    if (buzzer_time > RC_CALI_BUZZER_CYCLE_COUNT && rc_action_flag != 0)
    {
        buzzer_time = 0;
    }
    if (buzzer_time > RC_CALI_BUZZER_PAUSE_COUNT && rc_action_flag != 0)
    {
        buzzer_off();
    }
}

void cali_param_init(void)
{
    uint8_t i = 0;

    for (i = 0; i < CALI_LIST_LENGTH; i++)
    {
        cali_sensor[i].flash_len = records[i].words;
        cali_sensor[i].flash_buf = records[i].data;
        cali_sensor[i].cali_hook = records[i].hook;
    }

    cali_data_read();

    for (i = 0; i < CALI_LIST_LENGTH; i++)
    {
        if (cali_sensor[i].cali_done == CALI_DONE_FLAG && cali_sensor[i].cali_hook != NULL)
            cali_sensor[i].cali_hook(records[i].data, CALI_FUNC_CMD_INIT);
    }
}

static void cali_data_read(void)
{
    uint32_t address = FLASH_USER_ADDR;
    for (uint8_t i = 0; i < CALI_LIST_LENGTH; ++i)
    {
        cali_sensor_t *sensor = &cali_sensor[i];
        flash_read(address, sensor->flash_buf, sensor->flash_len);
        address += sensor->flash_len * sizeof(uint32_t);

        uint32_t header;
        flash_read(address, &header, CALI_HEADER_WORDS);
        memcpy(sensor, &header, sizeof(header));
        address += sizeof(header);
        if (sensor->cali_done != CALI_DONE_FLAG && sensor->cali_hook != NULL)
            sensor->cali_cmd = 1;
    }
}

static bool_t cali_data_write(void)
{
    uint32_t *cursor = flash_write_buf;
    for (uint8_t i = 0; i < CALI_LIST_LENGTH; ++i)
    {
        const cali_sensor_t *sensor = &cali_sensor[i];
        memcpy(cursor, sensor->flash_buf, sensor->flash_len * sizeof(uint32_t));
        cursor += sensor->flash_len;
        memcpy(cursor, sensor, sizeof(uint32_t));
        cursor += CALI_HEADER_WORDS;
    }

    if (flash_erase_address(FLASH_USER_ADDR, 1) != 0)
        return 0;
    return flash_write_single_address(FLASH_USER_ADDR, flash_write_buf,
                                      CALIBRATION_BYTES / sizeof(uint32_t)) == 0;
}

static bool_t cali_head_hook(uint32_t *cali, bool_t cmd)
{
    head_cali_t *calibration = (head_cali_t *)cali;
    if (cmd == CALI_FUNC_CMD_INIT)
    {
        return 1;
    }
    calibration->self_id = SELF_ID;
    calibration->temperature = CALI_TEMPERATURE_C;

    calibration->firmware_version = FIRMWARE_VERSION;
    // 默认纬度
    calibration->latitude = CALI_DEFAULT_LATITUDE_DEG;

    return 1;
}

#if defined(ROBOT_BOARD_CHASSIS)
static bool_t cali_gyro_hook(uint32_t *cali, bool_t cmd)
{
    imu_cali_t *calibration = (imu_cali_t *)cali;
    if (cmd == CALI_FUNC_CMD_INIT)
    {
        ins_set_gyro_calibration(calibration->scale, calibration->offset);

        return 0;
    }
    else if (cmd == CALI_FUNC_CMD_ON)
    {
        static uint16_t count_time = 0;
        ins_calibrate_gyro(calibration->scale, calibration->offset, &count_time);
        if (count_time > GYRO_CALIBRATE_COUNT)
        {
            count_time = 0;
            buzzer_off();
            RC_restart(SBUS_RX_BUF_NUM);
            return 1;
        }
        else
        {
            RC_unable(); //disable the remote control to make robot no move
            calibration_low_tone();

            return 0;
        }
    }

    return 0;
}

#endif

/* 保留两板对该槽位的既有完成状态约定。 */
static bool_t cali_gimbal_hook(uint32_t *cali, bool_t cmd)
{
#if defined(ROBOT_BOARD_CHASSIS)
    return 1;
#else
    return 0;
#endif
}
