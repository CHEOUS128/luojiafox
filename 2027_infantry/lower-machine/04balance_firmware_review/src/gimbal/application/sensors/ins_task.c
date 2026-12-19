/**
 * @file    ins_task.c
 * @author  Wang Hongxi
 * @version V2.0.0
 * @date    2022/2/23
 * @brief   BMI088 安装校准、姿态估计与温控。
 */

#include "ins_task.h"
#include "bmi088_driver.h"
#include "controller.h"
#include "quaternion_ekf.h"
#include "bsp_pwm.h"

/**
 * @brief IMU 安装角与各轴比例校准参数
 */
typedef struct
{
    uint8_t flag;

    float scale[3];

    float Yaw;
    float Pitch;
    float Roll;
} IMU_Param_t;

/* 宏定义 */
#define X 0
#define Y 1
#define Z 2

/* 文件级声明 */
INS_t INS;
IMU_Param_t IMU_Param;
PID_t TempCtrl = {0};

const float xb[3] = {1, 0, 0};
const float yb[3] = {0, 1, 0};
const float zb[3] = {0, 0, 1};
float INS_angle[3] = {0, 0, 0}; /* Yaw、Pitch、Roll，单位 °，沿用 QEKF 输出。 */
uint32_t INS_DWT_Count = 0;
float RefTemp = 40;

/* 私有函数声明 */
static void imu_apply_mount_calibration(IMU_Param_t *param, float gyro[3], float accel[3]);
static void imu_update_temperature(void);

/* 函数实现 */
void INS_Init(void)
{
    IMU_Param.scale[X] = 1;
    IMU_Param.scale[Y] = 1;
    IMU_Param.scale[Z] = 1;
    IMU_Param.Yaw = 0;
    IMU_Param.Pitch = 0;
    IMU_Param.Roll = 0;
    IMU_Param.flag = 1;

    IMU_QuaternionEKF_Init(10, 0.001, 10000000, 1, 0);
    // imu heat init
    PID_Init(&TempCtrl, 2000, 300, 0, 1000, 20, 0, 0, 0, 0, 0, 0, 0);
    HAL_TIM_PWM_Start(&htim10, TIM_CHANNEL_1);

    INS.AccelLPF = 0.0085;
}

static void read_calibrated_imu(void)
{
    /* 先将 IMU 测量值转入机体系，再进行姿态估计和重力补偿。 */
    BMI088_Read(&BMI088);

    INS.Accel[X] = BMI088.Accel[Y];
    INS.Accel[Y] = -BMI088.Accel[X];
    INS.Accel[Z] = BMI088.Accel[Z];
    INS.Gyro[X] = BMI088.Gyro[Y];
    INS.Gyro[Y] = -BMI088.Gyro[X];
    INS.Gyro[Z] = BMI088.Gyro[Z];

    /* 应用安装方向和比例校准。 */
    imu_apply_mount_calibration(&IMU_Param, INS.Gyro, INS.Accel);

    /* 加速度投影角，单位为度。 */
    INS.atanxz = -atan2f(INS.Accel[X], INS.Accel[Z]) * 180 / PI;
    INS.atanyz = atan2f(INS.Accel[Y], INS.Accel[Z]) * 180 / PI;
}

static void update_motion_acceleration(float dt)
{
    const float gravity[3] = {0, 0, 9.81f};
    // 机体系基向量转换到导航坐标系，本例选取惯性系为导航系
    ins_body_to_earth(xb, INS.xn, INS.q);
    ins_body_to_earth(yb, INS.yn, INS.q);
    ins_body_to_earth(zb, INS.zn, INS.q);

    // 将重力从导航坐标系n转换到机体系b,随后根据加速度计数据计算运动加速度
    float gravity_b[3];
    ins_earth_to_body(gravity, gravity_b, INS.q);
    for (uint8_t i = 0; i < 3; i++) // 同样过一个低通滤波
    {
        INS.MotionAccel_b[i] = (INS.Accel[i] - gravity_b[i]) * dt / (INS.AccelLPF + dt) +
                               INS.MotionAccel_b[i] * INS.AccelLPF / (INS.AccelLPF + dt);
    }
    ins_body_to_earth(INS.MotionAccel_b, INS.MotionAccel_n, INS.q); // 转换回导航系n
}

static void publish_attitude(void)
{
    INS.Yaw = QEKF_INS.Yaw;
    INS.Pitch = QEKF_INS.Pitch;
    INS.Roll = QEKF_INS.Roll;
    INS_angle[0] = INS.Yaw;
    INS_angle[1] = INS.Pitch;
    INS_angle[2] = INS.Roll;
    INS.YawTotalAngle = QEKF_INS.YawTotalAngle;
}

