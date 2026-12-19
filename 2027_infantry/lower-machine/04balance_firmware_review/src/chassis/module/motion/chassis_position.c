#include "chassis_position.h"
#include <math.h>

#include "chassis_position_config.h"

float chassis_position_speed_request(float command_m_s)
{
    if (!isfinite(command_m_s) || fabsf(command_m_s) <= POSITION_COMMAND_DEADBAND_M_S)
        return 0.0f;
    return command_m_s;
}

static void release_position_hold(chassis_position_t *state, float distance_m)
{
    state->locked = 0u;
    state->braking = 0u;
    state->creep_time_s = 0.0f;
    state->stopped_time_s = 0.0f;
    state->reference_m = distance_m;
}

void chassis_position_step(chassis_position_t *state, const chassis_position_input_t *input)
{
    if (!input->allowed || !isfinite(input->distance_m) || !isfinite(input->dt_s) || input->dt_s <= 0.0f ||
        input->dt_s > 0.05f || !isfinite(input->command_speed_m_s) || !isfinite(input->measured_speed_m_s) ||
        chassis_position_speed_request(input->command_speed_m_s) != 0.0f)
    {
        release_position_hold(state, isfinite(input->distance_m) ? input->distance_m : 0.0f);
        return;
    }
    if (state->locked)
        return; /* 捕获后固定目标，不能每拍重新跟随实际位置。 */

    /* 滑行制动时允许参考跟随，但限制最大回拉距离。 */
    if (!state->braking)
    {
        state->braking = 1u;
        state->reference_m = input->distance_m;
    }
    state->reference_m = fmaxf(input->distance_m - POSITION_BRAKE_ERROR_LIMIT_M,
                               fminf(state->reference_m, input->distance_m + POSITION_BRAKE_ERROR_LIMIT_M));
    if (fabsf(input->measured_speed_m_s) <= POSITION_SETTLED_SPEED_M_S)
        state->stopped_time_s += input->dt_s;
    else
        state->stopped_time_s = 0.0f;

    /* 速度在原门限附近波动时走较慢的捕获路径。绝不按松杆总时长锁定。 */
    state->creep_time_s = fabsf(input->measured_speed_m_s) <= POSITION_CREEP_SPEED_M_S
                              ? state->creep_time_s + input->dt_s
                              : 0.0f;
    if (state->stopped_time_s >= POSITION_SETTLE_TIME_S || state->creep_time_s >= POSITION_CREEP_TIME_S)
    {
        state->reference_m = input->distance_m;
        state->locked = 1u;
    }
}
