#ifndef __SYS_H
#define __SYS_H

#include "stm32f4xx.h"
#include "ucos_ii.h"
#include <stdio.h>

/*---------------------------------------UCOS---------------------------------------------*/
/**
 * SYS_SUPPORT_OS用于定义系统文件夹是否支持OS
 * 0,不支持OS
 * 1,支持OS
 */
#define SYS_SUPPORT_OS              1

#define  APP_TASK_MAIN_PRIO                 60u
#define  APP_TASK_MAIN_STK_SIZE             256u

#define  APP_TASK_RX_PRIO                   20u
#define  APP_TASK_RX_STK_SIZE               256u

#define  APP_TASK_TX_PRIO                   15u
#define  APP_TASK_TX_STK_SIZE               256u

#define  APP_TASK_DBGCTRL_PRIO              10u
#define  APP_TASK_DBGCTRL_STK_SIZE          256u

/*---------------------------------------GPIO---------------------------------------------*/
#define SYS_GPIO_FTIR               1       /* 下降沿触发 */
#define SYS_GPIO_RTIR               2       /* 上升沿触发 */
#define SYS_GPIO_BTIR               3       /* 任意边沿触发 */

/* GPIO设置专用宏定义 */
#define SYS_GPIO_MODE_IN            0       /* 普通输入模式 */
#define SYS_GPIO_MODE_OUT           1       /* 普通输出模式 */
#define SYS_GPIO_MODE_AF            2       /* AF功能模式 */
#define SYS_GPIO_MODE_AIN           3       /* 模拟输入模式 */

#define SYS_GPIO_SPEED_LOW          0       /* GPIO速度(低速,2M) */
#define SYS_GPIO_SPEED_MID          1       /* GPIO速度(中速,25M) */
#define SYS_GPIO_SPEED_FAST         2       /* GPIO速度(快速,50M) */
#define SYS_GPIO_SPEED_HIGH         3       /* GPIO速度(高速,100M) */

#define SYS_GPIO_PUPD_NONE          0       /* 不带上下拉 */
#define SYS_GPIO_PUPD_PU            1       /* 上拉 */
#define SYS_GPIO_PUPD_PD            2       /* 下拉 */
#define SYS_GPIO_PUPD_RES           3       /* 保留 */

#define SYS_GPIO_OTYPE_PP           0       /* 推挽输出 */
#define SYS_GPIO_OTYPE_OD           1       /* 开漏输出 */

/* GPIO引脚位置宏定义  */
#define SYS_GPIO_PIN0               1<<0
#define SYS_GPIO_PIN1               1<<1
#define SYS_GPIO_PIN2               1<<2
#define SYS_GPIO_PIN3               1<<3
#define SYS_GPIO_PIN4               1<<4
#define SYS_GPIO_PIN5               1<<5
#define SYS_GPIO_PIN6               1<<6
#define SYS_GPIO_PIN7               1<<7
#define SYS_GPIO_PIN8               1<<8
#define SYS_GPIO_PIN9               1<<9
#define SYS_GPIO_PIN10              1<<10
#define SYS_GPIO_PIN11              1<<11
#define SYS_GPIO_PIN12              1<<12
#define SYS_GPIO_PIN13              1<<13
#define SYS_GPIO_PIN14              1<<14
#define SYS_GPIO_PIN15              1<<15

/*-----------------------------------------------------------------------------------------*/

#define		BytesPerWord	2
#define		BytesPerDWord	4

#define		BitsPerByte		8
#define		BitsPerWord		( BitsPerByte * BytesPerWord )
#define		BitsPerDWord	( BitsPerByte * BytesPerDWord )
   
/*---------------------------------------Debug---------------------------------------------*/

#define CoreDebug_BASE  (0xE000EDF0UL)
#define DHCSR   (*(volatile uint32_t *)(CoreDebug_BASE + 0x00))
#define DCRSR   (*(volatile uint32_t *)(CoreDebug_BASE + 0x04))
#define DCRDR   (*(volatile uint32_t *)(CoreDebug_BASE + 0x08))
#define DEMCR   (*(volatile uint32_t *)(CoreDebug_BASE + 0x0C))