/* FreeRTOS 入口每次调用推进一个采样周期，姿态与运动加速度使用同一个 dt。 */
void INS_Task(void)
{
    static uint32_t count = 0;
    const float dt = DWT_GetDeltaT(&INS_DWT_Count);
    read_calibrated_imu();
    IMU_QuaternionEKF_Update(INS.Gyro[X], INS.Gyro[Y], INS.Gyro[Z], INS.Accel[X], INS.Accel[Y], INS.Accel[Z],
                             dt);

    memcpy(INS.q, QEKF_INS.q, sizeof(QEKF_INS.q));

    update_motion_acceleration(dt);
    publish_attitude();

    /* 温控每两次采样更新一次。 */
    if ((count % 2) == 0)
    {
        imu_update_temperature();
    }

    count++;
}

/**
 * @brief Transform 3dvector from BodyFrame to EarthFrame
 * @param[1] vector in BodyFrame
 * @param[2] vector in EarthFrame
 * @param[3] quaternion
 */
void ins_body_to_earth(const float *vecBF, float *vecEF, const float *q)
{
    vecEF[0] = 2.0f * ((0.5f - q[2] * q[2] - q[3] * q[3]) * vecBF[0] +
                       (q[1] * q[2] - q[0] * q[3]) * vecBF[1] + (q[1] * q[3] + q[0] * q[2]) * vecBF[2]);

    vecEF[1] =
        2.0f * ((q[1] * q[2] + q[0] * q[3]) * vecBF[0] + (0.5f - q[1] * q[1] - q[3] * q[3]) * vecBF[1] +
                (q[2] * q[3] - q[0] * q[1]) * vecBF[2]);

    vecEF[2] = 2.0f * ((q[1] * q[3] - q[0] * q[2]) * vecBF[0] + (q[2] * q[3] + q[0] * q[1]) * vecBF[1] +
                       (0.5f - q[1] * q[1] - q[2] * q[2]) * vecBF[2]);
}

/**
 * @brief Transform 3dvector from EarthFrame to BodyFrame
 * @param[1] vector in EarthFrame
 * @param[2] vector in BodyFrame
 * @param[3] quaternion
 */
void ins_earth_to_body(const float *vecEF, float *vecBF, const float *q)
{
    vecBF[0] = 2.0f * ((0.5f - q[2] * q[2] - q[3] * q[3]) * vecEF[0] +
                       (q[1] * q[2] + q[0] * q[3]) * vecEF[1] + (q[1] * q[3] - q[0] * q[2]) * vecEF[2]);

    vecBF[1] =
        2.0f * ((q[1] * q[2] - q[0] * q[3]) * vecEF[0] + (0.5f - q[1] * q[1] - q[3] * q[3]) * vecEF[1] +
                (q[2] * q[3] + q[0] * q[1]) * vecEF[2]);

    vecBF[2] = 2.0f * ((q[1] * q[3] + q[0] * q[2]) * vecEF[0] + (q[2] * q[3] - q[0] * q[1]) * vecEF[1] +
                       (0.5f - q[1] * q[1] - q[2] * q[2]) * vecEF[2]);
}

/**
 * @brief reserved.用于修正IMU安装误差与标度因数误差,即陀螺仪轴和云台轴的安装偏移
 *
 *
 * @param param IMU参数
 * @param gyro  角速度
 * @param accel 加速度
 */
