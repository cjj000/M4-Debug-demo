#ifndef __DATA_H
#define __DATA_H

#include "sys.h"

/*---------------------------------------Debug Ctrl---------------------------------------------*/

/* DBGCTRL 相关消息队列和单步轨迹缓存尺寸。 */
#define DBGCTRL_MSG_Q_SIZE            8
#define DBGCTRL_CMD_Q_SIZE            4
#define DBGCTRL_EVENT_Q_SIZE          8
#define DBGCTRL_STEP_TRACE_SIZE       32

typedef struct
{
    INT16U len;
    INT8U  data[USART_REC_LEN];
} DBGCTRL_MSG;

typedef enum
{
    DBGCTRL_MODE_NORMAL = 0u,
    DBGCTRL_MODE_STOP,
    DBGCTRL_MODE_SINGLE_STEP,
} DBGCTRL_MODE;

typedef enum
{
    DBGCTRL_RUN_IDLE = 0u,
    DBGCTRL_RUN_ARMED,
    DBGCTRL_RUN_SINGLE_STEP,
    DBGCTRL_RUN_STOPPED,
} DBGCTRL_RUN_STATE;

typedef struct
{
    DBGCTRL_RUN_STATE state;
    uint32_t break_addr;
    uint16_t step_total;
    uint16_t step_left;
} DBGCTRL_SESSION;

typedef struct
{
    DBGCTRL_MODE mode;
    uint32_t break_addr;
    uint16_t step_count;
} DBGCTRL_CMD_MSG;

typedef enum
{
    DBGCTRL_EVT_BREAKPOINT = 1u,
    DBGCTRL_EVT_SINGLE_STEP,
} DBGCTRL_EVENT_TYPE;

typedef struct
{
    uint32_t r0;
    uint32_t r1;
    uint32_t r2;
    uint32_t r3;
    uint32_t r12;
    uint32_t lr;
    uint32_t pc;
    uint32_t xpsr;
} DBGCTRL_STACK_FRAME;

typedef struct
{
    DBGCTRL_EVENT_TYPE type;
    DBGCTRL_MODE mode;
    uint32_t pc;
    uint32_t lr;
    uint32_t xpsr;
    uint32_t dfsr;
    uint16_t step_left;
} DBGCTRL_EVENT_MSG;

extern OS_EVENT *g_my_sem;
extern OS_EVENT *g_tx_msg_q;

extern uint8_t  g_usart_rx_buf[USART_REC_LEN];      /* 接收缓冲,最大USART_REC_LEN个字节.末字节为换行符 */
extern uint16_t g_usart_rx_sta;                     /* 接收状态标记 */

#endif
