/**
  ****************************(C) COPYRIGHT 2016 DJI****************************
  * @file       ist8310_port.h
  * @brief      IST8310 的 I2C、延时和复位接口。
  * @history
  *  Version    Date            Author          Modification
  *  V1.0.0     Dec-26-2018     RM              1. 完成
  *
  ****************************(C) COPYRIGHT 2016 DJI****************************
  */

#ifndef IST8310_PORT_H
#define IST8310_PORT_H

#include "firmware_types.h"

#define IST8310_IIC_ADDRESS (0x0E << 1) //IST8310的IIC地址

extern void ist8310_gpio_init(void); //ist8310的io初始化
extern void ist8310_com_init(void);  //ist8310的通讯初始化
extern uint8_t ist8310_read_register(uint8_t reg);
extern void ist8310_write_register(uint8_t reg, uint8_t data);
extern void ist8310_read_registers(uint8_t reg, uint8_t *buf, uint8_t len);
extern void ist8310_write_registers(uint8_t reg, uint8_t *data, uint8_t len);
extern void ist8310_delay_ms(uint16_t ms);
extern void ist8310_delay_us(uint16_t us);
extern void ist8310_reset_high(void); //复位IO 置高
extern void ist8310_reset_low(void);  //复位IO 置地 置地会引起ist8310重启

#endif
