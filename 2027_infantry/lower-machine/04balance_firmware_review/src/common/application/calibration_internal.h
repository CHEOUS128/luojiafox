/* DJI calibration storage records, timings and board hooks. */
#ifndef CALIBRATION_INTERNAL_H
#define CALIBRATION_INTERNAL_H

#include "firmware_types.h"

/* 存储格式与设备顺序由两块板共用，完成标志位于每条记录的最后一个字节。 */
#define CALI_HEADER_WORDS 1
#define CALI_DONE_FLAG 0x55
#define CALI_FUNC_CMD_ON 1
#define CALI_FUNC_CMD_INIT 0

typedef enum
{
    CALI_HEAD = 0,
    CALI_GIMBAL = 1,
    CALI_GYRO = 2,
    CALI_ACC = 3,
    CALI_MAG = 4,
    CALI_LIST_LENGTH,
} cali_id_e;

typedef bool_t (*calibration_hook_t)(uint32_t *data, bool_t command);

typedef struct __attribute__((packed))
{
    uint8_t name[3];              //device name
    uint8_t cali_done;            //0x55 means has been calibrated
    uint8_t flash_len : 7;        /* 数据长度，单位为 32 位字 */
    uint8_t cali_cmd : 1;         /* 任务轮询时执行该项 */
    uint32_t *flash_buf;          /* 指向该项的内存副本 */
    calibration_hook_t cali_hook; /* 空回调表示仅保留存储槽 */
} cali_sensor_t;

//header device
typedef struct __attribute__((packed))
{
    uint8_t self_id;           // the "SELF_ID"
    uint16_t firmware_version; // set to the "FIRMWARE_VERSION"
    /* 沿用历史布局，温度与纬度存放在头记录中。 */
    int8_t temperature; // imu control temperature
    fp32 latitude;      // latitude
} head_cali_t;
//gimbal device
typedef struct
{
    uint16_t yaw_offset;
    uint16_t pitch_offset;
    fp32 yaw_max_angle;
    fp32 yaw_min_angle;
    fp32 pitch_max_angle;
    fp32 pitch_min_angle;
} gimbal_cali_t;
//gyro, accel, mag device
typedef struct
{
    fp32 offset[3]; //x,y,z
    fp32 scale[3];  //x,y,z
} imu_cali_t;

#endif
