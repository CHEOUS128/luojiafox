#ifndef BMI088DRIVER_H
#define BMI088DRIVER_H

#include "firmware_types.h"
#include "main.h"

typedef struct __attribute__((packed)) BMI088_RAW_DATA
{
    uint8_t status;
    int16_t accel[3];
    int16_t temp;
    int16_t gyro[3];
} bmi088_raw_data_t;

typedef struct BMI088_REAL_DATA
{
    uint8_t status;
    fp32 accel[3];
    fp32 temp;
    fp32 gyro[3];
    fp32 time;
} bmi088_real_data_t;


enum
{
    BMI088_NO_ERROR                     = 0x00,
    BMI088_ACC_PWR_CTRL_ERROR           = 0x01,
    BMI088_ACC_PWR_CONF_ERROR           = 0x02,
    BMI088_ACC_CONF_ERROR               = 0x03,
    BMI088_ACC_SELF_TEST_ERROR          = 0x04,
    BMI088_ACC_RANGE_ERROR              = 0x05,
    BMI088_INT1_IO_CTRL_ERROR           = 0x06,
    BMI088_INT_MAP_DATA_ERROR           = 0x07,
    BMI088_GYRO_RANGE_ERROR             = 0x08,
    BMI088_GYRO_BANDWIDTH_ERROR         = 0x09,
    BMI088_GYRO_LPM1_ERROR              = 0x0A,
    BMI088_GYRO_CTRL_ERROR              = 0x0B,
    BMI088_GYRO_INT3_INT4_IO_CONF_ERROR = 0x0C,
    BMI088_GYRO_INT3_INT4_IO_MAP_ERROR  = 0x0D,

    BMI088_SELF_TEST_ACCEL_ERROR        = 0x80,
    BMI088_SELF_TEST_GYRO_ERROR         = 0x40,
    BMI088_NO_SENSOR                    = 0xFF,
};





extern uint8_t BMI088_init(void);
extern bool_t bmi088_accel_self_test(void);
extern bool_t bmi088_gyro_self_test(void);
extern bool_t bmi088_accel_init(void);
extern bool_t bmi088_gyro_init(void);

extern void BMI088_accel_read_over(uint8_t *rx_buf, fp32 accel[3], fp32 *time);
extern void BMI088_gyro_read_over(uint8_t *rx_buf, fp32 gyro[3]);
extern void BMI088_temperature_read_over(uint8_t *rx_buf, fp32 *temperate);
extern void BMI088_read(fp32 gyro[3], fp32 accel[3], fp32 *temperate);
extern uint32_t get_BMI088_sensor_time(void);
extern fp32 get_BMI088_temperate(void);
extern void get_BMI088_gyro(int16_t gyro[3]);
extern void get_BMI088_accel(fp32 accel[3]);


extern void BMI088_read_gyro_who_am_i(void);
extern void BMI088_read_accel_who_am_i(void);

#endif
