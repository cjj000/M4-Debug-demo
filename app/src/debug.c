#include "sys.h"
#include "data.h"
#include "sysfunc.h"
#include <string.h>
#include <stdio.h>

#ifndef SCB_DFSR_BKPT_Msk
#define SCB_DFSR_BKPT_Msk              (1UL << 1)
#endif

/* BKPT 是 16 位 Thumb 指令, 0xBEAB 表示 BKPT #0xAB。 */
#define DBGCTRL_BKPT_INSN              0xBEABu

#define DBGCTRL_FLASH_START            0x08000000UL    /* 工程 ICF 中定义的片内 Flash 起始地址 */
#define DBGCTRL_FLASH_END              0x0807FFFFUL    /* 工程 ICF 中定义的片内 Flash 结束地址 */
#define DBGCTRL_CCMRAM_START           0x10000000UL    /* 工程 ICF 中定义的 CCMRAM 起始地址 */
#define DBGCTRL_CCMRAM_END             0x1000FFFFUL    /* 工程 ICF 中定义的 CCMRAM 结束地址 */

/* 软件断点会直接改写目标代码, 因此只允许对主 SRAM 中的可执行 RAM 代码打断点。 */
#define DBGCTRL_SRAM_START             0x20000000UL
#define DBGCTRL_SRAM_END               0x2001FFFFUL

/* FPB 硬件断点只在本文件内部配置, 不对其他模块暴露寄存器细节。 */
#define DBGCTRL_FPB_BASE               (0xE0002000UL)
#define DBGCTRL_FP_CTRL                (*(volatile uint32_t *)(DBGCTRL_FPB_BASE + 0x00))
#define DBGCTRL_FP_COMP_BASE           (DBGCTRL_FPB_BASE + 0x08UL)
#define DBGCTRL_FP_COMP_STRIDE         0x04UL
#define DBGCTRL_FP_CTRL_ENABLE_Msk     (1UL << 0)
#define DBGCTRL_FP_CTRL_KEY_Msk        (1UL << 1)
#define DBGCTRL_FP_CTRL_NUM_CODE1_Pos  4u
#define DBGCTRL_FP_CTRL_NUM_CODE1_Msk  (0xFUL << DBGCTRL_FP_CTRL_NUM_CODE1_Pos)
#define DBGCTRL_FP_CTRL_NUM_CODE2_Pos  12u
#define DBGCTRL_FP_CTRL_NUM_CODE2_Msk  (0x7UL << DBGCTRL_FP_CTRL_NUM_CODE2_Pos)
#define DBGCTRL_FPB_COMP_INVALID       0xFFu

typedef enum
{
    DBGCTRL_BP_NONE = 0u,     /* 当前没有有效断点 */
    DBGCTRL_BP_FPB,           /* 当前断点使用 FPB 硬件比较器 */
    DBGCTRL_BP_BKPT           /* 当前断点使用 RAM 中的 BKPT 指令补丁 */
} DBGCTRL_BP_TYPE;

static volatile DBGCTRL_BP_TYPE g_dbgctrl_bp_type = DBGCTRL_BP_NONE; /* 记录当前断点实现方式 */
static volatile uint8_t g_dbgctrl_fpb_comp = DBGCTRL_FPB_COMP_INVALID; /* 当前 FPB 断点使用的代码比较器编号 */
static volatile uint32_t g_dbgctrl_bkpt_bp_addr = 0u;                /* 被 BKPT 覆盖的 RAM 指令地址 */
static volatile uint16_t g_dbgctrl_bkpt_bp_origin = 0u;              /* BKPT 覆盖前的原始 16 位半字 */
static volatile uint8_t g_dbgctrl_bkpt_bp_active = 0u;               /* BKPT 断点是否已经写入目标地址 */

/*******************************************************************************
 * Name        : GetDbgctrlFpbCodeComparatorCount
 * Descript    : FPB 代码比较器数量读取函数
 * Input       : no
 * Output      : 当前内核实现的 FPB 代码比较器数量
 * Note        : NUM_CODE1 保存低 4 位, NUM_CODE2 保存扩展的高 3 位。
 *******************************************************************************/
