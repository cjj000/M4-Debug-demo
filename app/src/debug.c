#include "sys.h"
#include "data.h"
#include "sysfunc.h"
#include <string.h>
#include <stdio.h>

/*******************************************************************************
 * Name        : PostDbgctrlEventText
 * Descript    : 调试事件文本格式化函数
 * Input       : evt_msg: 调试事件消息指针
 * Output      : no
 * Note        : 将 DebugMon 事件转换成串口文本后投递给 APP_TASK_TX 任务
 *******************************************************************************/
void PostDbgctrlEventText(const DBGCTRL_EVENT_MSG *evt_msg)
{
    char txbuf[USART_REC_LEN];

    if (evt_msg == (const DBGCTRL_EVENT_MSG *)0)
    {
        return;
    }

    snprintf(txbuf,
             sizeof(txbuf),
             "DBG EVT type=%u pc=0x%08lX lr=0x%08lX xpsr=0x%08lX dfsr=0x%08lX left=%u\r\n",
             (unsigned int)evt_msg->type,
             (unsigned long)evt_msg->pc,
             (unsigned long)evt_msg->lr,
             (unsigned long)evt_msg->xpsr,
             (unsigned long)evt_msg->dfsr,
             (unsigned int)evt_msg->step_left);
    PostTxText(txbuf);
}

/*******************************************************************************
 * Name        : PostTxText
 * Descript    : 串口文本发送投递函数
 * Input       : text: 待发送的文本指针
 * Output      : 0: 投递成功; 1: 投递失败
 * Note        : 将文本封装成发送消息并投递给 APP_TASK_TX 任务
 *******************************************************************************/
INT8U PostTxText(const char *text)
{
    DBGCTRL_MSG *msg;
    size_t len;

    if (text == (const char *)0)
    {
        return 1u;
    }

    len = strlen(text);

    if (len > USART_REC_LEN)
    {
        len = USART_REC_LEN;
    }

    msg = AllocTxMsg();
    if (msg == (DBGCTRL_MSG *)0)
    {
        return 1u;
    }

    /* 将简短文本包装成发送消息, 统一交给 TX 任务串口输出。 */
    msg->len = (INT16U)len;
    memcpy(msg->data, text, len);

    if (OSQPost(g_tx_msg_q, msg) != OS_ERR_NONE)
    {
        FreeTxMsg(msg);
        return 1u;
    }

    return 0u;
}

/*******************************************************************************
 * Name        : IsAsciiTextEqual
 * Descript    : ASCII 文本比较函数
 * Input       : data: 待比较文本指针
 *               len: 文本长度
 *               text: 目标字符串
 * Output      : 1: 相等; 0: 不相等
 * Note        : 忽略大小写比较接收到的数据与目标字符串是否一致
 *******************************************************************************/
static INT8U IsAsciiTextEqual(const INT8U *data, INT16U len, const char *text)
{
    INT16U i;

    if (len != (INT16U)strlen(text))
    {
        return 0u;
    }

    for (i = 0u; i < len; i++)
    {
        char lhs = (char)data[i];
        char rhs = text[i];

        if ((lhs >= 'A') && (lhs <= 'Z'))
        {
            lhs = (char)(lhs - 'A' + 'a');
        }

        if ((rhs >= 'A') && (rhs <= 'Z'))
        {
            rhs = (char)(rhs - 'A' + 'a');
        }

        if (lhs != rhs)
        {
            return 0u;
        }
    }

    return 1u;
}

/*******************************************************************************
 * Name        : ParseDbgctrlCmd
 * Descript    : 调试模式解析函数
 * Input       : data: 串口接收数据指针
 *               len: 接收数据长度
 *               cmd: 解析结果输出指针
 * Output      : 1: 解析成功; 0: 解析失败
 * Note        : 将串口接收的一帧数据解析为 DBGCTRL 模式命令
 *******************************************************************************/
