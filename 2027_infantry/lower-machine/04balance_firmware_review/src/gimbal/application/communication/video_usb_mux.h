#ifndef VIDEO_USB_MUX_H
#define VIDEO_USB_MUX_H

#include <stdint.h>

/* One USB producer. Control stays on the board's existing SP/CRC protocol;
 * the callback validates it before publishing an InputData snapshot. */
typedef void (*video_usb_control_handler_t)(const uint8_t *frame, uint16_t length);
void video_usb_mux_reset(void);
void video_usb_mux_feed(const uint8_t *data, uint16_t length,
                        uint16_t control_bytes, video_usb_control_handler_t control);

#endif
