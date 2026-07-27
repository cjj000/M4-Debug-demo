#include "sys.h"
#include "data.h"
#include "sysfunc.h"
#include <string.h>
#include <stdio.h>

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
static DBGCTRL_EVENT_MSG g_dbgctrl_step_trace[DBGCTRL_STEP_TRACE_SIZE]; /* 单步期间缓存的调试事件轨迹 */
static volatile uint16_t g_dbgctrl_step_trace_count = 0u;               /* 当前已缓存的单步轨迹条目数 */
static volatile uint8_t g_dbgctrl_step_trace_overflow = 0u;             /* 单步轨迹是否因为缓存写满而被截断 */

typedef struct
{
    uint32_t systick_ctrl;
    uint32_t shcsr;
    uint8_t active;
} DBGCTRL_STEP_GUARD;

static volatile DBGCTRL_MODE g_dbgctrl_mode = DBGCTRL_MODE_NORMAL;       /* STOP/SINGLE_STEP 等代码执行控制模式 */
static volatile DBGCTRL_MODE g_dbgctrl_dwt_mode = DBGCTRL_MODE_DWT_OFF;  /* 当前 DWT 观察点模式, 独立于代码断点模式 */
static volatile uint8_t g_dbgctrl_dwt_stopped = 0u;                      /* DWT 命中后等待挂起主任务的停止标志 */
static volatile DBGCTRL_SESSION g_dbgctrl_session = {DBGCTRL_RUN_IDLE, 0u, 0u, 0u};
static volatile DBGCTRL_STEP_GUARD g_dbgctrl_step_guard = {0u, 0u, 0u};

/*******************************************************************************
 * Name        : ResetDbgctrlStepTrace
 * Descript    : 单步轨迹缓存清空函数
 * Input       : no
 * Output      : no
 * Note        : 在开始新的 stop/step 会话前清空已缓存的调试事件。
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
 * Note        : 单步窗口期间先缓存现场, 避免每一步都唤醒高优先级调试任务。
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
 * Note        : 单步结束后由 DBGCTRL 任务统一输出缓存中的轨迹记录。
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
 * Note        : 打开 MON_STEP 前暂时屏蔽 SysTick 和 PendSV, 尽量让单步跟随被调试任务。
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
 * Note        : 单步完成或模式切换时恢复被临时关闭的时基和中断配置。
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
 * Name        : AppDbgctrl_Create
 * Descript    : 调试控制相关队列创建函数
 * Input       : no
 * Output      : no
 * Note        : 由 App_SyncCreate 调用, 集中创建调试控制和发送任务使用的消息队列。
 *******************************************************************************/
void AppDbgctrl_Create(void)
{
    g_tx_msg_q = OSQCreate(&g_tx_msg_q_tbl[0], DBGCTRL_MSG_Q_SIZE);
    g_dbgctrl_cmd_q = OSQCreate(&g_dbgctrl_cmd_q_tbl[0], DBGCTRL_CMD_Q_SIZE);
    g_dbgctrl_evt_q = OSQCreate(&g_dbgctrl_evt_q_tbl[0], DBGCTRL_EVENT_Q_SIZE);
}

/*******************************************************************************
 * Name        : AllocTxMsg
 * Descript    : 串口发送消息池申请函数
 * Input       : no
 * Output      : 已申请的发送消息指针; 失败返回 0
 * Note        : 从静态发送消息池中申请一个空闲消息块。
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
 * Input       : msg: 待释放的发送消息
 * Output      : no
 * Note        : 将已使用的发送消息块归还到静态消息池。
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
 * Output      : 已申请的命令消息指针; 失败返回 0
 * Note        : 从静态命令消息池中申请一个空闲命令块。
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
 * Input       : msg: 待释放的命令消息
 * Output      : no
 * Note        : 将已使用的 DBGCTRL 命令块归还到静态消息池。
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
 * Output      : 已申请的事件消息指针; 失败返回 0
 * Note        : DebugMonitor 中也会调用, 因此只做静态池申请, 不使用动态内存。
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
 * Input       : msg: 待释放的事件消息
 * Output      : no
 * Note        : 将已使用的 DBGCTRL 事件块归还到静态消息池。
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
 * Name        : AppDbgctrl_PostRxFrame
 * Descript    : 串口调试命令投递函数
 * Input       : data: 串口接收到的一帧数据
 *               len: 数据长度
 * Output      : no
 * Note        : RX 任务只负责取帧, 具体解析和投递统一放到调试控制模块。
 *******************************************************************************/
