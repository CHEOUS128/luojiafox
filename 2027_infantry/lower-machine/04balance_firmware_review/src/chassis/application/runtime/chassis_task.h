#ifndef CHASSIS_TASK_H
#define CHASSIS_TASK_H

#include "chassis_fwd.h"

void chassis_task(void const *pvParameters);
extern chassis_move_t chassis_move;
extern float chassis_control_dt_s; /* 两次任务循环起点的时间差，单位 s。 */
#endif
