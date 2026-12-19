# Maintain source order for the existing link map. Paths are relative to the corresponding source root.
# The application and components on this board have private include paths.
set(board_sources
  "${board_dir}/module/gimbal_command.c"

  # Board support
  "${common_dir}/bsp/boards/bsp_can.c"
  "${board_dir}/bsp/boards/bsp_crc32.c"
  "${common_dir}/bsp/boards/bsp_delay.c"
  "${common_dir}/bsp/boards/bsp_flash.c"
  "${board_dir}/bsp/boards/bsp_fric.c"
  "${common_dir}/bsp/boards/bsp_imu_pwm.c"
  "${common_dir}/bsp/boards/bsp_i2c.c"
  "${board_dir}/bsp/boards/bsp_laser.c"
  "${common_dir}/bsp/boards/bsp_led.c"
  "${board_dir}/bsp/boards/bsp_rc.c"
  "${board_dir}/bsp/boards/bsp_rng.c"
  "${common_dir}/bsp/boards/bsp_spi.c"
  "${common_dir}/bsp/boards/bsp_usart.c"
  "${board_dir}/bsp/boards/bsp_servo_pwm.c"
  "${board_dir}/bsp/boards/bsp_dwt.c"
  "${board_dir}/bsp/boards/bsp_pwm.c"

  # Application and RTOS tasks
  "${board_dir}/application/communication/can_receive.c"
  "${common_dir}/application/detect_task.c"
  "${board_dir}/application/gimbal_task.c"
  "${common_dir}/application/calibrate_task.c"
  "${board_dir}/application/sensors/ins_task.c"
  "${board_dir}/application/display/referee.c"
  "${board_dir}/application/display/referee_usart_task.c"
  "${board_dir}/application/communication/remote_control.c"
  "${board_dir}/application/shoot.c"
  "${common_dir}/application/led_flow_task.c"
  "${board_dir}/application/servo_task.c"
  "${board_dir}/application/self_aim.c"
  "${board_dir}/application/communication/video_forward.c"
  "${board_dir}/application/communication/video_usb_mux.c"
  "${board_dir}/application/communication/uart_task.c"

  # Sensors
  "${board_dir}/components/devices/bmi088_driver.c"
  "${board_dir}/components/devices/bmi088_port.c"
  "${common_dir}/components/devices/ist8310_driver.c"
  "${common_dir}/components/devices/ist8310_port.c"

  # Algorithms and shared utilities
  "${board_dir}/components/controller/controller.c"
  "${board_dir}/components/algorithm/quaternion_ekf.c"
  "${board_dir}/components/algorithm/kalman_filter.c"
  "${common_dir}/components/algorithm/ahrs_middleware.c"
  "${board_dir}/components/algorithm/user_lib.c"
  "${common_dir}/components/algorithm/crc8_crc16.c"
  "${common_dir}/components/algorithm/fifo.c"

  # Default heap adapter and portable pool
  "${board_dir}/components/support/heap_allocator.c"
  "${board_dir}/components/support/heap_pool.c"

  # Shared controller and UI
  "${common_dir}/components/controller/pid.c"
  "${board_dir}/components/ui/rm_client_ui.c"
)

set(board_includes
  "${board_dir}/module"
  "${board_dir}/application"
  "${board_dir}/application/communication"
  "${board_dir}/application/display"
  "${board_dir}/application/sensors"
  "${board_dir}/config"
  "${board_dir}/components/controller"
  "${board_dir}/bsp/boards"
  "${board_dir}/components/devices"
  "${board_dir}/components/algorithm"
  "${board_dir}/components/support"
  "${board_dir}/components/ui"
  "${cube_dir}/Middlewares/ST/STM32_USB_Device_Library/Core/Inc"
  "${cube_dir}/Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc"
  "${rtos_dir}/include"
  "${rtos_dir}/portable/GCC/ARM_CM4F"
  "${rtos_dir}/CMSIS_RTOS")

set(board_checks)