void AppDbgctrl_PostRxFrame(const INT8U *data, INT16U len)
{
    DBGCTRL_CMD_MSG *cmd_msg;

    cmd_msg = AllocDbgctrlCmd();
    if (cmd_msg == (DBGCTRL_CMD_MSG *)0)
    {
        PostTxText("DBGCTRL queue full\r\n");
        return;
    }

    if (ParseDbgctrlCmd(data, len, cmd_msg) == 0u)
    {
        FreeDbgctrlCmd(cmd_msg);
        PostTxText("Unknown mode\r\n");
        return;
    }

    if (OSQPost(g_dbgctrl_cmd_q, cmd_msg) != OS_ERR_NONE)
    {
        FreeDbgctrlCmd(cmd_msg);
        PostTxText("DBGCTRL post failed\r\n");
    }
}

/*******************************************************************************
 * Name        : GetDwtAccessText
 * Descript    : DWT 访问类型文本转换函数
 * Input       : access_mode: DWTCTRL_ACCESS_READ/WRITE/READWRITE
 * Output      : 用于串口输出的访问类型字符串
 * Note        : 只用于命令确认信息, 不参与 DWT 硬件配置。
 *******************************************************************************/
static const char *GetDwtAccessText(uint8_t access_mode)
{
    switch (access_mode)
    {
        case DWTCTRL_ACCESS_READ:
            return "read";
        case DWTCTRL_ACCESS_WRITE:
            return "write";
        case DWTCTRL_ACCESS_READWRITE:
            return "readwrite";
        default:
            break;
    }

    return "unknown";
}

/*******************************************************************************
 * Name        : GetDwtSizeText
 * Descript    : DWT 数据宽度文本转换函数
 * Input       : data_size: DWTCTRL_SIZE_BYTE/HALFWORD/WORD
 * Output      : 用于串口输出的数据宽度字符串
 * Note        : 只用于命令确认信息, 不参与 DWT 硬件配置。
 *******************************************************************************/
static const char *GetDwtSizeText(uint8_t data_size)
{
    switch (data_size)
    {
        case DWTCTRL_SIZE_BYTE:
            return "byte";
        case DWTCTRL_SIZE_HALFWORD:
            return "halfword";
        case DWTCTRL_SIZE_WORD:
            return "word";
        default:
            break;
    }

    return "unknown";
}

/*******************************************************************************
 * Name        : ApplyDbgctrlDwtCommand
 * Descript    : DWT 比较命令应用函数
 * Input       : msg: 解析后的 DWT 命令
 * Output      : 1: DWT 配置成功; 0: DWT 配置失败
 * Note        : 当前按“一次只启用一组 DWT 比较”的方式管理, 新命令会先清旧配置。
 *******************************************************************************/
static INT8U ApplyDbgctrlDwtCommand(const DBGCTRL_CMD_MSG *msg)
{
    INT8U ok = 0u;

    if (msg == (const DBGCTRL_CMD_MSG *)0)
    {
        return 0u;
    }

    DWTCTRL_DisableAllComparators();

    if (msg->mode == DBGCTRL_MODE_DWT_OFF)
    {
        if (g_dbgctrl_session.state == DBGCTRL_RUN_IDLE)
        {
            DWTCTRL_DisableDebugMonitor();
        }
        return 1u;
    }

    DWTCTRL_EnableDebugMonitor();

    switch (msg->mode)
    {
        case DBGCTRL_MODE_DWT_INSN_ADDR:
            ok = DWTCTRL_SetInstructionAddressComparator(msg->dwt_comp,
                                                         msg->dwt_addr,
                                                         msg->dwt_mask_bits);
            break;

        case DBGCTRL_MODE_DWT_DATA_ADDR:
            ok = DWTCTRL_SetDataAddressComparator(msg->dwt_comp,
                                                  msg->dwt_addr,
                                                  msg->dwt_mask_bits,
                                                  msg->dwt_access_mode);
            break;

        case DBGCTRL_MODE_DWT_DATA_VALUE:
            ok = DWTCTRL_SetDataValueComparator(msg->dwt_value_comp,
                                                msg->dwt_value,
                                                msg->dwt_data_size,
                                                msg->dwt_access_mode);
            break;

        case DBGCTRL_MODE_DWT_ADDR_VALUE:
            ok = DWTCTRL_SetDataAddressValueComparator(msg->dwt_comp,
                                                       msg->dwt_value_comp,
                                                       msg->dwt_addr,
                                                       msg->dwt_mask_bits,
                                                       msg->dwt_value,
                                                       msg->dwt_data_size,
                                                       msg->dwt_access_mode);
            break;

        default:
            break;
    }

    if (ok == 0u)
    {
        DWTCTRL_DisableAllComparators();
        if (g_dbgctrl_session.state == DBGCTRL_RUN_IDLE)
        {
            DWTCTRL_DisableDebugMonitor();
        }
    }

    return ok;
}