static void imu_apply_mount_calibration(IMU_Param_t *param, float gyro[3], float accel[3])
{
    static float lastYawOffset, lastPitchOffset, lastRollOffset;
    static float c_11, c_12, c_13, c_21, c_22, c_23, c_31, c_32, c_33;
    float cosPitch, cosYaw, cosRoll, sinPitch, sinYaw, sinRoll;

    if (fabsf(param->Yaw - lastYawOffset) > 0.001f || fabsf(param->Pitch - lastPitchOffset) > 0.001f ||
        fabsf(param->Roll - lastRollOffset) > 0.001f || param->flag)
    {
        cosYaw = arm_cos_f32(param->Yaw / 57.295779513f);
        cosPitch = arm_cos_f32(param->Pitch / 57.295779513f);
        cosRoll = arm_cos_f32(param->Roll / 57.295779513f);
        sinYaw = arm_sin_f32(param->Yaw / 57.295779513f);
        sinPitch = arm_sin_f32(param->Pitch / 57.295779513f);
        sinRoll = arm_sin_f32(param->Roll / 57.295779513f);

        // 1.yaw(alpha) 2.pitch(beta) 3.roll(gamma)
        c_11 = cosYaw * cosRoll + sinYaw * sinPitch * sinRoll;
        c_12 = cosPitch * sinYaw;
        c_13 = cosYaw * sinRoll - cosRoll * sinYaw * sinPitch;
        c_21 = cosYaw * sinPitch * sinRoll - cosRoll * sinYaw;
        c_22 = cosYaw * cosPitch;
        c_23 = -sinYaw * sinRoll - cosYaw * cosRoll * sinPitch;
        c_31 = -cosPitch * sinRoll;
        c_32 = sinPitch;
        c_33 = cosPitch * cosRoll;
        param->flag = 0;
    }
    float gyro_temp[3];
    for (uint8_t i = 0; i < 3; i++)
        gyro_temp[i] = gyro[i] * param->scale[i];

    gyro[X] = c_11 * gyro_temp[X] + c_12 * gyro_temp[Y] + c_13 * gyro_temp[Z];
    gyro[Y] = c_21 * gyro_temp[X] + c_22 * gyro_temp[Y] + c_23 * gyro_temp[Z];
    gyro[Z] = c_31 * gyro_temp[X] + c_32 * gyro_temp[Y] + c_33 * gyro_temp[Z];

    float accel_temp[3];
    for (uint8_t i = 0; i < 3; i++)
        accel_temp[i] = accel[i];

    accel[X] = c_11 * accel_temp[X] + c_12 * accel_temp[Y] + c_13 * accel_temp[Z];
    accel[Y] = c_21 * accel_temp[X] + c_22 * accel_temp[Y] + c_23 * accel_temp[Z];
    accel[Z] = c_31 * accel_temp[X] + c_32 * accel_temp[Y] + c_33 * accel_temp[Z];

    lastYawOffset = param->Yaw;
    lastPitchOffset = param->Pitch;
    lastRollOffset = param->Roll;
}

/**
 * @brief 温度控制
 */
static void imu_update_temperature(void)
{
    PID_Calculate(&TempCtrl, BMI088.Temperature, RefTemp);

    TIM_Set_PWM(&htim10, TIM_CHANNEL_1, float_constrain(float_rounding(TempCtrl.Output), 0, UINT32_MAX));
}

/* 独立的四元数积分工具。主观测流程使用 QEKF 更新。 */
void ins_integrate_quaternion(float *q, float gx, float gy, float gz, float dt)
{
    float qa, qb, qc;

    gx *= 0.5f * dt;
    gy *= 0.5f * dt;
    gz *= 0.5f * dt;
    qa = q[0];
    qb = q[1];
    qc = q[2];
    q[0] += (-qb * gx - qc * gy - q[3] * gz);
    q[1] += (qa * gx + qc * gz - q[3] * gy);
    q[2] += (qa * gy - qb * gz + q[3] * gx);
    q[3] += (qa * gz + qb * gy - qc * gx);
}

/**
 * @brief Convert quaternion to Euler angles
 */
void ins_quaternion_to_euler(float *q, float *Yaw, float *Pitch, float *Roll)
{
    *Yaw =
        atan2f(2.0f * (q[0] * q[3] + q[1] * q[2]), 2.0f * (q[0] * q[0] + q[1] * q[1]) - 1.0f) * 57.295779513f;
    *Pitch =
        atan2f(2.0f * (q[0] * q[1] + q[2] * q[3]), 2.0f * (q[0] * q[0] + q[3] * q[3]) - 1.0f) * 57.295779513f;
    *Roll = asinf(2.0f * (q[0] * q[2] - q[1] * q[3])) * 57.295779513f;
}

/**
 * @brief Convert Euler angles to quaternion
 */
void ins_euler_to_quaternion(float Yaw, float Pitch, float Roll, float *q)
{
    float cosPitch, cosYaw, cosRoll, sinPitch, sinYaw, sinRoll;
    Yaw /= 57.295779513f;
    Pitch /= 57.295779513f;
    Roll /= 57.295779513f;
    cosPitch = arm_cos_f32(Pitch / 2);
    cosYaw = arm_cos_f32(Yaw / 2);
    cosRoll = arm_cos_f32(Roll / 2);
    sinPitch = arm_sin_f32(Pitch / 2);
    sinYaw = arm_sin_f32(Yaw / 2);
    sinRoll = arm_sin_f32(Roll / 2);
    q[0] = cosPitch * cosRoll * cosYaw + sinPitch * sinRoll * sinYaw;
    q[1] = sinPitch * cosRoll * cosYaw - cosPitch * sinRoll * sinYaw;
    q[2] = sinPitch * cosRoll * sinYaw + cosPitch * sinRoll * cosYaw;
    q[3] = cosPitch * cosRoll * sinYaw - sinPitch * sinRoll * cosYaw;
}

/**
 * @brief 获取欧拉角, 0:yaw, 1:pitch, 2:roll 单位 °
 * @retval INS_angle的指针
 */
const float *ins_get_angles(void)
{
    return INS_angle;
}

INS_t *ins_get_state(void)
{
    return &INS;
}

const float *get_gyro_data_point(void)
{
    return INS.Gyro;
}