#define DHCSR_DBGKEY               (0xA05FUL << 16)
#define DHCSR_C_DEBUGEN_Msk        (1UL << 0)
#define DHCSR_C_STEP_Msk           (1UL << 2)

#define DEMCR_MON_EN_Msk           (1UL << 16)
#define DEMCR_MON_PEND_Msk         (1UL << 17)
#define DEMCR_MON_STEP_Msk         (1UL << 18)
   

#define FPB_BASE   (0xE0002000UL)

#define FP_CTRL    (*(volatile uint32_t *)(FPB_BASE + 0x00))
#define FP_REMAP   (*(volatile uint32_t *)(FPB_BASE + 0x04))

#define FP_CTRL_ENABLE_Msk          (1UL << 0)
#define FP_CTRL_KEY_Msk             (1UL << 1)

#define FP_COMP0   (*(volatile uint32_t *)(FPB_BASE + 0x08))
#define FP_COMP1   (*(volatile uint32_t *)(FPB_BASE + 0x0C))
#define FP_COMP2   (*(volatile uint32_t *)(FPB_BASE + 0x10))
#define FP_COMP3   (*(volatile uint32_t *)(FPB_BASE + 0x14))
#define FP_COMP4   (*(volatile uint32_t *)(FPB_BASE + 0x18))
#define FP_COMP5   (*(volatile uint32_t *)(FPB_BASE + 0x1C))

/*---------------------------------------LED---------------------------------------------*/

#define		LED				( 2*BitsPerWord+0 )		/* PC0... */

#define LED_GPIO_PORT                  GPIOC
#define LED_GPIO_PIN                   SYS_GPIO_PIN0
#define LED_GPIO_CLK_ENABLE()          do{ RCC->AHB1ENR |= 1 << 0; }while(0)   /* PA口时钟使能 */

#define LED_ON         GPIO_ResetBits(LED_GPIO_PORT,LED_GPIO_PIN);
#define LED_OFF         GPIO_SetBits(LED_GPIO_PORT,LED_GPIO_PIN);

/* LED取反定义 */
#define LED_TOGGLE()   do{ LED_GPIO_PORT->ODR^=LED_GPIO_PIN; }while(0)

/*---------------------------------------USART---------------------------------------------*/

/* 引脚 和 串口 定义 
 * 默认是针对USART1的.
 * 注意: 通过修改这12个宏定义,可以支持USART1~UART7任意一个串口.
 */
#define USART_TX_GPIO_PORT                  GPIOA
#define USART_TX_GPIO_PIN                   SYS_GPIO_PIN9
#define USART_TX_GPIO_AF                    7                           /* AF功能选择 */
#define USART_TX_GPIO_CLK_ENABLE()          do{ RCC->AHB1ENR |= 1 << 0; }while(0)   /* PA口时钟使能 */

#define USART_RX_GPIO_PORT                  GPIOA
#define USART_RX_GPIO_PIN                   SYS_GPIO_PIN10
#define USART_RX_GPIO_AF                    7                           /* AF功能选择 */
#define USART_RX_GPIO_CLK_ENABLE()          do{ RCC->AHB1ENR |= 1 << 0; }while(0)   /* PA口时钟使能 */

#define USART_UX                            USART1
#define USART_UX_IRQn                       USART1_IRQn
#define USART_UX_IRQHandler                 USART1_IRQHandler
#define USART_UX_CLK_ENABLE()               do{ RCC->APB2ENR |= 1 << 4; }while(0)   /* USART1 时钟使能 */

#define USART_REC_LEN               200             /* 定义最大接收字节数 200 */
#define USART_EN_RX                 1               /* 使能（1）/禁止（0）串口1接收 */

#define USART_RX_STA_DONE             0x8000
#define USART_RX_STA_CR               0x4000
#define USART_RX_STA_LEN_MASK         0x3FFF
#define DBGCTRL_MSG_Q_SIZE            8
#define DBGCTRL_CMD_Q_SIZE            4
#define DBGCTRL_EVENT_Q_SIZE          8
#define DBGCTRL_STEP_TRACE_SIZE       32

#endif











