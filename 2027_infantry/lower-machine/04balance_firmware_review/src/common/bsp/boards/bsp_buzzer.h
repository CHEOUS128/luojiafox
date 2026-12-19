#ifndef BSP_BUZZER_H
#define BSP_BUZZER_H
#include "firmware_types.h"
/* 声音任务是 TIM4 的唯一写入者。旧校准任务通过下方两个接口申请和释放提示音。 */
void buzzer_render_hz(uint16_t hz);
extern void buzzer_on(uint16_t psc, uint16_t pwm);
extern void buzzer_off(void);

#endif