/*******************************************************************************
 * Name        : PostDbgctrlDwtCmdText
 * Descript    : DWT 命令结果输出函数
 * Input       : msg: DWT 命令
 *               ok: 配置结果
 * Output      : no
 * Note        : 将当前 DWT 配置结果输出到串口, 方便确认比较器是否已经启用。
 *******************************************************************************/
static void PostDbgctrlDwtCmdText(const DBGCTRL_CMD_MSG *msg, INT8U ok)
{
    char txbuf[USART_REC_LEN];

    if (msg == (const DBGCTRL_CMD_MSG *)0)
    {
        return;
    }

    switch (msg->mode)
    {
        case DBGCTRL_MODE_DWT_OFF:
            PostTxText("DWT -> OFF\r\n");
            break;

        case DBGCTRL_MODE_DWT_INSN_ADDR:
            snprintf(txbuf,
                     sizeof(txbuf),
                     "DWT -> PC comp=%u addr=0x%08lX mask=%u, %s\r\n",
                     (unsigned int)msg->dwt_comp,
                     (unsigned long)msg->dwt_addr,
                     (unsigned int)msg->dwt_mask_bits,
                     (ok != 0u) ? "ARMED" : "FAILED");
            PostTxText(txbuf);
            break;

        case DBGCTRL_MODE_DWT_DATA_ADDR:
            snprintf(txbuf,
                     sizeof(txbuf),
                     "DWT -> DATA_ADDR comp=%u addr=0x%08lX mask=%u access=%s, %s\r\n",
                     (unsigned int)msg->dwt_comp,
                     (unsigned long)msg->dwt_addr,
                     (unsigned int)msg->dwt_mask_bits,
                     GetDwtAccessText(msg->dwt_access_mode),
                     (ok != 0u) ? "ARMED" : "FAILED");
            PostTxText(txbuf);
            break;

        case DBGCTRL_MODE_DWT_DATA_VALUE:
            snprintf(txbuf,
                     sizeof(txbuf),
                     "DWT -> DATA_VALUE comp=%u value=0x%08lX size=%s access=%s, %s\r\n",
                     (unsigned int)msg->dwt_value_comp,
                     (unsigned long)msg->dwt_value,
                     GetDwtSizeText(msg->dwt_data_size),
                     GetDwtAccessText(msg->dwt_access_mode),
                     (ok != 0u) ? "ARMED" : "FAILED");
            PostTxText(txbuf);
            break;

        case DBGCTRL_MODE_DWT_ADDR_VALUE:
            snprintf(txbuf,
                     sizeof(txbuf),
                     "DWT -> ADDR_VALUE addr_comp=%u value_comp=%u addr=0x%08lX mask=%u value=0x%08lX size=%s access=%s, %s\r\n",
                     (unsigned int)msg->dwt_comp,
                     (unsigned int)msg->dwt_value_comp,
                     (unsigned long)msg->dwt_addr,
                     (unsigned int)msg->dwt_mask_bits,
                     (unsigned long)msg->dwt_value,
                     GetDwtSizeText(msg->dwt_data_size),
                     GetDwtAccessText(msg->dwt_access_mode),
                     (ok != 0u) ? "ARMED" : "FAILED");
            PostTxText(txbuf);
            break;

        default:
            break;
    }
}

/*******************************************************************************
 * Name        : GetDbgctrlDwtMatchedMask
 * Descript    : DWT 比较器命中状态读取函数
 * Input       : no
 * Output      : bit0~bit3 对应 comparator 0~3 的 MATCHED 状态
 * Note        : DebugMonitor 中用于输出是哪一路 DWT 比较器触发。
 *******************************************************************************/
static uint8_t GetDbgctrlDwtMatchedMask(void)
{
    uint8_t comp;
    uint8_t count;
    uint8_t matched_mask = 0u;

    count = DWTCTRL_GetComparatorCount();
    for (comp = 0u; comp < count; comp++)
    {
        if (DWTCTRL_IsComparatorMatched(comp) != 0u)
        {
            matched_mask |= (uint8_t)(1u << comp);
        }
    }

    return matched_mask;
}

