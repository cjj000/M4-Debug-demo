#ifndef __DATA_H
#define __DATA_H

#include "sys.h"

/*---------------------------------------Debug Ctrl---------------------------------------------*/

/* DBGCTRL 相关消息队列和单步轨迹缓存尺寸。 */
#define DBGCTRL_MSG_Q_SIZE            40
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
    DBGCTRL_MODE_DWT_OFF,
    DBGCTRL_MODE_DWT_INSN_ADDR,
    DBGCTRL_MODE_DWT_DATA_ADDR,
    DBGCTRL_MODE_DWT_DATA_VALUE,
    DBGCTRL_MODE_DWT_ADDR_VALUE,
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
    uint16_t step_total;        /* step 命令要求的调试触发总次数, 包含起始断点命中 */
    uint16_t step_left;         /* 剩余调试触发次数, 起始断点命中时会先减 1 */
} DBGCTRL_SESSION;

typedef struct
{
    DBGCTRL_MODE mode;
    uint32_t break_addr;
    uint16_t step_count;        /* step 命令的调试触发次数, 包含起始断点命中 */
    uint8_t fpb_comp;           /* FPB 代码比较器编号; 主 SRAM 使用 BKPT 时不占用该比较器 */
    uint8_t dwt_comp;           /* DWT 主比较器编号: PC/data 使用自身; data-val 使用地址比较器 */
    uint8_t dwt_value_comp;     /* DWT 数据值比较器编号, 用于 val/data-val 数据值条件 */
    uint8_t dwt_mask_bits;      /* DWT 地址比较忽略的低地址位数, 0 表示精确匹配 */
    uint8_t dwt_data_size;      /* DWT 数据值比较宽度: byte/halfword/word */
    uint8_t dwt_access_mode;    /* DWT 数据访问类型: read/write/readwrite */
    uint32_t dwt_addr;          /* DWT 指令地址或数据地址比较目标 */
    uint32_t dwt_value;         /* DWT 数据值比较目标 */
} DBGCTRL_CMD_MSG;

typedef enum
{
    DBGCTRL_EVT_BREAKPOINT = 1u,
    DBGCTRL_EVT_SINGLE_STEP,
    DBGCTRL_EVT_DWT,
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
    uint16_t step_left;         /* 当前 step 会话剩余的调试触发次数 */
    uint8_t dwt_matched;        /* DWT 命中比较器掩码, bit0~bit3 对应 comparator 0~3 */
} DBGCTRL_EVENT_MSG;

extern OS_EVENT *g_my_sem;
extern OS_EVENT *g_tx_msg_q;

extern uint8_t  g_usart_rx_buf[USART_REC_LEN];      /* 接收缓冲,最大USART_REC_LEN个字节.末字节为换行符 */
extern uint16_t g_usart_rx_sta;                     /* 接收状态标记 */

#endif