static uint8_t GetDbgctrlFpbCodeComparatorCount(void)
{
    uint32_t ctrl = DBGCTRL_FP_CTRL;
    uint8_t count_low;
    uint8_t count_high;

    count_low = (uint8_t)((ctrl & DBGCTRL_FP_CTRL_NUM_CODE1_Msk) >>
                          DBGCTRL_FP_CTRL_NUM_CODE1_Pos);
    count_high = (uint8_t)((ctrl & DBGCTRL_FP_CTRL_NUM_CODE2_Msk) >>
                           DBGCTRL_FP_CTRL_NUM_CODE2_Pos);

    return (uint8_t)(count_low | (uint8_t)(count_high << 4u));
}

/*******************************************************************************
 * Name        : GetDbgctrlFpbComparatorReg
 * Descript    : FPB 代码比较器寄存器地址获取函数
 * Input       : comp: FPB 代码比较器编号
 * Output      : 比较器寄存器地址; 0 表示编号无效
 * Note        : 根据 FP_CTRL.NUM_CODE 校验编号, 防止访问未实现的比较器。
 *******************************************************************************/
static volatile uint32_t *GetDbgctrlFpbComparatorReg(uint8_t comp)
{
    if (comp >= GetDbgctrlFpbCodeComparatorCount())
    {
        return (volatile uint32_t *)0;
    }

    return (volatile uint32_t *)(DBGCTRL_FP_COMP_BASE +
                                 ((uint32_t)comp * DBGCTRL_FP_COMP_STRIDE));
}

/*******************************************************************************
 * Name        : IsDbgctrlRamAddr
 * Descript    : 调试断点 RAM 地址判断函数
 * Input       : addr: 待判断的代码地址
 * Output      : 1: 地址位于主 SRAM 代码区域; 0: 地址不在主 SRAM 代码区域
 * Note        : STM32F4 的 CCMRAM 通常作为数据 RAM 使用, 不作为 BKPT 代码断点区域。
 *******************************************************************************/
static INT8U IsDbgctrlRamAddr(uint32_t addr)
{
    /* Thumb 函数地址可能带 bit0=1, 实际指令地址需要清掉 bit0。 */
    uint32_t aligned_addr = addr & ~1UL;

    if ((aligned_addr >= DBGCTRL_SRAM_START) &&
        (aligned_addr <= (DBGCTRL_SRAM_END - 1u)))
    {
        return 1u;
    }

    return 0u;
}

/*******************************************************************************
 * Name        : IsThumb32FirstHalfword
 * Descript    : Thumb-2 32 位指令前半字判断函数
 * Input       : hw: 待判断的 16 位半字
 * Output      : 1: 该半字是 32 位 Thumb 指令前半字; 0: 不是 32 位 Thumb 指令前半字
 * Note        : Thumb-2 32 位指令前半字的 bit[15:11] 为 11101、11110 或 11111。
 *******************************************************************************/
static INT8U IsThumb32FirstHalfword(uint16_t hw)
{
    return (((hw & 0xF800u) == 0xE800u) ||
            ((hw & 0xF800u) == 0xF000u) ||
            ((hw & 0xF800u) == 0xF800u)) ? 1u : 0u;
}

/*******************************************************************************
 * Name        : IsDbgctrlThumbInsnStartAddr
 * Descript    : Thumb 指令起始地址简单判断函数
 * Input       : addr: 待判断的代码地址
 * Output      : 1: 地址可作为 BKPT 覆盖位置; 0: 地址不适合作为 BKPT 覆盖位置
 * Note        : 当前半字是 32 位 Thumb 前半字时允许写入; 当前不是前半字但前一个半字
 *               是 32 位 Thumb 前半字时, 说明当前地址是 32 位指令后半字, 禁止写入。
 *******************************************************************************/
static INT8U IsDbgctrlThumbInsnStartAddr(uint32_t addr)
{
    uint32_t aligned_addr = addr & ~1UL;
    uint16_t cur_hw;
    uint16_t prev_hw;

    if ((aligned_addr & 1u) != 0u)
    {
        return 0u;
    }

    cur_hw = *(volatile uint16_t *)aligned_addr;
    if (IsThumb32FirstHalfword(cur_hw) != 0u)
    {
        return 1u;
    }

    if (aligned_addr > DBGCTRL_SRAM_START)
    {
        prev_hw = *(volatile uint16_t *)(aligned_addr - 2u);
        if (IsThumb32FirstHalfword(prev_hw) != 0u)
        {
            return 0u;
        }
    }

    return 1u;
}

