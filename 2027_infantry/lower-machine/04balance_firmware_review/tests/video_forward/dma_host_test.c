/* Exercises the unmodified DMA candidate source against deterministic host HAL
 * fault injection. This does not simulate electrical timing or real IRQ load. */
#include "main.h"
#include "video_forward.h"
#include "video_usb_mux.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do {checks++;if(!(x)){fprintf(stderr,"FAIL line=%d condition=%s\n",__LINE__,#x);exit(1);}}while(0)
static USART_TypeDef uart_regs;
static DMA_Stream_TypeDef tx_regs,rx_regs;
/* Preserve the upstream IRQ's existing foreign-DMA reference in its untested
 * second RX branch. This is not an alias to the correct USART6 RX stream. */
static DMA_Stream_TypeDef foreign_dma_regs;
#define DMA1_Stream1 (&foreign_dma_regs)
UART_HandleTypeDef huart6;
DMA_HandleTypeDef hdma_usart6_tx,hdma_usart6_rx;
volatile uint32_t uwTick;
DWT_Type diag_dwt;
CoreDebug_Type diag_coredebug;
uint32_t SystemCoreClock=168000000u;
static unsigned cycle_follows_tick;
static unsigned inject_critical_delay;
static void clock_to(uint32_t tick);
static unsigned primask,start_calls,dma_abort_calls,uart_abort_calls,start_mode,abort_mode,uart_abort_mode;
static unsigned rx_clear_calls,rx_deliveries,feedback_calls;
static uint32_t start_ticks[4096],start_cycles[4096],start_hz[4096];
static uint8_t *dma_pointer,shadow[309],wire[309*4096];
static unsigned wire_size;
static uint32_t rx_state_sentinel,rx_cr1_sentinel,rx_cr3_sentinel;
static DMA_Stream_TypeDef rx_regs_sentinel;
static unsigned crc8(const uint8_t*p,int n){unsigned c=255;while(n--){c^=*p++;for(int i=0;i<8;i++)c=(c&1)?(c>>1)^0x8c:c>>1;}return c;}
static unsigned crc16(const uint8_t*p,int n){unsigned c=65535;while(n--){c^=*p++;for(int i=0;i<8;i++)c=(c&1)?(c>>1)^0x8408:c>>1;}return c;}
static void packet(uint8_t*p,unsigned seq){memset(p,0,309);p[0]=0xa5;p[1]=0x2c;p[2]=1;p[3]=(uint8_t)seq;p[4]=(uint8_t)crc8(p,4);p[5]=0x10;p[6]=3;p[7]=1;p[8]=42;p[9]=(uint8_t)(seq>>8);p[10]=(uint8_t)seq;for(int i=11;i<307;i++)p[i]=(uint8_t)(seq+i*17);unsigned c=crc16(p,307);p[307]=(uint8_t)c;p[308]=(uint8_t)(c>>8);}
static void push(unsigned seq){uint8_t p[309];packet(p,seq);CHECK(VideoForward_PushFrame(p)==1);}
uint32_t HAL_GetTick(void){if(primask&&inject_critical_delay){unsigned delay=inject_critical_delay;inject_critical_delay=0;clock_to(uwTick+delay);}return uwTick;}
uint32_t __get_PRIMASK(void){return primask;}
void __disable_irq(void){primask=1;}
void __set_PRIMASK(uint32_t mask){primask=mask;}
void __DMB(void){}
void diag_rx_clear(UART_HandleTypeDef*h){rx_clear_calls++;h->Instance->SR&=~(UART_FLAG_RXNE|UART_FLAG_IDLE|UART_FLAG_ORE);}
HAL_StatusTypeDef HAL_DMA_Start_IT(DMA_HandleTypeDef*d,uint32_t source,uint32_t destination,uint32_t length){
 CHECK(primask==1);CHECK(d==&hdma_usart6_tx);CHECK(length==309);CHECK(destination==(uint32_t)&uart_regs.DR);CHECK(start_calls<4096);
 unsigned timing=(diag_dwt.CTRL&DWT_CTRL_CYCCNTENA_Msk)&&(diag_coredebug.DEMCR&CoreDebug_DEMCR_TRCENA_Msk)&&SystemCoreClock>=1000000u&&SystemCoreClock<=168000000u;
 if(start_calls){if(timing && start_hz[start_calls-1]==SystemCoreClock)CHECK((uint32_t)(diag_dwt.CYCCNT-start_cycles[start_calls-1])>=(SystemCoreClock+49u)/50u);else CHECK((uint32_t)(uwTick-start_ticks[start_calls-1])>=21);}
 start_ticks[start_calls]=uwTick;start_cycles[start_calls]=diag_dwt.CYCCNT;start_hz[start_calls]=timing?SystemCoreClock:0;start_calls++;dma_pointer=(uint8_t*)source;memcpy(shadow,dma_pointer,309);
 if(start_mode==1)return HAL_BUSY;
 if(start_mode==2)return HAL_ERROR;
 if(start_mode==3)return HAL_OK; /* false OK without EN/NDTR/state transition */
 d->Instance->NDTR=length;d->Instance->M0AR=source;d->Instance->PAR=destination;d->Instance->CR|=DMA_SxCR_EN;d->State=HAL_DMA_STATE_BUSY;d->Lock=HAL_LOCKED;d->ErrorCode=0;return HAL_OK;
}
HAL_StatusTypeDef HAL_DMA_Abort(DMA_HandleTypeDef*d){CHECK(d==&hdma_usart6_tx);CHECK(!(d->Instance->CR&DMA_SxCR_EN));dma_abort_calls++;if(abort_mode)return HAL_ERROR;d->State=HAL_DMA_STATE_READY;d->Lock=HAL_UNLOCKED;return HAL_OK;}
HAL_StatusTypeDef HAL_UART_AbortTransmit(UART_HandleTypeDef*h){CHECK(h==&huart6);CHECK(!(h->Instance->CR3&USART_CR3_DMAT));uart_abort_calls++;if(uart_abort_mode)return HAL_ERROR;h->Instance->CR1&=~(USART_CR1_TCIE|USART_CR1_TXEIE);h->TxXferCount=0;h->gState=HAL_UART_STATE_READY;return HAL_OK;}
static void snapshot_rx(void){rx_state_sentinel=huart6.RxState;rx_cr1_sentinel=uart_regs.CR1&(USART_CR1_RXNEIE|USART_CR1_IDLEIE|USART_CR1_PEIE);rx_cr3_sentinel=uart_regs.CR3&(USART_CR3_DMAR|USART_CR3_EIE);rx_regs_sentinel=rx_regs;}
static void check_rx(void){CHECK(huart6.RxState==rx_state_sentinel);CHECK((uart_regs.CR1&(USART_CR1_RXNEIE|USART_CR1_IDLEIE|USART_CR1_PEIE))==rx_cr1_sentinel);CHECK((uart_regs.CR3&(USART_CR3_DMAR|USART_CR3_EIE))==rx_cr3_sentinel);CHECK(!memcmp(&rx_regs,&rx_regs_sentinel,sizeof(rx_regs)));CHECK(hdma_usart6_rx.State==HAL_DMA_STATE_BUSY);CHECK(hdma_usart6_rx.Lock==HAL_LOCKED);}
static void clock_to(uint32_t tick){if(cycle_follows_tick&&(diag_dwt.CTRL&DWT_CTRL_CYCCNTENA_Msk)&&(diag_coredebug.DEMCR&CoreDebug_DEMCR_TRCENA_Msk))diag_dwt.CYCCNT+=(uint32_t)((tick-uwTick)*(SystemCoreClock/1000u));uwTick=tick;}
static void task(uint32_t tick){clock_to(tick);VideoForward_Task();CHECK(primask==0);CHECK(VideoForward_Debug.queue_depth<=7);CHECK(VideoForward_Debug.tx_state<=VIDEO_TX_FAULT);check_rx();}
static void reset(void){memset(&uart_regs,0,sizeof(uart_regs));memset(&tx_regs,0,sizeof(tx_regs));memset(&rx_regs,0,sizeof(rx_regs));memset(&huart6,0,sizeof(huart6));memset(&hdma_usart6_tx,0,sizeof(hdma_usart6_tx));memset(&hdma_usart6_rx,0,sizeof(hdma_usart6_rx));huart6.Instance=&uart_regs;huart6.hdmatx=&hdma_usart6_tx;huart6.hdmarx=&hdma_usart6_rx;huart6.gState=HAL_UART_STATE_READY;huart6.RxState=HAL_UART_STATE_BUSY_RX;hdma_usart6_tx.Instance=&tx_regs;hdma_usart6_tx.State=HAL_DMA_STATE_READY;hdma_usart6_tx.Parent=&huart6;hdma_usart6_rx.Instance=&rx_regs;hdma_usart6_rx.State=HAL_DMA_STATE_BUSY;hdma_usart6_rx.Lock=HAL_LOCKED;uart_regs.CR1=USART_CR1_RXNEIE|USART_CR1_IDLEIE|USART_CR1_PEIE;uart_regs.CR3=USART_CR3_DMAR|USART_CR3_EIE;rx_regs.CR=DMA_SxCR_EN;rx_regs.NDTR=36;rx_regs.M0AR=0x11223344;rx_regs.M1AR=0x55667788;uwTick=1000;snapshot_rx();VideoForward_Init();}
static void dma_complete_only(void){CHECK(dma_pointer!=NULL);CHECK(!memcmp(dma_pointer,shadow,309));CHECK(wire_size+309<=sizeof(wire));memcpy(wire+wire_size,dma_pointer,309);wire_size+=309;tx_regs.NDTR=0;tx_regs.CR&=~DMA_SxCR_EN;hdma_usart6_tx.State=HAL_DMA_STATE_READY;hdma_usart6_tx.Lock=HAL_UNLOCKED;CHECK(hdma_usart6_tx.XferCpltCallback!=NULL);hdma_usart6_tx.XferCpltCallback(&hdma_usart6_tx);check_rx();}
static void uart_tc(void){uart_regs.SR|=UART_FLAG_TC;VideoForward_TxCompleteFromISR();check_rx();}
static void complete(uint32_t tick){dma_complete_only();uart_tc();task(tick);}
static void assert_wire(void){CHECK(wire_size%309==0);for(unsigned i=0;i<wire_size;i+=309){CHECK(crc8(wire+i,4)==wire[i+4]);CHECK(crc16(wire+i,307)==(unsigned)(wire[i+307]|wire[i+308]<<8));}}
static void normal(void){push(1);task(1000);CHECK(start_calls==1);CHECK(VideoForward_Debug.forwarded==0);for(unsigned i=1;i<=20;i++)task(1000+i);CHECK(start_calls==1);complete(1021);CHECK(VideoForward_Debug.forwarded==1);CHECK(VideoForward_Debug.dma_completed==1);assert_wire();}
static void starve21(void){push(73);task(1000);uwTick=1021;/* CPU task did not run; hardware DMA progresses independently. */dma_complete_only();uart_tc();task(1021);CHECK(start_calls==1);CHECK(wire_size==309);CHECK(VideoForward_Debug.forwarded==1);assert_wire();}
static void pacing(void){for(unsigned i=0;i<60;i++){uint32_t now=1000+i*21;push(65520+i);task(now);CHECK(start_calls==i+1);complete(now+4);push(4000+i);task(now+4);CHECK(start_calls==i+1);}CHECK(VideoForward_Debug.queue_depth<=7);assert_wire();}
static void queue(void){push(42);task(1000);for(unsigned i=43;i<143;i++){push(i);CHECK(!memcmp(dma_pointer,shadow,309));task(1001);}CHECK(VideoForward_Debug.overflow>=93);CHECK(VideoForward_Debug.queue_depth==7);complete(1004);task(1021);CHECK(start_calls==2);CHECK(((unsigned)dma_pointer[9]<<8|dma_pointer[10])==136);complete(1025);assert_wire();}
static void tc_guards(void){push(1);task(1000);uart_regs.SR|=UART_FLAG_TC;VideoForward_TxCompleteFromISR();task(1001);CHECK(VideoForward_Debug.forwarded==0);dma_complete_only();uart_regs.SR&=~UART_FLAG_TC;VideoForward_TxCompleteFromISR();CHECK(huart6.gState==HAL_UART_STATE_BUSY_TX);uart_regs.SR|=UART_FLAG_TC;uint32_t cr=uart_regs.CR1;uart_regs.CR1&=~USART_CR1_TCIE;VideoForward_TxCompleteFromISR();CHECK(huart6.gState==HAL_UART_STATE_BUSY_TX);uart_regs.CR1=cr;uart_tc();VideoForward_TxCompleteFromISR();task(1004);CHECK(VideoForward_Debug.forwarded==1);CHECK(!(uart_regs.CR1&USART_CR1_TCIE));}
static void busy_owner(void){huart6.gState=HAL_UART_STATE_BUSY_TX;push(1);task(1000);for(unsigned i=1;i<=199;i++)task(1000+i);CHECK(start_calls==0);CHECK(VideoForward_Debug.dma_busy>0);task(1200);CHECK(VideoForward_Debug.pending_expired==1);CHECK(VideoForward_Debug.tx_error==1);}
static void start_failure(unsigned mode){start_mode=mode;push(1);task(1000);CHECK(start_calls==1);CHECK(VideoForward_Debug.dma_started==0);CHECK(VideoForward_Debug.dma_start_fail==1);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_STOPPING);task(1001);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_PENDING);start_mode=0;task(1020);CHECK(start_calls==1);task(1021);CHECK(start_calls==2);complete(1025);CHECK(VideoForward_Debug.forwarded==1);assert_wire();}
static void watchdog_retry(void){push(1);task(1000);uint32_t base=1000;for(unsigned i=0;i<3;i++){task(base+100);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_STOPPING);task(base+101);if(i<2){CHECK(VideoForward_Debug.tx_state==VIDEO_TX_PENDING);base+=102;task(base);}else CHECK(VideoForward_Debug.tx_state==VIDEO_TX_IDLE);}CHECK(start_calls==3);CHECK(VideoForward_Debug.tx_retry==2);CHECK(VideoForward_Debug.tx_error==1);CHECK(VideoForward_Debug.forwarded==0);for(unsigned i=0;i<200;i++)task(base+200+i);CHECK(start_calls==3);}
static void delayed_disable(void){push(1);task(1000);task(1100);tx_regs.CR|=DMA_SxCR_EN;for(unsigned i=1101;i<1150;i++){push(i);task(i);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_STOPPING);CHECK(!memcmp(dma_pointer,shadow,309));}CHECK(dma_abort_calls==0);CHECK(start_calls==1);tx_regs.CR&=~DMA_SxCR_EN;task(1150);task(1151);CHECK(start_calls==2);complete(1155);CHECK(VideoForward_Debug.forwarded==1);}
static void disable_never(void){push(1);task(1000);task(1100);tx_regs.CR|=DMA_SxCR_EN;task(1200);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_FAULT);for(unsigned i=0;i<100;i++){push(i+10);task(1201+i);CHECK(!memcmp(dma_pointer,shadow,309));}VideoForward_Init();CHECK(VideoForward_Debug.init_rejected==1);CHECK(start_calls==1);CHECK(dma_abort_calls==0);}
static void abort_failure(unsigned which){push(1);task(1000);task(1100);if(which==1)abort_mode=1;else if(which==2)uart_abort_mode=1;else hdma_usart6_tx.State=HAL_DMA_STATE_ERROR;task(1101);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_FAULT);CHECK(VideoForward_Debug.dma_abort_fail==1);for(unsigned i=0;i<100;i++){push(i+10);task(1102+i);CHECK(!memcmp(dma_pointer,shadow,309));}CHECK(start_calls==1);}
static void callback_order(unsigned reverse){push(1);task(1000);void(*done)(DMA_HandleTypeDef*)=hdma_usart6_tx.XferCpltCallback;void(*error)(DMA_HandleTypeDef*)=hdma_usart6_tx.XferErrorCallback;if(!reverse){dma_complete_only();hdma_usart6_tx.ErrorCode=HAL_DMA_ERROR_TE;error(&hdma_usart6_tx);}else{hdma_usart6_tx.ErrorCode=HAL_DMA_ERROR_TE;error(&hdma_usart6_tx);hdma_usart6_tx.ErrorCode=0;tx_regs.CR&=~DMA_SxCR_EN;tx_regs.NDTR=0;hdma_usart6_tx.State=HAL_DMA_STATE_READY;hdma_usart6_tx.Lock=HAL_UNLOCKED;done(&hdma_usart6_tx);}CHECK(!(uart_regs.CR1&USART_CR1_TCIE));uart_regs.SR|=UART_FLAG_TC;VideoForward_TxCompleteFromISR();CHECK(!(uart_regs.CR1&USART_CR1_TCIE));task(1004);CHECK(VideoForward_Debug.forwarded==0);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_STOPPING);}
static void late_error(void){push(1);task(1000);void(*error)(DMA_HandleTypeDef*)=hdma_usart6_tx.XferErrorCallback;dma_complete_only();uart_tc();hdma_usart6_tx.ErrorCode=HAL_DMA_ERROR_TE;error(&hdma_usart6_tx);task(1004);CHECK(VideoForward_Debug.forwarded==0);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_STOPPING);CHECK(!(uart_regs.CR1&USART_CR1_TCIE));}
static void tick_wrap(void){uint32_t start=0xfffffff0u;push(1);task(start);complete(start+4);push(2);task(start+20);CHECK(start_calls==1);task(start+21);CHECK(start_calls==2);task(start+121);CHECK(VideoForward_Debug.dma_timeout==1);task(start+122);task(start+123);CHECK(start_calls==3);complete(start+127);CHECK(VideoForward_Debug.forwarded==2);}
#define SBUS_RX_BUF_NUM 36
#define RC_FRAME_LENGTH 21
#define DBUS_TOE 1
typedef struct {unsigned unused;} RC_ctrl_t;
static uint8_t sbus_rx_buf[2][SBUS_RX_BUF_NUM];
static RC_ctrl_t rc_ctrl;
static unsigned verify_CRC16_check_sum(const uint8_t*p,unsigned n){CHECK(n==21);return p[0]==0xa9&&p[1]==0x53;}
static void sbus_to_rc(volatile const uint8_t*p,RC_ctrl_t*c){(void)p;(void)c;rx_deliveries++;}
static void detect_hook(unsigned id){CHECK(id==DBUS_TOE);}
#include "generated/remote_irq_exact.inc"
static void irq_together(unsigned rxne){push(1);task(1000);dma_complete_only();sbus_rx_buf[0][0]=sbus_rx_buf[1][0]=0xa9;sbus_rx_buf[0][1]=sbus_rx_buf[1][1]=0x53;rx_regs.NDTR=SBUS_RX_BUF_NUM-RC_FRAME_LENGTH;uart_regs.SR|=UART_FLAG_TC|UART_FLAG_IDLE|UART_FLAG_ORE|(rxne?UART_FLAG_RXNE:0);USART6_IRQHandler();CHECK(rx_clear_calls==1);CHECK(rx_deliveries==(rxne?0:1));CHECK(!(uart_regs.CR1&USART_CR1_TCIE));CHECK(huart6.gState==HAL_UART_STATE_READY);CHECK(huart6.RxState==rx_state_sentinel);CHECK(uart_regs.CR3&USART_CR3_DMAR);snapshot_rx();task(1004);CHECK(VideoForward_Debug.forwarded==1);}
static void feedback_progress(void){push(1);task(1000);for(unsigned i=1;i<400;i++){feedback_calls++;task(1000+i);}CHECK(feedback_calls==399);CHECK(start_calls<=3);CHECK(VideoForward_Debug.tx_error==1);}
static void stress(void){for(unsigned i=0;i<1000;i++){uint32_t now=1000+i*21;push(65520+i);task(now);CHECK(start_calls==i+1);complete(now+4);CHECK(VideoForward_Debug.forwarded==i+1);}CHECK(VideoForward_Debug.queue_depth==0);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_IDLE);assert_wire();}
static void dwt_enable(void){diag_coredebug.DEMCR=CoreDebug_DEMCR_TRCENA_Msk;diag_dwt.CTRL=DWT_CTRL_CYCCNTENA_Msk;cycle_follows_tick=1;}
static void task_5ms_rate(unsigned dwt){if(dwt)dwt_enable();for(unsigned i=0;i<200;i++){uint32_t now=1000+i*5;push(i);unsigned before=start_calls;task(now);if(start_calls!=before){clock_to(now+4);dma_complete_only();uart_tc();}}CHECK(start_calls==(dwt?50u:40u));CHECK(VideoForward_Debug.timing_mode==(dwt?1u:0u));assert_wire();}
static void dwt_wrap(void){dwt_enable();diag_dwt.CYCCNT=0xfffff000u;push(1);task(1000);complete(1004);push(2);task(1019);CHECK(start_calls==1);task(1020);CHECK(start_calls==2);complete(1024);CHECK(start_cycles[1]<start_cycles[0]);CHECK(VideoForward_Debug.forwarded==2);}
static void dwt_late(void){dwt_enable();push(1);task(1000);dma_complete_only();uart_tc();for(unsigned i=2;i<10;i++)push(i);task(1077);CHECK(start_calls==2);for(unsigned i=0;i<30;i++)task(1077);CHECK(start_calls==2);dma_complete_only();uart_tc();task(1077);task(1096);CHECK(start_calls==2);task(1097);CHECK(start_calls==3);}
static void dwt_fallback_transition(void){dwt_enable();push(1);task(1000);complete(1004);push(2);diag_dwt.CTRL=0;task(1020);CHECK(start_calls==1);task(1021);CHECK(start_calls==2);complete(1025);diag_dwt.CTRL=DWT_CTRL_CYCCNTENA_Msk;push(3);task(1041);CHECK(start_calls==2);task(1042);CHECK(start_calls==3);}
static void owned_null_tc(void){push(1);task(1000);dma_complete_only();huart6.hdmatx=NULL;uart_tc();CHECK(!(uart_regs.CR1&USART_CR1_TCIE));task(1004);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_STOPPING);CHECK(VideoForward_Debug.forwarded==0);task(1005);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_FAULT);}
static void foreign_callbacks(void){push(1);task(1000);hdma_usart6_tx.XferCpltCallback(&hdma_usart6_rx);hdma_usart6_tx.XferErrorCallback(&hdma_usart6_rx);task(1001);CHECK(VideoForward_Debug.dma_error==0);CHECK(VideoForward_Debug.tx_state==VIDEO_TX_IN_FLIGHT);complete(1004);CHECK(VideoForward_Debug.forwarded==1);}
static void dwt_preempt_start(void){dwt_enable();push(1);task(1000);complete(1004);push(2);inject_critical_delay=23;task(1020);CHECK(start_calls==2);CHECK(start_ticks[1]==1043);complete(1047);push(3);task(1062);CHECK(start_calls==2);task(1063);CHECK(start_calls==3);}
static void dwt_invalidate(unsigned hz_change){dwt_enable();push(1);task(1000);complete(1004);push(2);if(hz_change)SystemCoreClock=84000000u;else diag_coredebug.DEMCR=0;task(1010);CHECK(start_calls==1);SystemCoreClock=168000000u;diag_coredebug.DEMCR=CoreDebug_DEMCR_TRCENA_Msk;diag_dwt.CYCCNT+=SystemCoreClock/50u;task(1020);CHECK(start_calls==1);task(1021);CHECK(start_calls==2);complete(1025);}
static void replay(const char*path){FILE*f=fopen(path,"rb");CHECK(f!=NULL);static uint8_t input[309*4096];unsigned size=(unsigned)fread(input,1,sizeof(input),f);CHECK(feof(f));fclose(f);CHECK(size&&size%309==0);unsigned total=size/309,provided=0;uint32_t now=1000;dwt_enable();for(unsigned iteration=0;iteration<20000;iteration++){clock_to(now);if((tx_regs.CR&DMA_SxCR_EN)&&(uint32_t)(now-start_ticks[start_calls-1])>=4){dma_complete_only();uart_tc();}while(provided<total&&(uint32_t)(now-1000)>=provided*25){CHECK(VideoForward_PushFrame(input+provided*309)==1);provided++;}task(now);if(provided==total&&VideoForward_Debug.forwarded==total)break;now+=5;if(iteration&&iteration%100==0)now+=21;}CHECK(provided==total);CHECK(VideoForward_Debug.forwarded==total);CHECK(VideoForward_Debug.overflow==0);CHECK(VideoForward_Debug.tx_error==0);CHECK(VideoForward_Debug.dma_timeout==0);CHECK(wire_size==size);CHECK(!memcmp(wire,input,size));assert_wire();printf("REPLAY source_packets=%u output_packets=%lu virtual_elapsed_ms=%lu intermittent_task_delay_ms=21 byte_identical=1\n",total,(unsigned long)VideoForward_Debug.forwarded,(unsigned long)(now-1000));}
static unsigned mixed_controls;
static void mixed_accept_control(const uint8_t *p,uint16_t n)
{
 CHECK(n==29&&p[0]=='S'&&p[1]=='P'&&p[2]==1);
 CHECK(crc16(p,27)==(unsigned)(p[27]|(p[28]<<8)));
 float sequence;memcpy(&sequence,p+3,4);
 CHECK(sequence==(float)mixed_controls);
 for(unsigned i=7;i<27;i++)CHECK(p[i]==0);
 mixed_controls++;
}
static void mixed_feed(const uint8_t *p,unsigned n,unsigned chunk)
{
 for(unsigned off=0;off<n;off+=chunk){unsigned count=n-off<chunk?n-off:chunk;
  VideoForward_NoteUsbBytes((uint16_t)count);
  video_usb_mux_feed(p+off,(uint16_t)count,29,mixed_accept_control);
 }
}
static void mixed_replay(const char *path,unsigned chunk)
{
 CHECK(chunk==1||chunk==64);
 FILE *f=fopen(path,"rb");CHECK(f!=NULL);
 static uint8_t input[309*4096];unsigned size=(unsigned)fread(input,1,sizeof(input),f);
 CHECK(feof(f));fclose(f);CHECK(size&&size%309==0);
 unsigned total=size/309,provided=0;uint32_t now=1000;
 video_usb_mux_reset();dwt_enable();
 for(unsigned iteration=0;iteration<20000;iteration++){
  clock_to(now);
  if((tx_regs.CR&DMA_SxCR_EN)&&(uint32_t)(now-start_ticks[start_calls-1])>=4){dma_complete_only();uart_tc();}
  while(provided<total&&(uint32_t)(now-1000)>=provided*25){
   uint8_t combined[29+309]={0};float sequence=(float)provided;
   combined[0]='S';combined[1]='P';combined[2]=1;memcpy(combined+3,&sequence,4);
   unsigned c=crc16(combined,27);combined[27]=(uint8_t)c;combined[28]=(uint8_t)(c>>8);
   memcpy(combined+29,input+provided*309,309);
   mixed_feed(combined,sizeof(combined),chunk);provided++;
  }
  task(now);
  if(provided==total&&VideoForward_Debug.forwarded==total)break;
  now+=5;if(iteration&&iteration%100==0)now+=21;
 }
 CHECK(provided==total);CHECK(mixed_controls==total);
 CHECK(VideoForward_Debug.forwarded==total);CHECK(VideoForward_Debug.crc_error==0);
 CHECK(VideoForward_Debug.overflow==0);CHECK(VideoForward_Debug.tx_error==0);CHECK(VideoForward_Debug.dma_timeout==0);
 CHECK(VideoForward_Debug.usb_bytes==total*(29+309));
 CHECK(wire_size==size);CHECK(!memcmp(wire,input,size));assert_wire();
 printf("MIXED_REPLAY chunk=%u input_packets=%u controls=%u completed=%lu wire_bytes=%u virtual_elapsed_ms=%lu byte_identical=1\n",
  chunk,total,mixed_controls,(unsigned long)VideoForward_Debug.forwarded,wire_size,(unsigned long)(now-1000));
}
int main(int argc,char**argv){
 CHECK(sizeof(void*)==4);if(argc<2)return 2;reset();const char*n=argv[1];const char*save=argc>2?argv[2]:NULL;
 if(!strcmp(n,"normal"))normal();
 else if(!strcmp(n,"starve21"))starve21();
 else if(!strcmp(n,"pacing"))pacing();
 else if(!strcmp(n,"queue"))queue();
 else if(!strcmp(n,"tc_guards"))tc_guards();
 else if(!strcmp(n,"busy_owner"))busy_owner();
 else if(!strcmp(n,"busy_start"))start_failure(1);
 else if(!strcmp(n,"error_start"))start_failure(2);
 else if(!strcmp(n,"fake_ok"))start_failure(3);
 else if(!strcmp(n,"watchdog_retry"))watchdog_retry();
 else if(!strcmp(n,"delayed_disable"))delayed_disable();
 else if(!strcmp(n,"disable_never"))disable_never();
 else if(!strcmp(n,"abort_error"))abort_failure(1);
 else if(!strcmp(n,"uart_abort_error"))abort_failure(2);
 else if(!strcmp(n,"dma_badstate"))abort_failure(3);
 else if(!strcmp(n,"callback_order"))callback_order(0);
 else if(!strcmp(n,"callback_reverse"))callback_order(1);
 else if(!strcmp(n,"late_error"))late_error();
 else if(!strcmp(n,"tick_wrap"))tick_wrap();
 else if(!strcmp(n,"irq_idle_tc"))irq_together(0);
 else if(!strcmp(n,"irq_rxne_tc"))irq_together(1);
 else if(!strcmp(n,"feedback_progress"))feedback_progress();
 else if(!strcmp(n,"stress"))stress();
 else if(!strcmp(n,"dwt_50pps"))task_5ms_rate(1);
 else if(!strcmp(n,"fallback_40pps"))task_5ms_rate(0);
 else if(!strcmp(n,"dwt_wrap"))dwt_wrap();
 else if(!strcmp(n,"dwt_late"))dwt_late();
 else if(!strcmp(n,"dwt_transition"))dwt_fallback_transition();
 else if(!strcmp(n,"dwt_preempt_start"))dwt_preempt_start();
 else if(!strcmp(n,"dwt_invalidate"))dwt_invalidate(0);
 else if(!strcmp(n,"dwt_hz_return"))dwt_invalidate(1);
 else if(!strcmp(n,"owned_null_tc"))owned_null_tc();
 else if(!strcmp(n,"foreign_callbacks"))foreign_callbacks();
 else if(!strcmp(n,"replay")){CHECK(argc>=4);replay(argv[2]);save=argv[3];}
 else if(!strcmp(n,"mixed_replay")){CHECK(argc>=5);mixed_replay(argv[2],(unsigned)atoi(argv[4]));save=argv[3];}
 else return 2;
 if(save){FILE*f=fopen(save,"wb");CHECK(f!=NULL);CHECK(fwrite(wire,1,wire_size,f)==wire_size);fclose(f);}
 printf("PASS case=%s checks=%u starts=%u completed=%lu wire_bytes=%u rx_preserved=1\n",n,checks,start_calls,(unsigned long)VideoForward_Debug.forwarded,wire_size);return 0;
}
