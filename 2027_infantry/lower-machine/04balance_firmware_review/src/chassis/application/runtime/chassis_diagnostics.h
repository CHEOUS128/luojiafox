#ifndef CHASSIS_DIAGNOSTICS_H
#define CHASSIS_DIAGNOSTICS_H

#include "chassis_fwd.h"

typedef struct
{
    uint32_t samples, period_us, min_us, max_us, over_budget;
    uint32_t compute_us, max_compute_us, send_us, max_send_us;
    uint32_t histogram[6]; /* 周期上界依次为 3、4、5、6、10 ms，末桶为更长周期 */
    uint8_t clock_enabled;
} chassis_timing_t;
extern volatile chassis_timing_t chassis_timing;

#define CHASSIS_TRACE_CAPACITY 512u
typedef struct
{
    uint32_t ms, rejected;
    float length_m[2], reference_m[2], angle_rad[2], request_nm[4];
    uint8_t stage, mit_mask, fresh_mask, speed_mode;
    uint8_t pending_mask, speed_mask, state[4];
    float feedback_nm[4];
} recovery_sample_t;

typedef struct
{
    uint32_t next, count;
    recovery_sample_t samples[CHASSIS_TRACE_CAPACITY];
} chassis_startup_trace_t;
extern volatile chassis_startup_trace_t chassis_startup_trace;

void chassis_timing_init(void);
void chassis_timing_begin(void);
void chassis_timing_before_send(void);
void chassis_diagnostics_finish(const chassis_move_t *chassis, uint8_t mit_mask);

#endif
