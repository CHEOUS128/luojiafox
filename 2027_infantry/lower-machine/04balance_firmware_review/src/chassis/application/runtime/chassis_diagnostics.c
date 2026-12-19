#include "chassis_diagnostics.h"
#include "can_service.h"
#include "chassis_types.h"
#include "chassis_recovery.h"
#include "chassis_observer.h"
#include "main.h"

volatile chassis_timing_t chassis_timing;
static uint32_t start_cycles, send_cycles, cycles_per_us;
static uint8_t have_period;
static chassis_recovery_stage_e previous_stage;
static uint32_t last_ms, entry_ms;

void chassis_timing_init(void)
{
    chassis_timing = (chassis_timing_t){0};
    start_cycles = send_cycles = have_period = 0u;
    previous_stage = REC_IDLE;
    last_ms = entry_ms = 0u;
    chassis_startup_trace.count = chassis_startup_trace.next = 0u;
    /* 不清零 CYCCNT，调试器及其他任务可能也在读。控制 dt 仍来自 RTOS。 */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    cycles_per_us = SystemCoreClock / 1000000u;
    chassis_timing.clock_enabled = cycles_per_us && (DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk);
}

void chassis_timing_begin(void)
{
    if (!chassis_timing.clock_enabled)
        return;
    const uint32_t now = DWT->CYCCNT;
    if (have_period)
    {
        const uint32_t us = (now - start_cycles) / cycles_per_us;
        chassis_timing.period_us = us;
        if (!chassis_timing.samples || us < chassis_timing.min_us)
            chassis_timing.min_us = us;
        if (us > chassis_timing.max_us)
            chassis_timing.max_us = us;
        if (us > CHASSIS_PERIOD_BUDGET_US)
            ++chassis_timing.over_budget;
        const uint32_t bounds[] = {3000, 4000, 5000, 6000, 10000};
        unsigned bin = 0;
        while (bin < 5 && us > bounds[bin])
            ++bin;
        ++chassis_timing.histogram[bin];
        ++chassis_timing.samples;
    }
    have_period = 1u;
    start_cycles = now;
}

void chassis_timing_before_send(void)
{
    if (!chassis_timing.clock_enabled)
        return;
    send_cycles = DWT->CYCCNT;
    chassis_timing.compute_us = (send_cycles - start_cycles) / cycles_per_us;
    if (chassis_timing.compute_us > chassis_timing.max_compute_us)
        chassis_timing.max_compute_us = chassis_timing.compute_us;
}

/* 只记录最近一次起立。约每 10 ms 采一拍，阶段变化强制采样；退出后冻结。
 * 指令是映射后的请求值，实际入队还需结合就绪掩码和 CAN 失败计数判断。 */
_Static_assert(sizeof(recovery_sample_t) == 76 && sizeof(chassis_startup_trace_t) == 38920,
               "Update tools/chassis/startup_csv.py when changing the trace layout");
volatile chassis_startup_trace_t chassis_startup_trace;

static void record_recovery(const chassis_move_t *chassis, uint8_t mit_mask)
{
    const chassis_recovery_stage_e stage = chassis_recovery_stage();
    if (stage != previous_stage)
        entry_ms = chassis->cycle_ms;
    const uint8_t dense = stage == REC_SYNC || (stage == REC_RETRACT && chassis->cycle_ms - entry_ms < 150u);
    if (stage == previous_stage &&
        (stage == REC_IDLE || stage == REC_WAIT || (!dense && chassis->cycle_ms - last_ms < 10u)))
        return;
    if (stage == REC_SYNC && (previous_stage == REC_IDLE || previous_stage == REC_WAIT))
        chassis_startup_trace.count = chassis_startup_trace.next = 0u;
    const chassis_posture_info_t *p = &chassis->chassis_posture_info;
    uint8_t pending = 0u, speed = 0u;
    for (unsigned i = 0; i < 4; ++i)
    {
        if (CAN_dm_control_mode_pending(i + 1))
            pending |= 1u << i;
        if (CAN_dm_control_mode(i + 1) == DM_CONTROL_SPEED)
            speed |= 1u << i;
    }
    chassis_startup_trace.samples[chassis_startup_trace.next] = (recovery_sample_t){
        .ms = chassis->cycle_ms,
        .rejected = chassis_can_stats.tx_rejected[0],
        .length_m = {p->chassis_posture_L.leg_length, p->chassis_posture_R.leg_length},
        .reference_m = {chassis->reference.left_m, chassis->reference.right_m},
        .angle_rad = {p->chassis_posture_L.leg_angle, p->chassis_posture_R.leg_angle},
        .request_nm = {chassis->joint_motor_1.torque_out, chassis->joint_motor_2.torque_out,
                       chassis->joint_motor_3.torque_out, chassis->joint_motor_4.torque_out},
        .feedback_nm = {chassis->joint_motor_1.torque_get, chassis->joint_motor_2.torque_get,
                        chassis->joint_motor_3.torque_get, chassis->joint_motor_4.torque_get},
        .pending_mask = pending,
        .speed_mask = speed,
        .state = {chassis_joint_status.state[0], chassis_joint_status.state[1], chassis_joint_status.state[2],
                  chassis_joint_status.state[3]},
        .stage = stage,
        .mit_mask = mit_mask,
        .fresh_mask = chassis_joint_status.fresh_mask,
        .speed_mode = chassis->swing_velocity_active};
    chassis_startup_trace.next = (chassis_startup_trace.next + 1u) % CHASSIS_TRACE_CAPACITY;
    if (chassis_startup_trace.count < CHASSIS_TRACE_CAPACITY)
        ++chassis_startup_trace.count;
    previous_stage = stage;
    last_ms = chassis->cycle_ms;
}

static void update_send_duration(void)
{
    if (!chassis_timing.clock_enabled)
        return;
    chassis_timing.send_us = (DWT->CYCCNT - send_cycles) / cycles_per_us;
    if (chassis_timing.send_us > chassis_timing.max_send_us)
        chassis_timing.max_send_us = chassis_timing.send_us;
}

/* 先结束发送耗时统计，避免把波形复制计入 CAN 等待时间。 */
void chassis_diagnostics_finish(const chassis_move_t *chassis, uint8_t mit_mask)
{
    update_send_duration();
    record_recovery(chassis, mit_mask);
}
