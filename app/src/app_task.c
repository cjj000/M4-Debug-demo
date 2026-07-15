#include "sys.h"
#include "data.h"
#include "sysfunc.h"
#include <string.h>
#include <stdio.h>

OS_EVENT *g_my_sem;                                      /* 串口接收完成同步信号量 */

OS_EVENT *g_tx_msg_q;                                    /* 串口发送任务消息队列句柄 */
static void *g_tx_msg_q_tbl[DBGCTRL_MSG_Q_SIZE];         /* 串口发送任务消息队列存储区 */
static DBGCTRL_MSG g_tx_msg_pool[DBGCTRL_MSG_Q_SIZE];    /* 串口发送消息池 */
static INT8U g_tx_msg_used[DBGCTRL_MSG_Q_SIZE];          /* 串口发送消息池使用标记 */

static OS_EVENT *g_dbgctrl_cmd_q;                        /* DBGCTRL 任务命令队列句柄 */
static void *g_dbgctrl_cmd_q_tbl[DBGCTRL_CMD_Q_SIZE];    /* DBGCTRL 命令队列存储区 */
static DBGCTRL_CMD_MSG g_dbgctrl_cmd_pool[DBGCTRL_CMD_Q_SIZE];
static INT8U g_dbgctrl_cmd_used[DBGCTRL_CMD_Q_SIZE];

static OS_EVENT *g_dbgctrl_evt_q;                        /* DBGCTRL 事件队列句柄 */
static void *g_dbgctrl_evt_q_tbl[DBGCTRL_EVENT_Q_SIZE];  /* DBGCTRL 事件队列存储区 */
static DBGCTRL_EVENT_MSG g_dbgctrl_evt_pool[DBGCTRL_EVENT_Q_SIZE];
static INT8U g_dbgctrl_evt_used[DBGCTRL_EVENT_Q_SIZE];
static DBGCTRL_EVENT_MSG g_dbgctrl_step_trace[DBGCTRL_STEP_TRACE_SIZE]; /* 单步期间暂存的调试事件轨迹, 等单步结束后统一输出 */
static volatile uint16_t g_dbgctrl_step_trace_count = 0u;            /* 当前已缓存的单步轨迹条目数 */
static volatile uint8_t g_dbgctrl_step_trace_overflow = 0u;          /* 单步轨迹是否因缓存写满而发生过截断 */

typedef struct
{
    uint32_t systick_ctrl;
    uint32_t shcsr;
    uint8_t active;
} DBGCTRL_STEP_GUARD;

static volatile DBGCTRL_MODE g_dbgctrl_mode = DBGCTRL_MODE_NORMAL;

static volatile DBGCTRL_SESSION g_dbgctrl_session = {DBGCTRL_RUN_IDLE, 0u, 0u, 0u};
static volatile DBGCTRL_STEP_GUARD g_dbgctrl_step_guard = {0u, 0u, 0u};

/*******************************************************************************
 * Name        : ResetDbgctrlStepTrace
 * Descript    : 单步轨迹缓存清空函数
 * Input       : no
 * Output      : no
 * Note        : 在开始新的 stop/step 会话前清空已缓存的调试事件
 *******************************************************************************/
static void ResetDbgctrlStepTrace(void)
{
    g_dbgctrl_step_trace_count = 0u;
    g_dbgctrl_step_trace_overflow = 0u;
}

/*******************************************************************************
 * Name        : RecordDbgctrlStepTrace
 * Descript    : 单步轨迹缓存记录函数
 * Input       : evt_msg: 当前 DebugMon 记录到的事件现场
 * Output      : no
 * Note        : 单步窗口期间先缓存现场, 避免每一步都唤醒高优先级调试任务
 *******************************************************************************/
static void RecordDbgctrlStepTrace(const DBGCTRL_EVENT_MSG *evt_msg)
{
    if ((evt_msg == (const DBGCTRL_EVENT_MSG *)0) ||
        (g_dbgctrl_step_trace_count >= DBGCTRL_STEP_TRACE_SIZE))
    {
        if (evt_msg != (const DBGCTRL_EVENT_MSG *)0)
        {
            g_dbgctrl_step_trace_overflow = 1u;
        }
        return;
    }

    g_dbgctrl_step_trace[g_dbgctrl_step_trace_count] = *evt_msg;
    g_dbgctrl_step_trace_count++;
}

