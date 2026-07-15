#ifndef __SYSFUNC_H
#define __SYSFUNC_H

#include "sys.h"
#include "data.h"

/*---------------------------------------app_task---------------------------------------------*/
void APP_TASK_MAIN(void);
void APP_TASK_RX(void);
void APP_TASK_TX(void);
void APP_TASK_DBGCTRL(void);
void App_SyncCreate(void);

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
INT8U ParseDbgctrlCmd(const INT8U *data, INT16U len, DBGCTRL_CMD_MSG *cmd);
INT8U PostTxText(const char *text);
void PostDbgctrlEventText(const DBGCTRL_EVENT_MSG *evt_msg);
void DisableDbgBreakpoint(void);
INT8U EnableDbgBreakpoint(uint32_t addr);
void DbgBreakpointOnHit(DBGCTRL_STACK_FRAME *frame, uint32_t dfsr);
INT8U ApplyDbgctrlMode(DBGCTRL_MODE mode, uint32_t break_addr);
void DebugMon_HandlerC(DBGCTRL_STACK_FRAME *frame);

#endif