/*******************************************************************************
 * Name        : IsDbgctrlReadableCodeAddr
 * Descript    : 调试输出用代码地址可读性判断函数
 * Input       : addr: 待读取起始地址
 *               bytes: 需要读取的字节数
 * Output      : 1: 地址范围可读; 0: 地址范围不在已知代码/存储区内
 * Note        : 只允许读取 Flash、主 SRAM 和 CCMRAM, 避免 PC 异常时误读外设地址。
 *******************************************************************************/
static INT8U IsDbgctrlReadableCodeAddr(uint32_t addr, uint32_t bytes)
{
    uint32_t end_addr;

    if (bytes == 0u)
    {
        return 0u;
    }

    end_addr = addr + bytes - 1u;
    if (end_addr < addr)
    {
        return 0u;
    }

    if (((addr >= DBGCTRL_FLASH_START) && (end_addr <= DBGCTRL_FLASH_END)) ||
        ((addr >= DBGCTRL_CCMRAM_START) && (end_addr <= DBGCTRL_CCMRAM_END)) ||
        ((addr >= DBGCTRL_SRAM_START) && (end_addr <= DBGCTRL_SRAM_END)))
    {
        return 1u;
    }

    return 0u;
}

/*******************************************************************************
 * Name        : ReadDbgctrlPcInsn
 * Descript    : PC 指向位置的 Thumb 指令读取函数
 * Input       : pc: DebugMon 记录到的 PC 地址
 *               first_hw: 第一个 16 位半字输出
 *               second_hw: 第二个 16 位半字输出
 * Output      : 0: 无法读取; 1: 16 位 Thumb 指令; 2: 32 位 Thumb 指令
 * Note        : Thumb 函数地址可能带 bit0 状态位, 读取前需要清 bit0。
 *******************************************************************************/
static INT8U ReadDbgctrlPcInsn(uint32_t pc, uint16_t *first_hw, uint16_t *second_hw)
{
    uint32_t addr = pc & ~1UL;
    uint16_t hw0;

    if ((first_hw == (uint16_t *)0) || (second_hw == (uint16_t *)0))
    {
        return 0u;
    }

    if (IsDbgctrlReadableCodeAddr(addr, 2u) == 0u)
    {
        return 0u;
    }

    hw0 = *(volatile uint16_t *)addr;
    *first_hw = hw0;
    *second_hw = 0u;

    if (IsThumb32FirstHalfword(hw0) == 0u)
    {
        return 1u;
    }

    if (IsDbgctrlReadableCodeAddr(addr + 2u, 2u) == 0u)
    {
        return 0u;
    }

    *second_hw = *(volatile uint16_t *)(addr + 2u);
    return 2u;
}

/*******************************************************************************
 * Name        : DisableDbgBkptBreakpoint
 * Descript    : BKPT 软件断点关闭函数
 * Input       : no
 * Output      : no
 * Note        : 将被 BKPT 覆盖的原始 16 位半字写回 RAM, 并清除软件断点状态。
 *******************************************************************************/
static void DisableDbgBkptBreakpoint(void)
{
    if (g_dbgctrl_bkpt_bp_active != 0u)
    {
        volatile uint16_t *patch_addr = (volatile uint16_t *)g_dbgctrl_bkpt_bp_addr;

        /* 恢复原来的 16 位半字指令, 避免恢复运行后再次进入 BKPT。 */
        *patch_addr = g_dbgctrl_bkpt_bp_origin;
        __DSB();
        __ISB();
    }

    g_dbgctrl_bkpt_bp_active = 0u;
    g_dbgctrl_bkpt_bp_addr = 0u;
    g_dbgctrl_bkpt_bp_origin = 0u;
}

