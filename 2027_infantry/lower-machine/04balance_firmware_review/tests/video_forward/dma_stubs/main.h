#pragma once
#include <stdint.h>
#include <stddef.h>
#define __IO volatile
typedef enum {HAL_OK=0,HAL_ERROR=1,HAL_BUSY=2,HAL_TIMEOUT=3} HAL_StatusTypeDef;
typedef enum {HAL_UNLOCKED=0,HAL_LOCKED=1} HAL_LockTypeDef;
enum {HAL_UART_STATE_READY=0x20,HAL_UART_STATE_BUSY_TX=0x21,HAL_UART_STATE_BUSY_RX=0x22,
 HAL_UART_ERROR_NONE=0,HAL_DMA_STATE_RESET=0,HAL_DMA_STATE_READY=1,HAL_DMA_STATE_BUSY=2,HAL_DMA_STATE_TIMEOUT=3,HAL_DMA_STATE_ERROR=4,HAL_DMA_STATE_ABORT=5,
 HAL_DMA_ERROR_NONE=0,HAL_DMA_ERROR_TE=1,UART_WORDLENGTH_8B=8,UART_PARITY_NONE=0,
 USART_CR1_IDLEIE=0x10,USART_CR1_RXNEIE=0x20,USART_CR1_TCIE=0x40,USART_CR1_TXEIE=0x80,USART_CR1_PEIE=0x100,
 USART_CR3_EIE=1,USART_CR3_DMAR=0x40,USART_CR3_DMAT=0x80,
 UART_FLAG_ORE=8,UART_FLAG_IDLE=0x10,UART_FLAG_RXNE=0x20,UART_FLAG_TC=0x40,UART_FLAG_TXE=0x80,
 UART_IT_TC=0x40,DMA_SxCR_EN=1,DMA_SxCR_CT=0x80000,DMA_SxCR_CIRC=0x100,DMA_NORMAL=0};
#define RESET 0u
#define SET 1u
#define HAL_MAX_DELAY 0xffffffffu
typedef struct {volatile uint32_t SR,DR,BRR,CR1,CR2,CR3;} USART_TypeDef;
typedef struct {volatile uint32_t CR,NDTR,PAR,M0AR,M1AR,FCR;} DMA_Stream_TypeDef;
typedef struct __DMA_HandleTypeDef DMA_HandleTypeDef;
struct __DMA_HandleTypeDef {
 DMA_Stream_TypeDef *Instance;
 struct {uint32_t Mode;} Init;
 HAL_LockTypeDef Lock;
 volatile uint32_t State,ErrorCode;
 void *Parent;
 void (*XferCpltCallback)(DMA_HandleTypeDef*);
 void (*XferHalfCpltCallback)(DMA_HandleTypeDef*);
 void (*XferErrorCallback)(DMA_HandleTypeDef*);
 void (*XferAbortCallback)(DMA_HandleTypeDef*);
};
typedef struct {
 USART_TypeDef *Instance;
 struct {uint32_t WordLength,Parity,BaudRate;} Init;
 uint8_t *pTxBuffPtr;
 uint16_t TxXferSize,TxXferCount,RxXferSize,RxXferCount;
 volatile uint32_t gState,RxState,ErrorCode;
 HAL_LockTypeDef Lock;
 DMA_HandleTypeDef *hdmatx,*hdmarx;
} UART_HandleTypeDef;
extern UART_HandleTypeDef huart6;
extern DMA_HandleTypeDef hdma_usart6_rx,hdma_usart6_tx;
extern volatile uint32_t uwTick;
typedef struct {volatile uint32_t CTRL,CYCCNT;} DWT_Type;
typedef struct {volatile uint32_t DEMCR;} CoreDebug_Type;
extern DWT_Type diag_dwt;
extern CoreDebug_Type diag_coredebug;
extern uint32_t SystemCoreClock;
#define DWT (&diag_dwt)
#define CoreDebug (&diag_coredebug)
#define DWT_CTRL_CYCCNTENA_Msk 1u
#define CoreDebug_DEMCR_TRCENA_Msk (1u<<24)
#define USART6 (huart6.Instance)
#define USART_SR_TC UART_FLAG_TC
#define SET_BIT(r,m) ((r)|=(m))
#define CLEAR_BIT(r,m) ((r)&=~(m))
#define READ_BIT(r,m) ((r)&(m))
#define HAL_IS_BIT_SET(r,m) (((r)&(m))!=(uint32_t)RESET)
#define __HAL_UART_GET_FLAG(h,f) ((((h)->Instance->SR)&(f))==(f))
#define __HAL_UART_GET_IT_SOURCE(h,i) ((((h)->Instance->CR1)&(i))==(i))
#define __HAL_UART_ENABLE_IT(h,i) SET_BIT((h)->Instance->CR1,i)
#define __HAL_UART_DISABLE_IT(h,i) CLEAR_BIT((h)->Instance->CR1,i)
#define __HAL_UART_CLEAR_FLAG(h,f) CLEAR_BIT((h)->Instance->SR,f)
#define __HAL_DMA_GET_COUNTER(h) ((h)->Instance->NDTR)
#define __HAL_DMA_DISABLE(h) CLEAR_BIT((h)->Instance->CR,DMA_SxCR_EN)
#define __HAL_DMA_ENABLE(h) SET_BIT((h)->Instance->CR,DMA_SxCR_EN)
#define __HAL_UNLOCK(h) ((h)->Lock=HAL_UNLOCKED)
#define __HAL_LOCK(h) do {if((h)->Lock==HAL_LOCKED)return HAL_BUSY;(h)->Lock=HAL_LOCKED;}while(0)
#define __HAL_UART_CLEAR_PEFLAG(h) diag_rx_clear(h)
uint32_t HAL_GetTick(void);
uint32_t __get_PRIMASK(void);
void __disable_irq(void);
void __set_PRIMASK(uint32_t);
void __DMB(void);
HAL_StatusTypeDef HAL_DMA_Start_IT(DMA_HandleTypeDef*,uint32_t,uint32_t,uint32_t);
HAL_StatusTypeDef HAL_DMA_Abort(DMA_HandleTypeDef*);
HAL_StatusTypeDef HAL_UART_AbortTransmit(UART_HandleTypeDef*);
void diag_rx_clear(UART_HandleTypeDef*);
