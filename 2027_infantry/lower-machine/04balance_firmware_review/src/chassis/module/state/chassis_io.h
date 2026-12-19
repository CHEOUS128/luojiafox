#ifndef CHASSIS_IO_H
#define CHASSIS_IO_H

#include "chassis_reference.h"
#include "chassis_command.h"
#include "pid.h"

/* 与设备无关的闭环状态和输出。控制与恢复共用同一组 PID 积分历史。 */
typedef struct
{
    pid_type_def left_length, right_length, roll;
} chassis_pid_bank_t;

typedef struct
{
    uint8_t active;
    float left_rad_s, right_rad_s;
} chassis_swing_t;

/* 数组下标 0..3 对应关节 1..4。速度与轮端请求以左右侧为序。 */
typedef struct
{
    float joint_nm[4];
    float left_wheel_nm, right_wheel_nm;
    float left_rate_rad_s, right_rate_rad_s;
    uint8_t velocity_mode;
} chassis_output_t;
#endif