/*******************************************************************************
 * Name        : EnableDbgBkptBreakpoint
 * Descript    : BKPT 软件断点打开函数
 * Input       : addr: RAM 中的目标断点地址
 * Output      : 1: 断点已配置; 0: 断点配置失败
 * Note        : 保存目标地址原始半字后写入 BKPT 指令; 若地址指向 32 位 Thumb 指令后半字,
 *               则拒绝写入 BKPT, 避免破坏原始指令。
 *******************************************************************************/
static INT8U EnableDbgBkptBreakpoint(uint32_t addr)
{
    uint32_t aligned_addr = addr & ~1UL;
    volatile uint16_t *patch_addr = (volatile uint16_t *)aligned_addr;

    if (IsDbgctrlThumbInsnStartAddr(aligned_addr) == 0u)
    {
        return 0u;
    }

    /* 先保存原来的 16 位半字, 断点命中或取消时需要写回。 */
    g_dbgctrl_bkpt_bp_origin = *patch_addr;
    g_dbgctrl_bkpt_bp_addr = aligned_addr;
    g_dbgctrl_bkpt_bp_active = 1u;
    g_dbgctrl_bp_type = DBGCTRL_BP_BKPT;

    /* 用 BKPT 覆盖目标指令起始半字; 上方已过滤 32 位 Thumb 指令后半字。 */
    *patch_addr = (uint16_t)DBGCTRL_BKPT_INSN;
    __DSB();
    __ISB();

    return 1u;
}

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
    uint16_t insn_hw0;
    uint16_t insn_hw1;
    INT8U insn_hw_count;

    if (evt_msg == (const DBGCTRL_EVENT_MSG *)0)
    {
        return;
    }

    insn_hw_count = ReadDbgctrlPcInsn(evt_msg->pc, &insn_hw0, &insn_hw1);
    if (evt_msg->type == DBGCTRL_EVT_DWT)
    {
        if (insn_hw_count == 2u)
        {
            snprintf(txbuf,
                     sizeof(txbuf),
                     "DWT EVT pc=0x%08lX insn=0x%04X_%04X matched=0x%02X lr=0x%08lX xpsr=0x%08lX dfsr=0x%08lX\r\n",
                     (unsigned long)evt_msg->pc,
                     (unsigned int)insn_hw0,
                     (unsigned int)insn_hw1,
                     (unsigned int)evt_msg->dwt_matched,
                     (unsigned long)evt_msg->lr,
                     (unsigned long)evt_msg->xpsr,
                     (unsigned long)evt_msg->dfsr);
        }
        else if (insn_hw_count == 1u)
        {
            snprintf(txbuf,
                     sizeof(txbuf),
                     "DWT EVT pc=0x%08lX insn=0x%04X matched=0x%02X lr=0x%08lX xpsr=0x%08lX dfsr=0x%08lX\r\n",
                     (unsigned long)evt_msg->pc,
                     (unsigned int)insn_hw0,
                     (unsigned int)evt_msg->dwt_matched,
                     (unsigned long)evt_msg->lr,
                     (unsigned long)evt_msg->xpsr,
                     (unsigned long)evt_msg->dfsr);
        }
        else
        {
            snprintf(txbuf,
                     sizeof(txbuf),
                     "DWT EVT pc=0x%08lX insn=NA matched=0x%02X lr=0x%08lX xpsr=0x%08lX dfsr=0x%08lX\r\n",
                     (unsigned long)evt_msg->pc,
                     (unsigned int)evt_msg->dwt_matched,
                     (unsigned long)evt_msg->lr,
                     (unsigned long)evt_msg->xpsr,
                     (unsigned long)evt_msg->dfsr);
        }

        PostTxText(txbuf);
        return;
    }

    if (insn_hw_count == 2u)
    {
        snprintf(txbuf,
                 sizeof(txbuf),
                 "DBG EVT type=%u pc=0x%08lX insn=0x%04X_%04X lr=0x%08lX xpsr=0x%08lX dfsr=0x%08lX left=%u\r\n",
                 (unsigned int)evt_msg->type,
                 (unsigned long)evt_msg->pc,
                 (unsigned int)insn_hw0,
                 (unsigned int)insn_hw1,
                 (unsigned long)evt_msg->lr,
                 (unsigned long)evt_msg->xpsr,
                 (unsigned long)evt_msg->dfsr,
                 (unsigned int)evt_msg->step_left);
    }
    else if (insn_hw_count == 1u)
    {
        snprintf(txbuf,
                 sizeof(txbuf),
                 "DBG EVT type=%u pc=0x%08lX insn=0x%04X lr=0x%08lX xpsr=0x%08lX dfsr=0x%08lX left=%u\r\n",
                 (unsigned int)evt_msg->type,
                 (unsigned long)evt_msg->pc,
                 (unsigned int)insn_hw0,
                 (unsigned long)evt_msg->lr,
                 (unsigned long)evt_msg->xpsr,
                 (unsigned long)evt_msg->dfsr,
                 (unsigned int)evt_msg->step_left);
    }
    else
    {
        snprintf(txbuf,
                 sizeof(txbuf),
                 "DBG EVT type=%u pc=0x%08lX insn=NA lr=0x%08lX xpsr=0x%08lX dfsr=0x%08lX left=%u\r\n",
                 (unsigned int)evt_msg->type,
                 (unsigned long)evt_msg->pc,
                 (unsigned long)evt_msg->lr,
                 (unsigned long)evt_msg->xpsr,
                 (unsigned long)evt_msg->dfsr,
                 (unsigned int)evt_msg->step_left);
    }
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
 * Name        : DisableDbgBreakpoint
 * Descript    : 当前调试断点关闭函数
 * Input       : no
 * Output      : no
 * Note        : 根据当前断点类型关闭 FPB 硬件断点或恢复 BKPT 软件断点。
 *******************************************************************************/