INT8U ParseDbgctrlCmd(const INT8U *data, INT16U len, DBGCTRL_CMD_MSG *cmd)
{
    char frame[USART_REC_LEN + 1];
    unsigned long addr;
    unsigned long steps;

    if ((cmd == (DBGCTRL_CMD_MSG *)0) || (len > USART_REC_LEN))
    {
        return 0u;
    }

    memcpy(frame, data, len);
    frame[len] = '\0';

    if ((strcmp(frame, "0") == 0) || IsAsciiTextEqual((const INT8U *)frame, len, "normal"))
    {
        cmd->mode = DBGCTRL_MODE_NORMAL;
        cmd->break_addr = 0u;
        cmd->step_count = 0u;
        return 1u;
    }

    if ((sscanf(frame, "1 %lx", &addr) == 1) || (sscanf(frame, "stop %lx", &addr) == 1))
    {
        cmd->mode = DBGCTRL_MODE_STOP;
        cmd->break_addr = (uint32_t)addr;
        cmd->step_count = 0u;
        return 1u;
    }

    if ((sscanf(frame, "2 %lx %lu", &addr, &steps) == 2) ||
        (sscanf(frame, "step %lx %lu", &addr, &steps) == 2))
    {
        if (steps == 0u)
        {
            return 0u;
        }

        cmd->mode = DBGCTRL_MODE_SINGLE_STEP;
        cmd->break_addr = (uint32_t)addr;
        cmd->step_count = (uint16_t)steps;
        return 1u;
    }

    return 0u;
}

/*******************************************************************************
 * Name        : DisableDbgBreakpoint
 * Descript    : 硬件断点关闭函数
 * Input       : no
 * Output      : no
 * Note        : 清空 FPB 比较器 0 配置, 立即关闭当前代码断点
 *******************************************************************************/
void DisableDbgBreakpoint(void)
{
    FP_COMP0 = 0u;
    __DSB();
    __ISB();
}

/*******************************************************************************
 * Name        : FPB_Config
 * Descript    : FPB 比较器配置函数
 * Input       : COMP: 比较器寄存器地址
 *               replace: 替换类型
 *               compaddr: 断点地址
 *               enable: 使能位
 * Output      : no
 * Note        : 按给定替换类型和地址配置 Flash Patch and Breakpoint 比较器
 *******************************************************************************/
void FPB_Config(volatile uint32_t * COMP,uint8_t replace, uint32_t compaddr, uint8_t enable)
{
    *COMP = ((uint32_t)(replace & 0x03u) << 30) |   /* REPLACE 字段 */
            (compaddr & 0x1FFFFFFCu) |              /* 比较地址, 低 2 位清零 */
            (uint32_t)(enable & 0x01u);             /* 使能位 */
}

/*******************************************************************************
 * Name        : EnableDbgBreakpoint
 * Descript    : 硬件断点打开函数
 * Input       : addr: 断点地址
 * Output      : no
 * Note        : 配置 FPB 比较器 0, 在指定代码地址处使能硬件断点
 *******************************************************************************/
void EnableDbgBreakpoint(uint32_t addr)
{
    uint32_t aligned_addr = addr & ~1UL;
    uint8_t replace = (aligned_addr & 0x2U) ? 2u : 1u;

    /* 先开启 FPB 模块, 再配置 0 号比较器用于代码断点。 */
    FP_CTRL = FP_CTRL_KEY_Msk | FP_CTRL_ENABLE_Msk;
    FPB_Config(&FP_COMP0, replace, aligned_addr, 1u);
    __DSB();
    __ISB();
}

/*******************************************************************************
 * Name        : ApplyDbgctrlMode
 * Descript    : 调试模式应用函数
 * Input       : mode: 目标调试模式
 * Output      : no
 * Note        : 配置 DebugMonitor 路径相关寄存器, 为停止或单步调试模式做准备
 *******************************************************************************/
void ApplyDbgctrlMode(DBGCTRL_MODE mode, uint32_t break_addr)
{
    DEMCR &= ~(DEMCR_MON_PEND_Msk | DEMCR_MON_STEP_Msk);
    DisableDbgBreakpoint();

    if (mode == DBGCTRL_MODE_NORMAL)
    {
        DEMCR &= ~DEMCR_MON_EN_Msk;
        FP_CTRL = FP_CTRL_KEY_Msk;
        __DSB();
        __ISB();
    }
    else
    {
        DEMCR |= DEMCR_MON_EN_Msk;
        EnableDbgBreakpoint(break_addr);

        if (mode == DBGCTRL_MODE_SINGLE_STEP)
        {
            /* 单步模式在断点命中前先不打开 MON_STEP, 命中后再开启。 */
        }
    }
}
