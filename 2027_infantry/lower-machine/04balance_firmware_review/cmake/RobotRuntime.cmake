# One RTOS implementation, with FreeRTOSConfig.h supplied by the selected board.
set(ROBOT_RTOS_SOURCES
  "${rtos_dir}/croutine.c"
  "${rtos_dir}/event_groups.c"
  "${rtos_dir}/list.c"
  "${rtos_dir}/queue.c"
  "${rtos_dir}/stream_buffer.c"
  "${rtos_dir}/tasks.c"
  "${rtos_dir}/timers.c"
  "${rtos_dir}/CMSIS_RTOS/cmsis_os.c"
  "${rtos_dir}/portable/MemMang/heap_4.c"
  "${rtos_dir}/portable/GCC/ARM_CM4F/port.c")