void DisableDbgBreakpoint(void)
{
    volatile uint32_t *comp_reg;

    if (g_dbgctrl_bp_type == DBGCTRL_BP_BKPT)
    {
        DisableDbgBkptBreakpoint();
    }
    else if (g_dbgctrl_bp_type == DBGCTRL_BP_FPB)
    {
        comp_reg = GetDbgctrlFpbComparatorReg(g_dbgctrl_fpb_comp);
        if (comp_reg != (volatile uint32_t *)0)
        {
            *comp_reg = 0u;
        }
    }

    g_dbgctrl_fpb_comp = DBGCTRL_FPB_COMP_INVALID;
    g_dbgctrl_bp_type = DBGCTRL_BP_NONE;
    __DSB();
    __ISB();
}

/*******************************************************************************
 * Name        : FPB_Config
 * Descript    : FPB 比较器配置函数
 * Input       : comp_reg: 比较器寄存器地址
 *               replace: 替换类型
 *               compaddr: 断点地址
 *               enable: 使能位
 * Output      : no
 * Note        : 按给定替换类型和地址配置 Flash Patch and Breakpoint 比较器
 *******************************************************************************/
static void FPB_Config(volatile uint32_t *comp_reg,
                       uint8_t replace,
                       uint32_t compaddr,
                       uint8_t enable)
{
    *comp_reg = ((uint32_t)(replace & 0x03u) << 30) |   /* REPLACE 字段 */
                (compaddr & 0x1FFFFFFCu) |              /* 比较地址, 低 2 位清零 */
                (uint32_t)(enable & 0x01u);             /* 使能位 */
}

/*******************************************************************************
 * Name        : EnableDbgBreakpoint
 * Descript    : 当前调试断点打开函数
 * Input       : fpb_comp: FPB 代码比较器编号
 *               addr: 断点地址
 * Output      : 1: 断点已配置; 0: 断点配置失败
 * Note        : 主 SRAM 地址使用 BKPT 软件断点; 其他地址使用指定的 FPB 代码比较器。
 *******************************************************************************/
