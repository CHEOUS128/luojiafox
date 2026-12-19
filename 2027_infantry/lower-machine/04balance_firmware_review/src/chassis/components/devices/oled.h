/**
 ***************************************(C) COPYRIGHT 2018 DJI***************************************
 * @file       oled.h
 * @brief      the head file of oled.c ,define the I2C address of oled ,declare function of oled
 * @note
 * @Version    V1.0.0
 * @Date       Oct-7-2019
 ***************************************(C) COPYRIGHT 2018 DJI***************************************
 */

#ifndef OLED_H
#define OLED_H
#include "firmware_types.h"

typedef struct
{
    uint16_t length;
    uint16_t width;
    uint8_t *data;
} picture_t;

typedef enum
{
    PEN_CLEAR = 0x00,
    PEN_WRITE = 0x01,
    PEN_INVERSION = 0x02,
} pen_typedef;

/* 通信与显示电源。 */
void oled_com_reset(void);
void oled_init(void);
bool_t oled_check_ack(void);
void oled_display_on(void);
void oled_display_off(void);

/* 坐标顺序为列、行。绘图更新显存，调用 oled_refresh_gram 后送屏。 */
void oled_operate_gram(pen_typedef pen);
void oled_set_pos(uint8_t x, uint8_t y);
void oled_draw_point(uint8_t x, uint8_t y, pen_typedef pen);
void oled_draw_line(uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2, pen_typedef pen);
void oled_show_char(uint8_t col, uint8_t row, uint8_t chr);
void oled_show_string(uint8_t col, uint8_t row, const char *chr);
void oled_printf(uint8_t col, uint8_t row, const char *fmt, ...);
void oled_show_graphic(uint8_t x, uint8_t y, const picture_t *graphic);
void oled_refresh_gram(void);
void oled_logo(void);

#endif
