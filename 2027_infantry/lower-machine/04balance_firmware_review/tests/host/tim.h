#pragma once
#include <stdint.h>

typedef struct
{
    uint32_t PSC, ARR, CCR3, EGR;
} test_timer_t;

typedef struct
{
    test_timer_t *Instance;
} test_timer_handle_t;

extern test_timer_handle_t htim4;
#define TIM_EGR_UG 1u
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)
uint32_t HAL_GetTick(void);
uint32_t HAL_RCC_GetPCLK1Freq(void);