/*******************************************************************************
 * Name        : FlushDbgctrlStepTrace
 * Descript    : 单步轨迹缓存刷新函数
 * Input       : no
 * Output      : no
 * Note        : 单步结束后由 DBGCTRL 任务统一输出缓存中的轨迹记录
 *******************************************************************************/
static void FlushDbgctrlStepTrace(void)
{
    uint16_t i;

    for (i = 0u; i < g_dbgctrl_step_trace_count; i++)
    {
        PostDbgctrlEventText(&g_dbgctrl_step_trace[i]);
    }

    if (g_dbgctrl_step_trace_overflow != 0u)
    {
        PostTxText("DBG EVT trace truncated\r\n");
    }

    g_dbgctrl_step_trace_count = 0u;
    g_dbgctrl_step_trace_overflow = 0u;
}

/*******************************************************************************
 * Name        : EnterDbgctrlStepGuard
 * Descript    : 单步隔离窗口进入函数
 * Input       : no
 * Output      : no
 * Note        : 在打开 MON_STEP 前暂时屏蔽 SysTick 和 PendSV, 尽量让
 *               单步持续跟随被调试线程而不是被 RTOS 调度路径打断
 *******************************************************************************/
static void EnterDbgctrlStepGuard(void)
{
    if (g_dbgctrl_step_guard.active != 0u)
    {
        return;
    }

    g_dbgctrl_step_guard.systick_ctrl = SysTick->CTRL;
    g_dbgctrl_step_guard.shcsr = SCB->SHCSR;
    g_dbgctrl_step_guard.active = 1u;

    SysTick->CTRL &= ~SysTick_CTRL_TICKINT_Msk;
    SCB->ICSR = SCB_ICSR_PENDSVCLR_Msk;
    SCB->SHCSR &= ~(SCB_SHCSR_SYSTICKACT_Msk | SCB_SHCSR_PENDSVACT_Msk);
    __DSB();
    __ISB();
}

/*******************************************************************************
 * Name        : ExitDbgctrlStepGuard
 * Descript    : 单步隔离窗口退出函数
 * Input       : no
 * Output      : no
 * Note        : 在单步完成或模式切换时恢复被临时关闭的时基和中断配置
 *******************************************************************************/
static void ExitDbgctrlStepGuard(void)
{
    if (g_dbgctrl_step_guard.active == 0u)
    {
        return;
    }

    SysTick->CTRL = g_dbgctrl_step_guard.systick_ctrl;
    SCB->SHCSR = g_dbgctrl_step_guard.shcsr;

    g_dbgctrl_step_guard.active = 0u;
    __DSB();
    __ISB();
}

/*******************************************************************************
 * Name        : App_SyncCreate
 * Descript    : 同步对象创建函数
 * Input       : no
 * Output      : no
 * Note        : 创建串口接收信号量、串口发送队列和 DBGCTRL 命令队列
 *******************************************************************************/
void App_SyncCreate(void)
{
    g_my_sem = OSSemCreate(0);
    g_tx_msg_q = OSQCreate(&g_tx_msg_q_tbl[0], DBGCTRL_MSG_Q_SIZE);
    g_dbgctrl_cmd_q = OSQCreate(&g_dbgctrl_cmd_q_tbl[0], DBGCTRL_CMD_Q_SIZE);
    g_dbgctrl_evt_q = OSQCreate(&g_dbgctrl_evt_q_tbl[0], DBGCTRL_EVENT_Q_SIZE);
}

/*******************************************************************************
 * Name        : AllocTxMsg
 * Descript    : 串口发送消息池申请函数
 * Input       : no
 * Output      : no
 * Note        : 从静态发送消息池中申请一个空闲消息块
 *******************************************************************************/
DBGCTRL_MSG *AllocTxMsg(void)
{
    INT8U i;
    OS_CPU_SR cpu_sr = 0u;

    OS_ENTER_CRITICAL();
    for (i = 0u; i < DBGCTRL_MSG_Q_SIZE; i++)
    {
        if (g_tx_msg_used[i] == 0u)
        {
            g_tx_msg_used[i] = 1u;
            OS_EXIT_CRITICAL();

            memset(&g_tx_msg_pool[i], 0, sizeof(DBGCTRL_MSG));
            return &g_tx_msg_pool[i];
        }
    }
    OS_EXIT_CRITICAL();

    return (DBGCTRL_MSG *)0;
}

