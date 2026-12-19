# 函数改名对照

本表列出 2026-12-12 重构时调整的函数名，包括文件内的静态函数。按旧名称查找可迁移调试断点或外部调用。表中的源文件包含对应定义。

`flash_erase_address` 沿用原名，返回值改为 `int8_t`，成功为 0，失败为 -1。`flash_write_range` 的结束地址是允许写入的最后一个字地址，长度以 32 位字计。

| 旧名称 | 新名称 | 源文件 |
| --- | --- | --- |
| `Get_battery_voltage` | `battery_voltage_get` | [chassis/battery_voltage_task.c](../src/chassis/application/power/battery_voltage_task.c) |
| `RC_cmd_to_calibrate` | `calibration_handle_rc_command` | [common/calibrate_task.c](../src/common/application/calibrate_task.c) |
| `chassisClimbAllowsPositionHold` | `chassis_climb_allows_position_hold` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `chassisClimbGetState` | `chassis_climb_get_state` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `chassisClimbLengthOnly` | `chassis_climb_is_length_only` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `chassisClimbProcess` | `chassis_climb_update` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `chassisCollisionIsActive` | 直接判断 `chassis_collision.state != COLLISION_IDLE` | [chassis/chassis_motion.c](../src/chassis/module/motion/chassis_motion.c) |
| `chassisCollisionProcess` | `chassis_collision_update` | [chassis/chassis_collision.c](../src/chassis/module/behavior/chassis_collision.c) |
| `Chassis_Status_Detect` | `chassis_contact_update` | [chassis/chassis_contact.c](../src/chassis/module/estimation/chassis_contact.c) |
| `chassisControlCalculate` | `chassis_control_calculate` | [chassis/chassis_control.c](../src/chassis/module/control/chassis_control.c) |
| `chassisControlLegAngleReference` | `chassis_control_get_leg_angle_reference` | [chassis/chassis_control.c](../src/chassis/module/control/chassis_control.c) |
| `chassisControlInit` | `chassis_control_init` | [chassis/chassis_control.c](../src/chassis/module/control/chassis_control.c) |
| `chassisControlMap` | `chassis_control_map` | [chassis/chassis_control.c](../src/chassis/module/control/chassis_control.c) |
| `chassisIsBalancingOnGround` | `chassis_is_balancing_on_ground` | [chassis/chassis_mode.c](../src/chassis/module/behavior/chassis_mode.c) |
| `chassisIsEnabledOnGround` | `chassis_is_enabled_on_ground` | [chassis/chassis_mode.c](../src/chassis/module/behavior/chassis_mode.c) |
| `chassisModeInit` | `chassis_mode_init` | [chassis/chassis_mode.c](../src/chassis/module/behavior/chassis_mode.c) |
| `chassisModeSetTargets` | `chassis_mode_set_targets` | [chassis/chassis_mode.c](../src/chassis/module/behavior/chassis_mode.c) |
| `chassisModeUpdate` | `chassis_mode_update` | [chassis/chassis_mode.c](../src/chassis/module/behavior/chassis_mode.c) |
| `chassisMotionUpdate` | `chassis_motion_update` | [chassis/chassis_motion.c](../src/chassis/module/motion/chassis_motion.c) |
| `chassisMotorSend` | `chassis_motor_send` | [chassis/motor_cmd.c](../src/chassis/service/motor_cmd.c) |
| `chassisObserverInit` | `chassis_observer_init` | [chassis/chassis_observer.c](../src/chassis/module/estimation/chassis_observer.c) |
| `chassisObserverUpdate` | `chassis_observer_update` | [chassis/chassis_observer.c](../src/chassis/module/estimation/chassis_observer.c) |
| `chassisRecoveryApply` | `chassis_recovery_apply` | [chassis/chassis_recovery.c](../src/chassis/module/behavior/chassis_recovery.c) |
| `chassisRecoveryBalanceScale` | `chassis_recovery_balance_scale` | [chassis/chassis_recovery.c](../src/chassis/module/behavior/chassis_recovery.c) |
| `chassisRecoveryIsActive` | `chassis_recovery_is_active` | [chassis/chassis_recovery.c](../src/chassis/module/behavior/chassis_recovery.c) |
| `chassisRecoveryJointTorqueLimit` | `chassis_recovery_joint_torque_limit` | [chassis/chassis_recovery.c](../src/chassis/module/behavior/chassis_recovery.c) |
| `chassisRecoveryUpdate` | `chassis_recovery_update` | [chassis/chassis_recovery.c](../src/chassis/module/behavior/chassis_recovery.c) |
| `ChassisVelocityKF_Get` | `chassis_velocity_kf_get` | [chassis/kalman_service.c](../src/chassis/service/kalman_service.c) |
| `ChassisVelocityKF_Init` | `chassis_velocity_kf_init` | [chassis/kalman_service.c](../src/chassis/service/kalman_service.c) |
| `ChassisVelocityKF_SetStationary` | `chassis_velocity_kf_set_stationary` | [chassis/kalman_service.c](../src/chassis/service/kalman_service.c) |
| `ChassisVelocityKF_Update` | `chassis_velocity_kf_update` | [chassis/kalman_service.c](../src/chassis/service/kalman_service.c) |
| `climbClamp` | `fp32_constrain`（公共限幅） | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `climbConditionHold` | `climb_condition_hold` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `climbEnterAbort` | `climb_enter_abort` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `climbEnterReturn` | `climb_enter_return` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `climbEnterState` | `climb_enter_state` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `climbReleasePositionLock` | 并入 `chassis_climb_update` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `climbReset` | `climb_reset` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `climbSetLegLength` | `climb_set_leg_length` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `climbSetLegTargets` | `climb_set_leg_targets` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `climbSmoothLength` | `climb_smooth_length` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `climbTimePassed` | 并入 `climb_condition_hold` | [chassis/chassis_climb.c](../src/chassis/module/behavior/chassis_climb.c) |
| `get_next_flash_address` | `flash_next_sector_address` | [common/bsp_flash.c](../src/common/bsp/boards/bsp_flash.c) |
| `ger_sector` | `flash_sector_for_address` | [common/bsp_flash.c](../src/common/bsp/boards/bsp_flash.c) |
| `flash_write_muli_address` | `flash_write_range` | [common/bsp_flash.c](../src/common/bsp/boards/bsp_flash.c) |
| `imu_cali_slove` | `imu_apply_calibration` | [chassis/ins_task.c](../src/chassis/application/sensors/ins_task.c) |
| `IMU_Param_Correction` | `imu_apply_mount_calibration` | [gimbal/ins_task.c](../src/gimbal/application/sensors/ins_task.c) |
| `IMU_Temperature_Ctrl` | `imu_update_temperature` | [gimbal/ins_task.c](../src/gimbal/application/sensors/ins_task.c) |
| `BodyFrameToEarthFrame` | `ins_body_to_earth` | [gimbal/ins_task.c](../src/gimbal/application/sensors/ins_task.c) |
| `INS_cali_gyro` | `ins_calibrate_gyro` | [chassis/ins_task.c](../src/chassis/application/sensors/ins_task.c) |
| `EarthFrameToBodyFrame` | `ins_earth_to_body` | [gimbal/ins_task.c](../src/gimbal/application/sensors/ins_task.c) |
| `EularAngleToQuaternion` | `ins_euler_to_quaternion` | [gimbal/ins_task.c](../src/gimbal/application/sensors/ins_task.c) |
| `get_INS_angle_point` | `ins_get_angles` | [chassis/ins_task.c](../src/chassis/application/sensors/ins_task.c)、[gimbal/ins_task.c](../src/gimbal/application/sensors/ins_task.c) |
| `get_INS_quat_point` | `ins_get_quaternion` | [chassis/ins_task.c](../src/chassis/application/sensors/ins_task.c) |
| `get_INS` | `ins_get_state` | [gimbal/ins_task.c](../src/gimbal/application/sensors/ins_task.c) |
| `QuaternionUpdate` | `ins_integrate_quaternion` | [gimbal/ins_task.c](../src/gimbal/application/sensors/ins_task.c) |
| `QuaternionToEularAngle` | `ins_quaternion_to_euler` | [gimbal/ins_task.c](../src/gimbal/application/sensors/ins_task.c) |
| `INS_set_cali_gyro` | `ins_set_gyro_calibration` | [chassis/ins_task.c](../src/chassis/application/sensors/ins_task.c) |
| `ist8310_GPIO_init` | `ist8310_gpio_init` | [common/ist8310_port.c](../src/common/components/devices/ist8310_port.c) |
| `ist8310_IIC_read_single_reg` | `ist8310_read_register` | [common/ist8310_port.c](../src/common/components/devices/ist8310_port.c) |
| `ist8310_IIC_read_muli_reg` | `ist8310_read_registers` | [common/ist8310_port.c](../src/common/components/devices/ist8310_port.c) |
| `ist8310_RST_H` | `ist8310_reset_high` | [common/ist8310_port.c](../src/common/components/devices/ist8310_port.c) |
| `ist8310_RST_L` | `ist8310_reset_low` | [common/ist8310_port.c](../src/common/components/devices/ist8310_port.c) |
| `ist8310_IIC_write_single_reg` | `ist8310_write_register` | [common/ist8310_port.c](../src/common/components/devices/ist8310_port.c) |
| `ist8310_IIC_write_muli_reg` | `ist8310_write_registers` | [common/ist8310_port.c](../src/common/components/devices/ist8310_port.c) |
| `OLED_check_ack` | `oled_check_ack` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_com_reset` | `oled_com_reset` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_display_off` | `oled_display_off` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_display_on` | `oled_display_on` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_draw_line` | `oled_draw_line` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_draw_point` | `oled_draw_point` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_init` | `oled_init` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_LOGO` | `oled_logo` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_operate_gram` | `oled_operate_gram` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_printf` | `oled_printf` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_refresh_gram` | `oled_refresh_gram` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_set_pos` | `oled_set_pos` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_show_char` | `oled_show_char` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_show_graphic` | `oled_show_graphic` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `OLED_show_string` | `oled_show_string` | [chassis/oled.c](../src/chassis/components/devices/oled.c) |
| `quatToFullPitch` | `quaternion_to_full_pitch` | [chassis/ins_task.c](../src/chassis/application/sensors/ins_task.c) |
| `chassis_set_mode` | 合入 `chassis_mode_update` | [chassis/chassis_mode.c](../src/chassis/module/behavior/chassis_mode.c) |
| `chassis_mode_change_control_transit` | 合入 `chassis_mode_update` | [chassis/chassis_mode.c](../src/chassis/module/behavior/chassis_mode.c) |
| `Supportive_Force_Calculate` | `update_support_forces` | [chassis/chassis_contact.c](../src/chassis/module/estimation/chassis_contact.c) |

## 底盘字段迁移

`522dbc5` 到 `ffa7e2e` 保留了 `chassis_move` 的 1,944 字节布局。对照 ELF 调试信息，`chassis_move`、`chassis_posture_info_t`、`torque_info_t`、`chassis_reference_t` 共 146 个原有成员的偏移一致。新版 ELF 的绝对地址仍可能变化。

| 原字段 | 当前推荐字段 | 兼容性 |
| --- | --- | --- |
| `yaw_angle_sett` | `yaw_ref_rad` | 同一存储的别名，航向目标镜像，rad |
| `forque_L` / `forque_R` | `projected_force_left_n` / `projected_force_right_n` | 同一存储的别名，投影力，N |

保留全局变量 `climbContext`。若监视窗口使用以下内部成员，需要更新字段路径。`climbContext.state` 和阶段编号保持不变。

| 旧成员 | 新成员 |
| --- | --- |
| `stateTick` / `conditionTick` | `state_start_ms` / `condition_start_ms` |
| `normalLegLength` / `motionStartLength` | `normal_length_m` / `motion_start_m` |
| `abortHoldLength` | `abort_hold_m` |
| `lastLengthSetL` / `lastLengthSetR` | `last_left_m` / `last_right_m` |
| `returnStartLengthL` / `returnStartLengthR` | `return_left_m` / `return_right_m` |
| `lengthTargetValid` / `riserDetected` / `lastCommand` | `target_valid` / `riser_detected` / `last_command` |

`motor_cmd_task` 的定义与声明移至 [set_power_task.c](../src/chassis/application/power/set_power_task.c) 与同名头文件。删除未注册且函数体为空的 `send_setpower_task`。原电机分组发送入口保留在 [motor_cmd.c](../src/chassis/service/motor_cmd.c)。

## 本轮接口与调试字段

`c40eb75` 到 `b8ab371` 新增 10 个目标来源枚举。底盘 ELF 中 `chassis_move` 从 1,944 字节增至 1,952 字节。比对 ARMClang 的 DWARF，`chassis_move`、`chassis_posture_info_t`、`torque_info_t` 与 `chassis_reference_t` 合计 149 个旧成员偏移未变。若外部工具按固定字节数读取整个对象，应更新长度，并重新加载本次生成的 ELF。

| 历史名 | 推荐写法 |
| --- | --- |
| `leg_L_length_pid`、`leg_R_length_pid`、`chassis_roll_pid` | `controllers.left_length`、`controllers.right_length`、`controllers.roll` |
| `swing_velocity_active`、`swing_rate_L`、`swing_rate_R` | `swing.active`、`swing.left_rad_s`、`swing.right_rad_s` |
| `foot_speed_KF`、`foot_distance_K` | 姿态结构的 `speed_m_s`、`distance_m` |
| `CONSTACTING_LEGS`、`CONSTACTING_LEGS_2` | `RETRACTING_LEGS`、`RETRACTING_AFTER_EXTENSION`，保留旧宏与编号 |
| `CHASSIS_TASK_INIT_TIME`、`WHEEL_RADIUS` | `CHASSIS_TASK_INIT_MS`、`CHASSIS_WHEEL_RADIUS_M` |
| `JOINT_TORQUE_LIMIT`、`MAX_FOOT_OUTPUT` | `CHASSIS_JOINT_LIMIT_NM`、`WHEEL_OUTPUT_LIMIT_NM` |
| `FEED_f`、`FORWARD_TORQUE` | `LEG_SUPPORT_FEEDFORWARD_N`、`LEG_FORWARD_TORQUE_NM` |
| `MAX_ACCL`、`MAX_ACCL_JOINT` | `WHEEL_MOTION_LIMIT_NM`、`JOINT_MOTION_LIMIT_NM` |

旧结构字段与新名称共用存储。编译期配置宏按表中名称迁移。`chassis_reference.c/.h` 从 `module/control/` 移到 `module/state/`。模式、恢复与控制的调用示例见 [chassis_step.c](../src/chassis/application/runtime/chassis_step.c)，启动及离线回放使用 `chassis_step_init`。
