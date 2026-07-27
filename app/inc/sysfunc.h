#ifndef __SYSFUNC_H
#define __SYSFUNC_H

#include "sys.h"
#include "data.h"

#ifdef __cplusplus
extern "C" {
#endif

/*---------------------------------------app_task---------------------------------------------*/
void APP_TASK_MAIN(void);
void APP_TASK_RX(void);
void APP_TASK_TX(void);
void APP_TASK_DBGCTRL(void);
void App_SyncCreate(void);
void DebugMon_HandlerC(DBGCTRL_STACK_FRAME *frame);

/*---------------------------------------app_dbgctrl---------------------------------------------*/
void AppDbgctrl_Create(void);
void AppDbgctrl_PostRxFrame(const INT8U *data, INT16U len);
void AppDbgctrl_TaskLoop(void);
void AppDbgctrl_OnDebugMon(DBGCTRL_STACK_FRAME *frame, uint32_t dfsr);

/*---------------------------------------sys---------------------------------------------*/

void sys_nvic_set_vector_table(uint32_t baseaddr, uint32_t offset);             /* 设置中断偏移量 */
void sys_nvic_init(uint8_t pprio, uint8_t sprio, uint8_t ch, uint8_t group);    /* 设置NVIC */
void sys_nvic_ex_config(GPIO_TypeDef *p_gpiox, uint16_t pinx, uint8_t tmode);   /* 外部中断配置函数,只针对GPIOA~GPIOK */
void sys_gpio_af_set(GPIO_TypeDef *gpiox, uint16_t pinx, uint8_t afx);          /* GPIO复用功能选择设置  */
void sys_gpio_set(GPIO_TypeDef *p_gpiox, uint16_t pinx, uint32_t mode, 
                  uint32_t otype, uint32_t ospeed, uint32_t pupd);              /*  GPIO通用设置 */

void sys_gpio_pin_set(GPIO_TypeDef *p_gpiox, uint16_t pinx, uint8_t status);    /* 设置GPIO某个引脚的输出状态 */
uint8_t sys_gpio_pin_get(GPIO_TypeDef *p_gpiox, uint16_t pinx);                 /* 读取GPIO某个引脚的状态 */
void sys_standby(void);         /* 进入待机模式 */
void sys_soft_reset(void);      /* 系统软复位 */

uint8_t sys_clock_set(uint32_t plln, uint32_t pllm, uint32_t pllp, uint32_t pllq);      /* 时钟设置函数 */
void sys_stm32_clock_init(uint32_t plln, uint32_t pllm, uint32_t pllp, uint32_t pllq);  /* 系统时钟初始化函数 */
void sys_qspi_enable_memmapmode(uint8_t ftype); /* QSPI进入内存映射模式 */

void EnableGPIO_PeriphClock( uint16_t BitAddr );

/*---------------------------------------delay---------------------------------------------*/
void delay_init(uint16_t sysclk);   /* 初始化延迟函数 */
void delay_ms(uint16_t nms);        /* 延时nms */
void delay_us(uint32_t nus);        /* 延时nus */

/*---------------------------------------led---------------------------------------------*/
void led_init(void);        /* 初始化 */
void LED_Blink(uint32_t frequency);
void APP_TASK_MAIN_RamLedBlink(uint32_t frequency);

/*---------------------------------------usart---------------------------------------------*/
void usart_init(uint32_t sclk, uint32_t baudrate);  /* 串口初始化函数 */

/*---------------------------------------Init---------------------------------------------*/
void App_TaskCreate(void);

void sys_wfi_set(void);             /* 执行WFI指令 */
void sys_intx_disable(void);        /* 关闭所有中断 */
void sys_intx_enable(void);         /* 开启所有中断 */
void sys_msr_msp(uint32_t addr);    /* 设置栈顶地址 */

/*---------------------------------------debug---------------------------------------------*/
DBGCTRL_MSG *AllocTxMsg(void);
void FreeTxMsg(DBGCTRL_MSG *msg);
DBGCTRL_EVENT_MSG *AllocDbgctrlEvt(void);
void FreeDbgctrlEvt(DBGCTRL_EVENT_MSG *msg);
INT8U PostTxText(const char *text);
void PostDbgctrlEventText(const DBGCTRL_EVENT_MSG *evt_msg);
void DisableDbgBreakpoint(void);
INT8U EnableDbgBreakpoint(uint8_t fpb_comp, uint32_t addr);
void DbgBreakpointOnHit(DBGCTRL_STACK_FRAME *frame, uint32_t dfsr);
INT8U ApplyDbgctrlMode(DBGCTRL_MODE mode, uint8_t fpb_comp, uint32_t break_addr);

/*---------------------------------------debug_cmd---------------------------------------------*/
INT8U ParseDbgctrlCmd(const INT8U *data, INT16U len, DBGCTRL_CMD_MSG *cmd);

/*---------------------------------------DWT---------------------------------------------*/
#define DWTCTRL_ACCESS_READ            0u      /* 只监控数据读访问 */
#define DWTCTRL_ACCESS_WRITE           1u      /* 只监控数据写访问 */
#define DWTCTRL_ACCESS_READWRITE       2u      /* 同时监控数据读写访问 */

#define DWTCTRL_SIZE_BYTE              0u      /* 数据值比较按 8 bit 判断 */
#define DWTCTRL_SIZE_HALFWORD          1u      /* 数据值比较按 16 bit 判断 */
#define DWTCTRL_SIZE_WORD              2u      /* 数据值比较按 32 bit 判断 */

uint8_t DWTCTRL_GetComparatorCount(void);
INT8U DWTCTRL_EnableTrace(void);
void DWTCTRL_EnableDebugMonitor(void);
void DWTCTRL_DisableDebugMonitor(void);
void DWTCTRL_DisableComparator(uint8_t comp);
void DWTCTRL_DisableAllComparators(void);
INT8U DWTCTRL_CycleCounterInit(void);
void DWTCTRL_CycleCounterReset(void);
uint32_t DWTCTRL_CycleCounterGet(void);
void DWTCTRL_CycleCounterStop(void);
INT8U DWTCTRL_SetInstructionAddressComparator(uint8_t comp, uint32_t addr, uint8_t mask_bits);
INT8U DWTCTRL_SetDataAddressComparator(uint8_t comp, uint32_t addr, uint8_t mask_bits, uint8_t access_mode);
INT8U DWTCTRL_SetDataValueComparator(uint8_t comp, uint32_t value, uint8_t data_size, uint8_t access_mode);
INT8U DWTCTRL_SetDataAddressValueComparator(uint8_t addr_comp,
                                            uint8_t value_comp,
                                            uint32_t addr,
                                            uint8_t mask_bits,
                                            uint32_t value,
                                            uint8_t data_size,
                                            uint8_t access_mode);
INT8U DWTCTRL_IsComparatorMatched(uint8_t comp);

#ifdef __cplusplus
}
#endif

#endif
