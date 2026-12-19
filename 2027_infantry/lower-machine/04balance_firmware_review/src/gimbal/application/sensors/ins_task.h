/**
 * @file    ins_task.h
 * @author  Wang Hongxi
 * @version V2.0.0
 * @date    2022/2/23
 * @brief   云台 IMU 的姿态、角速度和运动加速度接口。
 */

#ifndef __INS_TASK_H
#define __INS_TASK_H

#include <stdint.h>

/* 姿态数组和角速度数组的分量索引。 */
#define INS_GYRO_X_ADDRESS_OFFSET 0
#define INS_GYRO_Y_ADDRESS_OFFSET 1
#define INS_GYRO_Z_ADDRESS_OFFSET 2

#define INS_YAW_ADDRESS_OFFSET 0
#define INS_PITCH_ADDRESS_OFFSET 1
#define INS_ROLL_ADDRESS_OFFSET 2

/* 类型定义 */
typedef struct
{
    float q[4]; // 四元数估计值

    float Gyro[3];          // 角速度 序号为roll pitch yaw
    float Accel[3];         // 加速度
    float MotionAccel_b[3]; // 机体坐标加速度
    float MotionAccel_n[3]; // 绝对系加速度

    float AccelLPF; // 加速度低通滤波系数

    // 加速度在绝对系的向量表示
    float xn[3];
    float yn[3];
    float zn[3];

    float atanxz;
    float atanyz;

    // 位姿
    float Roll;
    float Pitch;
    float Yaw;
    float YawTotalAngle;
} INS_t;

/* 对外声明 */
extern INS_t INS;

/* 由 CubeMX 的启动代码和任务入口调用。 */
void INS_Init(void);
void INS_Task(void);

void ins_integrate_quaternion(float *q, float gx, float gy, float gz, float dt);
void ins_quaternion_to_euler(float *q, float *Yaw, float *Pitch, float *Roll);
void ins_euler_to_quaternion(float Yaw, float Pitch, float Roll, float *q);
void ins_body_to_earth(const float *vecBF, float *vecEF, const float *q);
void ins_earth_to_body(const float *vecEF, float *vecBF, const float *q);

extern const float *get_gyro_data_point(void);
/* 只读视图按 yaw、pitch、roll 排列，单位为度。 */
const float *ins_get_angles(void);
INS_t *ins_get_state(void);

#endif
