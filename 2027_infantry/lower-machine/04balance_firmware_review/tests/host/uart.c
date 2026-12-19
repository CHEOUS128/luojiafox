#include "robot_link_rx.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    robot_link_rx_t rx = {0};
    robot_rx_frame_t frame;
    memset(&frame, 0, sizeof frame);
#ifdef ROBOT_BOARD_CHASSIS
    assert(sizeof frame == 52);
#else
    assert(sizeof frame == 8);
#endif
    assert(!robot_link_rx_push(&rx, 0xaa, &frame));
    assert(!robot_link_rx_push(&rx, 0xaa, &frame));
    assert(!robot_link_rx_push(&rx, 0xff, &frame));
    assert(rx.used == 0);
    for (unsigned k = 0; k < 2000; k++)
    {
        unsigned char bytes[sizeof frame];
        for (size_t i = 0; i < sizeof frame; ++i)
        {
            bytes[i] = i == 0 ? 0xaa : i == 1 ? 0xff : (unsigned char)(i + k);
            assert(robot_link_rx_push(&rx, bytes[i], &frame) == (i + 1 == sizeof frame));
            if (i + 1 != sizeof frame)
                assert(frame.header.sof1 == 0);
        }
        assert(!memcmp(&frame, bytes, sizeof frame));
        memset(&frame, 0, sizeof frame);
    }
    printf("PASS UART %u bytes\n", (unsigned)sizeof frame);
}
