#ifndef BSP_DMA_HANDLES_H
#define BSP_DMA_HANDLES_H

#include "stm32f4xx_hal.h"

/* CubeMX 在 spi.c 和 usart.c 定义 DMA 句柄，生成的外设头文件只声明总线句柄。 */
extern DMA_HandleTypeDef hdma_spi1_rx;
extern DMA_HandleTypeDef hdma_spi1_tx;
extern DMA_HandleTypeDef hdma_usart1_tx;
extern DMA_HandleTypeDef hdma_usart3_rx;
extern DMA_HandleTypeDef hdma_usart6_rx;
extern DMA_HandleTypeDef hdma_usart6_tx;

#endif