/*******************************************************************************
 * Name        : AppDbgctrl_TaskLoop
 * Descript    : 调试控制任务主体函数
 * Input       : no
 * Output      : no
 * Note        : 等待调试命令/事件, 并统一维护调试模式和运行状态。
 *******************************************************************************/
void AppDbgctrl_TaskLoop(void)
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
                INT8U bp_armed;    /* 断点配置结果: 1 表示已打上; 0 表示未打上 */
                INT8U dwt_ok;      /* DWT 命令执行结果: 1 表示成功; 0 表示失败 */

                if (msg == (DBGCTRL_CMD_MSG *)0)
                {
                    continue;
                }

                switch (msg->mode)
                {
                    case DBGCTRL_MODE_NORMAL:
                        g_dbgctrl_mode = msg->mode;
                        g_dbgctrl_dwt_mode = DBGCTRL_MODE_DWT_OFF;
                        g_dbgctrl_dwt_stopped = 0u;
                        bp_armed = ApplyDbgctrlMode(g_dbgctrl_mode, msg->fpb_comp, msg->break_addr);
                        (void)bp_armed;
                        DWTCTRL_DisableAllComparators();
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
                        g_dbgctrl_mode = msg->mode;
                        g_dbgctrl_dwt_stopped = 0u;
                        bp_armed = ApplyDbgctrlMode(g_dbgctrl_mode, msg->fpb_comp, msg->break_addr);
                        (void)OSTaskResume(APP_TASK_MAIN_PRIO);
                        ExitDbgctrlStepGuard();
                        ResetDbgctrlStepTrace();
                        g_dbgctrl_session.state = (bp_armed != 0u) ? DBGCTRL_RUN_ARMED : DBGCTRL_RUN_IDLE;
                        g_dbgctrl_session.break_addr = msg->break_addr;
                        g_dbgctrl_session.step_total = 0u;
                        g_dbgctrl_session.step_left = 0u;
                        snprintf(txbuf,
                                 sizeof(txbuf),
                                 "Mode -> STOP comp=%u @0x%08lX, bp=%s\r\n",
                                 (unsigned int)msg->fpb_comp,
                                 (unsigned long)msg->break_addr,
                                 (bp_armed != 0u) ? "ARMED" : "FAILED");
                        PostTxText(txbuf);
                        break;

                    case DBGCTRL_MODE_SINGLE_STEP:
                        g_dbgctrl_mode = msg->mode;
                        g_dbgctrl_dwt_stopped = 0u;
                        bp_armed = ApplyDbgctrlMode(g_dbgctrl_mode, msg->fpb_comp, msg->break_addr);
                        (void)OSTaskResume(APP_TASK_MAIN_PRIO);
                        ExitDbgctrlStepGuard();
                        ResetDbgctrlStepTrace();
                        g_dbgctrl_session.state = (bp_armed != 0u) ? DBGCTRL_RUN_ARMED : DBGCTRL_RUN_IDLE;
                        g_dbgctrl_session.break_addr = msg->break_addr;
                        g_dbgctrl_session.step_total = msg->step_count;
                        g_dbgctrl_session.step_left = msg->step_count;
                        snprintf(txbuf,
                                 sizeof(txbuf),
                                 "Mode -> SINGLE_STEP comp=%u @0x%08lX, count=%u, bp=%s\r\n",
                                 (unsigned int)msg->fpb_comp,
                                 (unsigned long)msg->break_addr,
                                 (unsigned int)msg->step_count,
                                 (bp_armed != 0u) ? "ARMED" : "FAILED");
                        PostTxText(txbuf);
                        break;

                    case DBGCTRL_MODE_DWT_OFF:
                    case DBGCTRL_MODE_DWT_INSN_ADDR:
                    case DBGCTRL_MODE_DWT_DATA_ADDR:
                    case DBGCTRL_MODE_DWT_DATA_VALUE:
                    case DBGCTRL_MODE_DWT_ADDR_VALUE:
                        g_dbgctrl_dwt_stopped = 0u;
                        (void)OSTaskResume(APP_TASK_MAIN_PRIO);
                        dwt_ok = ApplyDbgctrlDwtCommand(msg);
                        g_dbgctrl_dwt_mode =
                            ((msg->mode != DBGCTRL_MODE_DWT_OFF) && (dwt_ok != 0u))
                                ? msg->mode
                                : DBGCTRL_MODE_DWT_OFF;
                        PostDbgctrlDwtCmdText(msg, dwt_ok);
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
                    (((g_dbgctrl_session.state == DBGCTRL_RUN_STOPPED) &&
                      ((evt_msg->type == DBGCTRL_EVT_BREAKPOINT) ||
                       (evt_msg->type == DBGCTRL_EVT_SINGLE_STEP))) ||
                     ((evt_msg->type == DBGCTRL_EVT_DWT) &&
                      (g_dbgctrl_dwt_stopped != 0u))))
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
 * Name        : AppDbgctrl_OnDebugMon
 * Descript    : DebugMonitor 上层状态机处理函数
 * Input       : frame: 异常入栈时保存的寄存器现场
 *               dfsr: Debug Fault Status Register 快照
 * Output      : no
 * Note        : DebugMon_HandlerC 保留在 app_task.c, 具体会话状态推进由本函数完成。
 *******************************************************************************/
