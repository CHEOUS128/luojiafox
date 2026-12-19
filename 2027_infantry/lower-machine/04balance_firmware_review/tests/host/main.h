#pragma once
#include <stdint.h>
#include <stddef.h>
#define __packed __attribute__((packed))
typedef struct
{
    uint32_t CTRL, CYCCNT, DEMCR;
} test_clock_t;
extern test_clock_t test_clock;
#define DWT (&test_clock)
#define CoreDebug (&test_clock)
#define CoreDebug_DEMCR_TRCENA_Msk 1u
#define DWT_CTRL_CYCCNTENA_Msk 1u
#define SystemCoreClock 168000000u