/*******************************************************************************
 * Name        : FreeTxMsg
 * Descript    : 串口发送消息池释放函数
 * Input       : no
 * Output      : no
 * Note        : 将已使用的发送消息块归还到静态消息池
 *******************************************************************************/
void FreeTxMsg(DBGCTRL_MSG *msg)
{
    INT8U i;
    OS_CPU_SR cpu_sr = 0u;

    if (msg == (DBGCTRL_MSG *)0)
    {
        return;
    }

    OS_ENTER_CRITICAL();
    for (i = 0u; i < DBGCTRL_MSG_Q_SIZE; i++)
    {
        if (msg == &g_tx_msg_pool[i])
        {
            g_tx_msg_used[i] = 0u;
            break;
        }
    }
    OS_EXIT_CRITICAL();
}

/*******************************************************************************
 * Name        : AllocDbgctrlCmd
 * Descript    : DBGCTRL 命令消息池申请函数
 * Input       : no
 * Output      : no
 * Note        : 从静态命令消息池中申请一个空闲命令块
 *******************************************************************************/
static DBGCTRL_CMD_MSG *AllocDbgctrlCmd(void)
{
    INT8U i;
    OS_CPU_SR cpu_sr = 0u;

    OS_ENTER_CRITICAL();
    for (i = 0u; i < DBGCTRL_CMD_Q_SIZE; i++)
    {
        if (g_dbgctrl_cmd_used[i] == 0u)
        {
            g_dbgctrl_cmd_used[i] = 1u;
            OS_EXIT_CRITICAL();

            memset(&g_dbgctrl_cmd_pool[i], 0, sizeof(DBGCTRL_CMD_MSG));
            return &g_dbgctrl_cmd_pool[i];
        }
    }
    OS_EXIT_CRITICAL();

    return (DBGCTRL_CMD_MSG *)0;
}

/*******************************************************************************
 * Name        : FreeDbgctrlCmd
 * Descript    : DBGCTRL 命令消息池释放函数
 * Input       : no
 * Output      : no
 * Note        : 将已使用的 DBGCTRL 命令块归还到静态消息池
 *******************************************************************************/
static void FreeDbgctrlCmd(DBGCTRL_CMD_MSG *msg)
{
    INT8U i;
    OS_CPU_SR cpu_sr = 0u;

    if (msg == (DBGCTRL_CMD_MSG *)0)
    {
        return;
    }

    OS_ENTER_CRITICAL();
    for (i = 0u; i < DBGCTRL_CMD_Q_SIZE; i++)
    {
        if (msg == &g_dbgctrl_cmd_pool[i])
        {
            g_dbgctrl_cmd_used[i] = 0u;
            break;
        }
    }
    OS_EXIT_CRITICAL();
}

/*******************************************************************************
 * Name        : AllocDbgctrlEvt
 * Descript    : DBGCTRL 事件消息池申请函数
 * Input       : no
 * Output      : no
 * Note        : 从静态事件消息池中申请一个空闲事件块
 *******************************************************************************/
DBGCTRL_EVENT_MSG *AllocDbgctrlEvt(void)
{
    INT8U i;
    OS_CPU_SR cpu_sr = 0u;

    OS_ENTER_CRITICAL();
    for (i = 0u; i < DBGCTRL_EVENT_Q_SIZE; i++)
    {
        if (g_dbgctrl_evt_used[i] == 0u)
        {
            g_dbgctrl_evt_used[i] = 1u;
            OS_EXIT_CRITICAL();

            memset(&g_dbgctrl_evt_pool[i], 0, sizeof(DBGCTRL_EVENT_MSG));
            return &g_dbgctrl_evt_pool[i];
        }
    }
    OS_EXIT_CRITICAL();

    return (DBGCTRL_EVENT_MSG *)0;
}

/*******************************************************************************
 * Name        : FreeDbgctrlEvt
 * Descript    : DBGCTRL 事件消息池释放函数
 * Input       : no
 * Output      : no
 * Note        : 将已使用的 DBGCTRL 事件块归还到静态消息池
 *******************************************************************************/
void FreeDbgctrlEvt(DBGCTRL_EVENT_MSG *msg)
{
    INT8U i;
    OS_CPU_SR cpu_sr = 0u;

    if (msg == (DBGCTRL_EVENT_MSG *)0)
    {
        return;
    }

    OS_ENTER_CRITICAL();
    for (i = 0u; i < DBGCTRL_EVENT_Q_SIZE; i++)
    {
        if (msg == &g_dbgctrl_evt_pool[i])
        {
            g_dbgctrl_evt_used[i] = 0u;
            break;
        }
    }
    OS_EXIT_CRITICAL();
}

