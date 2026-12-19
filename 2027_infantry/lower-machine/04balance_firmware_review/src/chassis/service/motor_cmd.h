#ifndef MOTOR_CMD_H
#define MOTOR_CMD_H

#include "chassis_fwd.h"

void chassis_motor_init(void);
uint8_t chassis_motor_mit_ready_mask(uint8_t fresh_mask);
void chassis_motor_send(chassis_move_t *chassis);
#endif