void AppDbgctrl_OnDebugMon(DBGCTRL_STACK_FRAME *frame, uint32_t dfsr)
{
    DBGCTRL_EVENT_MSG *evt_msg;
    INT8U post_evt = 1u;
    DBGCTRL_EVENT_TYPE evt_type;
    uint16_t step_left;
    uint8_t dwt_matched = 0u;

    if (g_dbgctrl_evt_q == (OS_EVENT *)0)
    {
        SCB->DFSR = dfsr;
        return;
    }

    /*
     * MON_STEP 与 DWT 可能在同一条指令上同时触发, 此时 DFSR 会同时包含
     * HALTED 和 DWTTRAP。HALTED 不能用于排除 DWT, 这里只让 BKPT 优先处理。
     */
    if (((dfsr & SCB_DFSR_DWTTRAP_Msk) != 0u) &&
        ((dfsr & SCB_DFSR_BKPT_Msk) == 0u))
    {
        /* 先保存命中位, 关闭比较器后硬件 MATCHED 状态可能被清除。 */
        dwt_matched = GetDbgctrlDwtMatchedMask();
        DWTCTRL_DisableAllComparators();
        g_dbgctrl_dwt_stopped = 1u;

        /* DWT 命中会中止当前单步过程, 避免返回后继续产生 MON_STEP 事件。 */
        if (g_dbgctrl_session.state == DBGCTRL_RUN_SINGLE_STEP)
        {
            CoreDebug->DEMCR &= ~CoreDebug_DEMCR_MON_STEP_Msk;
            ExitDbgctrlStepGuard();
            g_dbgctrl_session.state = DBGCTRL_RUN_STOPPED;
        }

        evt_type = DBGCTRL_EVT_DWT;
        step_left = 0u;
    }
    else if ((g_dbgctrl_mode == DBGCTRL_MODE_NORMAL) ||
             (g_dbgctrl_session.state == DBGCTRL_RUN_IDLE))
    {
        SCB->DFSR = dfsr;
        return;
    }
    else if (g_dbgctrl_session.state == DBGCTRL_RUN_ARMED)
    {
        DbgBreakpointOnHit(frame, dfsr);

        if (g_dbgctrl_mode == DBGCTRL_MODE_SINGLE_STEP)
        {
            /* 起始断点命中计为第 1 次调试触发, 后续只需执行剩余的 MON_STEP 次数。 */
            if (g_dbgctrl_session.step_left > 0u)
            {
                g_dbgctrl_session.step_left--;
            }

            evt_type = DBGCTRL_EVT_BREAKPOINT;
            step_left = g_dbgctrl_session.step_left;
            ResetDbgctrlStepTrace();

            if (g_dbgctrl_session.step_left == 0u)
            {
                CoreDebug->DEMCR &= ~CoreDebug_DEMCR_MON_STEP_Msk;
                ExitDbgctrlStepGuard();
                g_dbgctrl_session.state = DBGCTRL_RUN_STOPPED;
            }
            else
            {
                EnterDbgctrlStepGuard();
                CoreDebug->DEMCR |= CoreDebug_DEMCR_MON_STEP_Msk;
                g_dbgctrl_session.state = DBGCTRL_RUN_SINGLE_STEP;
            }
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

    evt_msg->mode = (evt_type == DBGCTRL_EVT_DWT) ? g_dbgctrl_dwt_mode : g_dbgctrl_mode;
    evt_msg->pc = frame->pc;
    evt_msg->lr = frame->lr;
    evt_msg->xpsr = frame->xpsr;
    evt_msg->dfsr = dfsr;
    evt_msg->type = evt_type;
    evt_msg->step_left = step_left;
    evt_msg->dwt_matched = dwt_matched;

    if ((g_dbgctrl_mode == DBGCTRL_MODE_SINGLE_STEP) &&
        (evt_type == DBGCTRL_EVT_SINGLE_STEP))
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