/*******************************************************************************
 * Name        : APP_TASK_MAIN
 * Descript    : 主任务
 * Input       : no
 * Output      : no
 * Note        : 
 *******************************************************************************/
void APP_TASK_MAIN(void)
{
    static const uint32_t blink_freq_tbl[] = {2u, 5u, 10u, 20u};
    uint32_t i;

    while (1)
    {
        for (i = 0u; i < (sizeof(blink_freq_tbl) / sizeof(blink_freq_tbl[0])); i++)
        {
            uint32_t toggle_count = blink_freq_tbl[i] * 4u;
            uint32_t j;

            /* RAM 版本闪灯函数每次持续半个周期, 2 秒内需要执行 4 * frequency 次翻转。 */
            for (j = 0u; j < toggle_count; j++)
            {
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
 * Note        : 等待串口接收完成信号量, 解析模式选择命令并投递给 DBGCTRL 任务
 *******************************************************************************/
void APP_TASK_RX(void)
{
    INT8U err;
    OS_CPU_SR cpu_sr = 0u;

    while (1)
    {
        DBGCTRL_CMD_MSG *cmd_msg;
        INT8U frame[USART_REC_LEN];
        INT16U uart_len;

        /* 等待串口 ISR 在收到一整帧后发来的同步信号。 */
        OSSemPend(g_my_sem, 0, &err);
        if (err != OS_ERR_NONE)
        {
            continue;
        }

        /* 在临界区内复制一整帧, 避免复制过程中被新的串口中断改写。 */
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

        /* 当前解析模式、断点地址和单步次数命令。 */
        cmd_msg = AllocDbgctrlCmd();
        if (cmd_msg == (DBGCTRL_CMD_MSG *)0)
        {
            PostTxText("DBGCTRL queue full\r\n");
            continue;
        }

        if (ParseDbgctrlCmd(frame, uart_len, cmd_msg) == 0u)
        {
            FreeDbgctrlCmd(cmd_msg);
            PostTxText("Unknown mode\r\n");
            continue;
        }

        /* 将解析结果投递给 DBGCTRL 任务, 由它统一管理调试模式状态。 */
        if (OSQPost(g_dbgctrl_cmd_q, cmd_msg) != OS_ERR_NONE)
        {
            FreeDbgctrlCmd(cmd_msg);
            PostTxText("DBGCTRL post failed\r\n");
        }
    }
}

/*******************************************************************************
 * Name        : APP_TASK_TX
 * Descript    : 串口发送任务
 * Input       : no
 * Output      : no
 * Note        : 阻塞等待发送消息队列, 取出消息后通过 USART1 逐字节发送
 *******************************************************************************/
void APP_TASK_TX(void)
{
    INT8U err;

    while (1)
    {
        DBGCTRL_MSG *msg;
        INT16U i;

        /* 发送任务只做一件事: 阻塞等待待发送消息并逐字节输出。 */
        msg = (DBGCTRL_MSG *)OSQPend(g_tx_msg_q, 0, &err);
        if ((err != OS_ERR_NONE) || (msg == (DBGCTRL_MSG *)0))
        {
            continue;
        }

        for (i = 0u; i < msg->len; i++)
        {
            /* 采用阻塞发送, 保证消息按顺序完整发出。 */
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
 * Note        : 接收 RX 任务投递的模式命令, 在非 debug/停止/单步三种模式之间切换
 *******************************************************************************/
void APP_TASK_DBGCTRL(void)
{
    INT8U err;
    OS_EVENT *events_pend[3];
    OS_EVENT *events_rdy[3];
    void *msgs_rdy[3];

    events_pend[0] = g_dbgctrl_cmd_q;
    events_pend[1] = g_dbgctrl_evt_q;
    events_pend[2] = (OS_EVENT *)0;

    while (1)
    {
        INT16U ready_nbr;
        INT16U i;

        /* DBGCTRL 同时等待模式命令和 DebugMon 事件。 */
        ready_nbr = OSEventPendMulti(events_pend, events_rdy, msgs_rdy, 0u, &err);
        if ((err != OS_ERR_NONE) || (ready_nbr == 0u))
        {
            continue;
        }

        for (i = 0u; events_rdy[i] != (OS_EVENT *)0; i++)
        {
            if (events_rdy[i] == g_dbgctrl_cmd_q)
            {
                DBGCTRL_CMD_MSG *msg = (DBGCTRL_CMD_MSG *)msgs_rdy[i];
                char txbuf[USART_REC_LEN];
                INT8U bp_armed;    /* 断点配置结果: 1 表示已打上, 0 表示未打上; 触发后才会产生 DBG EVT */

                if (msg == (DBGCTRL_CMD_MSG *)0)
                {
                    continue;
                }

                /* 当前仅保存模式状态, 具体模式行为由会话状态机驱动。 */
                g_dbgctrl_mode = msg->mode;
                bp_armed = ApplyDbgctrlMode(g_dbgctrl_mode, msg->break_addr);

                switch (g_dbgctrl_mode)
                {
                    case DBGCTRL_MODE_NORMAL:
                        (void)OSTaskResume(APP_TASK_MAIN_PRIO);
                        ExitDbgctrlStepGuard();
                        g_dbgctrl_session.state = DBGCTRL_RUN_IDLE;
                        g_dbgctrl_session.break_addr = 0u;
                        g_dbgctrl_session.step_total = 0u;
                        g_dbgctrl_session.step_left = 0u;
                        ResetDbgctrlStepTrace();
                        PostTxText("Mode -> NORMAL\r\n");
                        break;

                    case DBGCTRL_MODE_STOP:
                        (void)OSTaskResume(APP_TASK_MAIN_PRIO);
                        ExitDbgctrlStepGuard();
                        ResetDbgctrlStepTrace();
                        g_dbgctrl_session.state = (bp_armed != 0u) ? DBGCTRL_RUN_ARMED : DBGCTRL_RUN_IDLE;
                        g_dbgctrl_session.break_addr = msg->break_addr;
                        g_dbgctrl_session.step_total = 0u;
                        g_dbgctrl_session.step_left = 0u;
                        snprintf(txbuf,
                                 sizeof(txbuf),
                                 "Mode -> STOP @0x%08lX, bp=%s\r\n",
                                 (unsigned long)msg->break_addr,
                                 (bp_armed != 0u) ? "ARMED" : "FAILED");
                        PostTxText(txbuf);
                        break;

                    case DBGCTRL_MODE_SINGLE_STEP:
                        (void)OSTaskResume(APP_TASK_MAIN_PRIO);
                        ExitDbgctrlStepGuard();
                        ResetDbgctrlStepTrace();
                        g_dbgctrl_session.state = (bp_armed != 0u) ? DBGCTRL_RUN_ARMED : DBGCTRL_RUN_IDLE;
                        g_dbgctrl_session.break_addr = msg->break_addr;
                        g_dbgctrl_session.step_total = msg->step_count;
                        g_dbgctrl_session.step_left = msg->step_count;
                        snprintf(txbuf,
                                 sizeof(txbuf),
                                 "Mode -> SINGLE_STEP @0x%08lX, count=%u, bp=%s\r\n",
                                 (unsigned long)msg->break_addr,
                                 (unsigned int)msg->step_count,
                                 (bp_armed != 0u) ? "ARMED" : "FAILED");
                        PostTxText(txbuf);
                        break;

                    default:
                        break;
                }

                FreeDbgctrlCmd(msg);
            }
            else if (events_rdy[i] == g_dbgctrl_evt_q)
            {
                DBGCTRL_EVENT_MSG *evt_msg = (DBGCTRL_EVENT_MSG *)msgs_rdy[i];

                if ((evt_msg != (DBGCTRL_EVENT_MSG *)0) &&
                    (g_dbgctrl_session.state == DBGCTRL_RUN_STOPPED) &&
                    ((evt_msg->type == DBGCTRL_EVT_BREAKPOINT) ||
                     (evt_msg->type == DBGCTRL_EVT_SINGLE_STEP)))
                {
                    ExitDbgctrlStepGuard();
                    (void)OSTaskSuspend(APP_TASK_MAIN_PRIO);
                }

                if (evt_msg != (DBGCTRL_EVENT_MSG *)0)
                {
                    if ((evt_msg->mode == DBGCTRL_MODE_SINGLE_STEP) &&
                        (evt_msg->type == DBGCTRL_EVT_SINGLE_STEP))
                    {
                        FlushDbgctrlStepTrace();
                    }
                    else
                    {
                        PostDbgctrlEventText(evt_msg);
                    }
                }
                FreeDbgctrlEvt(evt_msg);
            }
        }
    }
}

/*******************************************************************************
 * Name        : DebugMon_HandlerC
 * Descript    : DebugMonitor 异常处理函数
 * Input       : frame: 异常入栈时保存的寄存器现场
 * Output      : no
 * Note        : 在断点或单步异常发生时推进调试状态机, 并将现场信息投递给 DBGCTRL 任务
 *******************************************************************************/
void DebugMon_HandlerC(DBGCTRL_STACK_FRAME *frame)
{
    DBGCTRL_EVENT_MSG *evt_msg;
    uint32_t dfsr = SCB->DFSR;
    INT8U post_evt = 1u;
    DBGCTRL_EVENT_TYPE evt_type;
    uint16_t step_left;

    if ((CoreDebug->DEMCR & CoreDebug_DEMCR_MON_EN_Msk) == 0u)
    {
        SCB->DFSR = dfsr;
        return;
    }

    if ((g_dbgctrl_mode == DBGCTRL_MODE_NORMAL) ||
        (g_dbgctrl_session.state == DBGCTRL_RUN_IDLE))
    {
        SCB->DFSR = dfsr;
        return;
    }

    if (g_dbgctrl_evt_q == (OS_EVENT *)0)
    {
        SCB->DFSR = dfsr;
        return;
    }

    if (g_dbgctrl_session.state == DBGCTRL_RUN_ARMED)
    {
        /* 软件 BKPT 断点命中后需要恢复原指令, 并修正异常栈中的 PC。 */
        DbgBreakpointOnHit(frame, dfsr);

        if (g_dbgctrl_mode == DBGCTRL_MODE_SINGLE_STEP)
        {
            EnterDbgctrlStepGuard();
            CoreDebug->DEMCR |= CoreDebug_DEMCR_MON_STEP_Msk;
            g_dbgctrl_session.state = DBGCTRL_RUN_SINGLE_STEP;
            evt_type = DBGCTRL_EVT_BREAKPOINT;
            step_left = g_dbgctrl_session.step_left;
            ResetDbgctrlStepTrace();
            post_evt = 0u;
        }
        else
        {
            g_dbgctrl_session.state = DBGCTRL_RUN_STOPPED;
            evt_type = DBGCTRL_EVT_BREAKPOINT;
            step_left = g_dbgctrl_session.step_left;
        }
    }
    else
    {
        evt_type = DBGCTRL_EVT_SINGLE_STEP;

        if (g_dbgctrl_session.step_left > 0u)
        {
            g_dbgctrl_session.step_left--;
        }

        step_left = g_dbgctrl_session.step_left;

        if (g_dbgctrl_session.step_left == 0u)
        {
            CoreDebug->DEMCR &= ~CoreDebug_DEMCR_MON_STEP_Msk;
            ExitDbgctrlStepGuard();
            g_dbgctrl_session.state = DBGCTRL_RUN_STOPPED;
        }
        else
        {
            post_evt = 0u;
        }
    }

    SCB->DFSR = dfsr;

#if SYS_SUPPORT_OS
    OSIntEnter();
#endif

    evt_msg = AllocDbgctrlEvt();
    if (evt_msg == (DBGCTRL_EVENT_MSG *)0)
    {
#if SYS_SUPPORT_OS
        OSIntExit();
#endif
        return;
    }

    evt_msg->mode = g_dbgctrl_mode;
    evt_msg->pc = frame->pc;
    evt_msg->lr = frame->lr;
    evt_msg->xpsr = frame->xpsr;
    evt_msg->dfsr = dfsr;
    evt_msg->type = evt_type;
    evt_msg->step_left = step_left;

    if (g_dbgctrl_mode == DBGCTRL_MODE_SINGLE_STEP)
    {
        RecordDbgctrlStepTrace(evt_msg);
    }

    if (post_evt == 0u)
    {
        FreeDbgctrlEvt(evt_msg);
    }
    else if (OSQPost(g_dbgctrl_evt_q, evt_msg) != OS_ERR_NONE)
    {
        ResetDbgctrlStepTrace();
        FreeDbgctrlEvt(evt_msg);
    }

#if SYS_SUPPORT_OS
    OSIntExit();
#endif
}
