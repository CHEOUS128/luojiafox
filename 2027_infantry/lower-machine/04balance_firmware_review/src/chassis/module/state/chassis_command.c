#include "chassis_command.h"
#include "chassis_config.h"
#include <math.h>
#include <stdint.h>

static uint8_t valid_motion(const chassis_data_t *frame)
{
    return frame->chassis_mode <= CHASSIS_MODE_INIT && isfinite(frame->vx_set) && isfinite(frame->vy_set) &&
           isfinite(frame->wz_set) && isfinite(frame->high_set) && frame->jump_flag <= 1u &&
           frame->climb_flag <= 1u && frame->recovery_flag <= 1u;
}

void chassis_command_update(chassis_command_t *command, chassis_link_status_t *status,
                            const chassis_data_t *frame, uint32_t sequence, uint32_t received_ms,
                            uint32_t now_ms)
{
    uint8_t accepted = 0u;
    if (sequence != status->sequence)
    {
        status->sequence = sequence;
        if (valid_motion(frame) && (uint32_t)(now_ms - received_ms) <= CHASSIS_COMMAND_TIMEOUT_MS)
        {
            *command = (chassis_command_t){frame->vx_set,     frame->vy_set,        frame->wz_set,
                                           frame->high_set,   frame->chassis_mode,  frame->jump_flag,
                                           frame->climb_flag, frame->recovery_flag, frame->auto_flag};
            accepted = 1u;
            status->seen = 1u;
            status->last_valid_ms = received_ms;
        }
        else
        {
            ++status->invalid_frames;
            /* 即使其他字段损坏，仍接受明确的关闭请求。 */
            if (frame->chassis_mode == CHASSIS_MODE_OFF || frame->chassis_mode == CHASSIS_MODE_DEBUG)
                *command = (chassis_command_t){0};
        }
    }

    status->age_ms = status->seen ? now_ms - status->last_valid_ms : UINT32_MAX;
    if ((accepted || status->fresh) && status->age_ms <= CHASSIS_COMMAND_TIMEOUT_MS)
    {
        status->fresh = 1u;
        return;
    }
    if (status->fresh)
        ++status->timeout_events;
    status->fresh = 0u;
    /* 不用通信超时直接切断平衡支撑。丢弃平移、旋转和动作请求，保持原高度。 */
    *command = (chassis_command_t){
        .high_set = command->high_set, .chassis_mode = command->chassis_mode, .auto_flag = 1u};
}