INT8U EnableDbgBreakpoint(uint8_t fpb_comp, uint32_t addr)
{
    uint32_t aligned_addr = addr & ~1UL;
    uint8_t replace = (aligned_addr & 0x2U) ? 2u : 1u;
    volatile uint32_t *comp_reg;

    DisableDbgBreakpoint();

    /* 主 SRAM 代码直接改写为 BKPT, 此时不会占用命令中选择的 FPB 比较器。 */
    if (IsDbgctrlRamAddr(aligned_addr) != 0u)
    {
        return EnableDbgBkptBreakpoint(aligned_addr);
    }

    comp_reg = GetDbgctrlFpbComparatorReg(fpb_comp);
    if (comp_reg == (volatile uint32_t *)0)
    {
        return 0u;
    }

    /* 先开启 FPB 模块, 再配置命令指定的代码比较器。 */
    DBGCTRL_FP_CTRL = DBGCTRL_FP_CTRL_KEY_Msk | DBGCTRL_FP_CTRL_ENABLE_Msk;
    FPB_Config(comp_reg, replace, aligned_addr, 1u);
    __DSB();
    __ISB();

    if ((*comp_reg & 0x1u) == 0u)
    {
        *comp_reg = 0u;
        return 0u;
    }

    g_dbgctrl_fpb_comp = fpb_comp;
    g_dbgctrl_bp_type = DBGCTRL_BP_FPB;
    return 1u;
}

/*******************************************************************************
 * Name        : DbgBreakpointOnHit
 * Descript    : 调试断点命中处理函数
 * Input       : frame: DebugMonitor 异常入栈现场
 *               dfsr: Debug Fault Status Register 命中原因
 * Output      : no
 * Note        : 统一关闭当前断点; 若命中 BKPT 软件断点, 还需要恢复原指令并回退 PC。
 *******************************************************************************/
void DbgBreakpointOnHit(DBGCTRL_STACK_FRAME *frame, uint32_t dfsr)
{
    DBGCTRL_BP_TYPE bp_type = g_dbgctrl_bp_type;
    uint32_t bkpt_bp_addr = g_dbgctrl_bkpt_bp_addr;
    uint8_t bkpt_bp_active = g_dbgctrl_bkpt_bp_active;

    DisableDbgBreakpoint();

    /*
     * BKPT 异常入栈的 PC 已经指向下一条指令。
     * 这里回退到断点地址, 让异常返回后执行刚恢复的原始指令。
     */
    if ((frame != (DBGCTRL_STACK_FRAME *)0) &&
        (bp_type == DBGCTRL_BP_BKPT) &&
        (bkpt_bp_active != 0u) &&
        ((dfsr & SCB_DFSR_BKPT_Msk) != 0u))
    {
        frame->pc = bkpt_bp_addr | 1UL;
    }
}

/*******************************************************************************
 * Name        : ApplyDbgctrlMode
 * Descript    : 调试模式应用函数
 * Input       : mode: 目标调试模式
 *               fpb_comp: FPB 代码比较器编号
 *               break_addr: 断点地址
 * Output      : 1: 模式已应用且断点已配置; 0: 模式未进入有效断点等待状态
 * Note        : 配置 DebugMonitor 路径相关寄存器, 为停止或单步调试模式做准备
 *******************************************************************************/
INT8U ApplyDbgctrlMode(DBGCTRL_MODE mode, uint8_t fpb_comp, uint32_t break_addr)
{
    INT8U bp_armed = 1u;     /* 当前命令的断点是否已经真正写入 BKPT 或配置到 FPB */

    CoreDebug->DEMCR &= ~(CoreDebug_DEMCR_MON_PEND_Msk | CoreDebug_DEMCR_MON_STEP_Msk);
    DisableDbgBreakpoint();

    if (mode == DBGCTRL_MODE_NORMAL)
    {
        CoreDebug->DEMCR &= ~CoreDebug_DEMCR_MON_EN_Msk;
        DBGCTRL_FP_CTRL = DBGCTRL_FP_CTRL_KEY_Msk;
        __DSB();
        __ISB();
    }
    else
    {
        CoreDebug->DEMCR |= CoreDebug_DEMCR_MON_EN_Msk;
        bp_armed = EnableDbgBreakpoint(fpb_comp, break_addr);

        if (mode == DBGCTRL_MODE_SINGLE_STEP)
        {
            /* 单步模式在断点命中前先不打开 MON_STEP, 命中后再开启。 */
        }

        if (bp_armed == 0u)
        {
            CoreDebug->DEMCR &= ~CoreDebug_DEMCR_MON_EN_Msk;
        }
    }

    return bp_armed;
}
