#include "sys.h"
#include "data.h"
#include "sysfunc.h"
#include <string.h>
#include <stdio.h>

OS_EVENT *g_my_sem;                                      /* 串口接收完成同步信号量 */

volatile uint32_t g_dwt_test_counter = 0u;                /* 主任务周期性写入, 用于 DWT 数据地址比较 */
volatile uint32_t g_dwt_test_magic_value = 0u;            /* 主任务周期性写入固定值, 用于 DWT 数据值/地址+值比较 */

/*******************************************************************************
 * Name        : App_SyncCreate
 * Descript    : 同步对象创建函数
 * Input       : no
 * Output      : no
 * Note        : 创建串口接收信号量, 并初始化调试控制模块使用的消息队列。
 *******************************************************************************/
void App_SyncCreate(void)
{
    g_my_sem = OSSemCreate(0);
    AppDbgctrl_Create();
}

/*******************************************************************************
 * Name        : APP_TASK_MAIN
 * Descript    : 主任务
 * Input       : no
 * Output      : no
 * Note        : 周期性执行 RAM 闪灯逻辑, 同时写入 DWT 测试变量。
 *******************************************************************************/
void APP_TASK_MAIN(void)
{
    static const uint32_t blink_freq_tbl[] = {2u, 5u, 10u, 20u};
    static uint8_t dwt_test_info_posted = 0u;
    uint32_t i;
    char txbuf[USART_REC_LEN];

    if (dwt_test_info_posted == 0u)
    {
        dwt_test_info_posted = 1u;
        snprintf(txbuf,
                 sizeof(txbuf),
                 "DWT test addr: counter=0x%08lX magic=0x%08lX ramfunc=0x%08lX\r\n",
                 (unsigned long)&g_dwt_test_counter,
                 (unsigned long)&g_dwt_test_magic_value,
                 (unsigned long)APP_TASK_MAIN_RamLedBlink);
        PostTxText(txbuf);
    }

    while (1)
    {
        for (i = 0u; i < (sizeof(blink_freq_tbl) / sizeof(blink_freq_tbl[0])); i++)
        {
            uint32_t toggle_count = blink_freq_tbl[i] * 4u;
            uint32_t j;

            /* RAM 版本闪灯函数每次持续半个周期, 2 秒内需要执行 4 * frequency 次翻转。 */
            for (j = 0u; j < toggle_count; j++)
            {
                g_dwt_test_counter++;
                if ((g_dwt_test_counter & 0x03u) == 0u)
                {
                    g_dwt_test_magic_value = 0xA5A55A5AUL;
                }
                else
                {
                    g_dwt_test_magic_value = g_dwt_test_counter;
                }

                APP_TASK_MAIN_RamLedBlink(blink_freq_tbl[i]);
            }
        }
    }
}

/*******************************************************************************
 * Name        : APP_TASK_RX
 * Descript    : 串口接收处理任务
 * Input       : no
 * Output      : no
 * Note        : 只负责取出完整串口帧, 解析和投递交给调试控制模块。
 *******************************************************************************/
void APP_TASK_RX(void)
{
    INT8U err;
    OS_CPU_SR cpu_sr = 0u;

    while (1)
    {
        INT8U frame[USART_REC_LEN];
        INT16U uart_len;

        OSSemPend(g_my_sem, 0, &err);
        if (err != OS_ERR_NONE)
        {
            continue;
        }

        OS_ENTER_CRITICAL();
        if ((g_usart_rx_sta & USART_RX_STA_DONE) == 0u)
        {
            OS_EXIT_CRITICAL();
            continue;
        }

        uart_len = g_usart_rx_sta & USART_RX_STA_LEN_MASK;
        memcpy(frame, g_usart_rx_buf, uart_len);
        g_usart_rx_sta = 0;
        OS_EXIT_CRITICAL();

        AppDbgctrl_PostRxFrame(frame, uart_len);
    }
}

/*******************************************************************************
 * Name        : APP_TASK_TX
 * Descript    : 串口发送任务
 * Input       : no
 * Output      : no
 * Note        : 阻塞等待发送消息队列, 取出消息后通过 USART1 逐字节发送。
 *******************************************************************************/
void APP_TASK_TX(void)
{
    INT8U err;

    while (1)
    {
        DBGCTRL_MSG *msg;
        INT16U i;

        msg = (DBGCTRL_MSG *)OSQPend(g_tx_msg_q, 0, &err);
        if ((err != OS_ERR_NONE) || (msg == (DBGCTRL_MSG *)0))
        {
            continue;
        }

        for (i = 0u; i < msg->len; i++)
        {
            USART_SendData(USART_UX, msg->data[i]);
            while (USART_GetFlagStatus(USART_UX, USART_FLAG_TC) != SET)
            {
            }
        }
        FreeTxMsg(msg);
    }
}

/*******************************************************************************
 * Name        : APP_TASK_DBGCTRL
 * Descript    : 调试模式控制任务
 * Input       : no
 * Output      : no
 * Note        : 任务入口保留在 app_task.c, 具体状态切换由 app_dbgctrl.c 实现。
 *******************************************************************************/
void APP_TASK_DBGCTRL(void)
{
    AppDbgctrl_TaskLoop();
}

/*******************************************************************************
 * Name        : DebugMon_HandlerC
 * Descript    : DebugMonitor 异常处理入口
 * Input       : frame: 异常入栈时保存的寄存器现场
 * Output      : no
 * Note        : 入口保留在 app_task.c; 具体调试会话状态机由 AppDbgctrl_OnDebugMon 处理。
 *******************************************************************************/
void DebugMon_HandlerC(DBGCTRL_STACK_FRAME *frame)
{
    uint32_t dfsr = SCB->DFSR;

    if ((CoreDebug->DEMCR & CoreDebug_DEMCR_MON_EN_Msk) == 0u)
    {
        SCB->DFSR = dfsr;
        return;
    }

    AppDbgctrl_OnDebugMon(frame, dfsr);
}
