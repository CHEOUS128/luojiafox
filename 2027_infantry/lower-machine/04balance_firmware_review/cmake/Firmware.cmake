set(ROBOT_BOARD "chassis" CACHE STRING "Robot board: chassis or gimbal")
set_property(CACHE ROBOT_BOARD PROPERTY STRINGS chassis gimbal)
if(NOT ROBOT_BOARD MATCHES "^(chassis|gimbal)$")
  message(FATAL_ERROR "Unknown ROBOT_BOARD=${ROBOT_BOARD}; choose chassis or gimbal")
endif()
set(firmware_name "${ROBOT_BOARD}_firmware")
set(board_dir "${CHASSIS_ROOT}/src/${ROBOT_BOARD}")
set(common_dir "${CHASSIS_ROOT}/src/common")
set(rtos_dir "${CHASSIS_ROOT}/third_party/freertos/Source")
include("${CMAKE_CURRENT_LIST_DIR}/RobotRuntime.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/CubeMxSources.cmake")
add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/startup_stm32f407xx.o"
  COMMAND "${CHASSIS_ARMASM}" --cpu Cortex-M4.fp.sp --apcs=interwork
    "${CHASSIS_ROOT}/platform/stm32f407/startup_stm32f407xx.s"
    -o "${CMAKE_BINARY_DIR}/startup_stm32f407xx.o"
  DEPENDS "${CHASSIS_ROOT}/platform/stm32f407/startup_stm32f407xx.s" VERBATIM)
set(startup "${CMAKE_BINARY_DIR}/startup_stm32f407xx.o")
set_source_files_properties("${startup}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
# Both manifests populate board_sources and board_includes in link/search order.
if(ROBOT_BOARD STREQUAL "gimbal")
  include("${CMAKE_CURRENT_LIST_DIR}/GimbalSources.cmake")
else()
  include("${CMAKE_CURRENT_LIST_DIR}/ChassisSources.cmake")
endif()

# Legacy scripts build this target by name. OUTPUT_NAME selects the board artifact.
add_executable(chassis_firmware
  ${cube_sources}
  ${board_sources}
  "${common_dir}/bsp/boards/bsp_buzzer.c"
  "${common_dir}/application/sound/buzzer_alarm_task.c"
  "${common_dir}/application/sound/sound_player.c"
  "${common_dir}/application/sound/sound_score.c"
  ${ROBOT_RTOS_SOURCES}
  "${startup}"
  ${board_checks}
  "${CHASSIS_ROOT}/platform/stm32f407/robot_link_layout_checks.c")

if(ROBOT_BOARD STREQUAL "chassis")
  set(CHASSIS_PROFILE "balance_04" CACHE STRING "Vehicle calibration under src/chassis/config/profiles")
  if(NOT CHASSIS_PROFILE MATCHES "^[A-Za-z0-9_]+$" OR
     NOT EXISTS "${board_dir}/config/profiles/${CHASSIS_PROFILE}.h")
    message(FATAL_ERROR "Unknown chassis profile: ${CHASSIS_PROFILE}")
  endif()
  message(STATUS "Chassis profile: ${CHASSIS_PROFILE}")
  target_compile_definitions(chassis_firmware PRIVATE
    CHASSIS_PROFILE_HEADER="profiles/${CHASSIS_PROFILE}.h")
endif()

target_include_directories(chassis_firmware PRIVATE
  ${board_includes}
  "${board_include}" "${hal_root}/Inc" "${hal_root}/Inc/Legacy"
  "${common_dir}/application"
  "${common_dir}/application/sound"
  "${common_dir}/include"
  "${common_dir}/protocols"
  "${common_dir}/bsp/boards"
  "${common_dir}/components/devices"
  "${common_dir}/components/controller"
  "${common_dir}/components/algorithm"
  "${common_dir}/components/algorithm/Include"
  "${CHASSIS_ROOT}/third_party/cmsis/Device/ST/STM32F4xx/Include"
  "${CHASSIS_ROOT}/third_party/cmsis/Include")
string(TOUPPER "${ROBOT_BOARD}" board_macro)
target_compile_definitions(chassis_firmware PRIVATE
  ROBOT_BOARD_${board_macro}=1 ARM_MATH_CM4 ARM_MATH_MATRIX_CHECK ARM_MATH_ROUNDING
  USE_HAL_DRIVER STM32F407xx __FPU_PRESENT=1U)
target_link_libraries(chassis_firmware PRIVATE
  "${common_dir}/components/algorithm/AHRS.lib"
  "${common_dir}/components/algorithm/arm_cortexM4lf_math.lib")
target_compile_options(chassis_firmware PRIVATE -include "${common_dir}/include/robot_board.h")
set_target_properties(chassis_firmware PROPERTIES OUTPUT_NAME "${firmware_name}")
# Keep source lines and variable types available in Ozone, including Release builds.
target_compile_options(chassis_firmware PRIVATE -std=gnu11 -g)
set(scatter "${CHASSIS_ROOT}/platform/stm32f407/stm32f407ig.sct")
target_link_options(chassis_firmware PRIVATE --scatter=${scatter}
  # Keep RW section sizes equal to runtime RAM spans for debugger write validation.
  --datacompressor=off
  --map --info=sizes,totals --list=${CMAKE_BINARY_DIR}/${firmware_name}.map)
set_property(TARGET chassis_firmware APPEND PROPERTY LINK_DEPENDS "${scatter}")
add_custom_command(TARGET chassis_firmware POST_BUILD
  COMMAND "${CHASSIS_FROMELF}" --i32combined "--output=${CMAKE_BINARY_DIR}/${firmware_name}.hex" "$<TARGET_FILE:chassis_firmware>"
  COMMAND "${CHASSIS_FROMELF}" --bin "--output=${CMAKE_BINARY_DIR}/${firmware_name}.bin" "$<TARGET_FILE:chassis_firmware>"
  VERBATIM)
message(STATUS "balance_robot: board=${ROBOT_BOARD}, output=${firmware_name}")
