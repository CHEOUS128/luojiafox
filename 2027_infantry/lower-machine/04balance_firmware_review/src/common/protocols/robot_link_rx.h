#ifndef ROBOT_LINK_RX_H
#define ROBOT_LINK_RX_H

#include "robot_link_frames.h"
#include "robot_board.h"
#include <string.h>

/* 每块板的收帧长度由对端发送类型决定，保留协议原有的对齐和填充。 */
#if defined(ROBOT_BOARD_CHASSIS)
typedef robot_command_frame_t robot_rx_frame_t;
#else
typedef robot_referee_frame_t robot_rx_frame_t;
#endif

typedef struct
{
    uint8_t bytes[sizeof(robot_rx_frame_t)];
    size_t used;
} robot_link_rx_t;

/* 仅串口接收回调推进状态。第二个帧头字节失配时丢弃当前两字节。
 * 载荷中允许出现帧头，只有收齐整个定长帧才写入输出。 */
static inline bool_t robot_link_rx_push(robot_link_rx_t *rx, uint8_t byte, robot_rx_frame_t *frame)
{
    if ((rx->used == 0 && byte != ROBOT_LINK_SOF1) || (rx->used == 1 && byte != ROBOT_LINK_SOF2))
    {
        rx->used = 0;
        return 0;
    }

    rx->bytes[rx->used++] = byte;
    if (rx->used < sizeof(rx->bytes))
        return 0;

    memcpy(frame, rx->bytes, sizeof(*frame));
    rx->used = 0;
    return 1;
}

#endif
