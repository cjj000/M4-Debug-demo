#include "sys.h"
#include "sysfunc.h"

#define DWTCTRL_MAX_COMP              4u
#define DWTCTRL_MAX_MASK_BITS         31u
#define DWTCTRL_DATA_VALUE_COMP       1u

/* DWT FUNCTION[3:0] 的常用比较功能编码。 */
#define DWTCTRL_FUNC_DISABLED         0x0UL
#define DWTCTRL_FUNC_PC_MATCH         0x4UL
#define DWTCTRL_FUNC_DATA_READ        0x5UL
#define DWTCTRL_FUNC_DATA_WRITE       0x6UL
#define DWTCTRL_FUNC_DATA_RW          0x7UL

/*******************************************************************************
 * Name        : DWTCTRL_GetComparatorCount
 * Descript    : 获取当前内核实现的 DWT 比较器数量
 * Input       : no
 * Output      : 比较器数量, STM32F4/Cortex-M4 通常为 4
 * Note        : DWT_Type 只定义 COMP0~COMP3, 因此返回值最多限制为 4
 *******************************************************************************/
uint8_t DWTCTRL_GetComparatorCount(void)
{
    uint32_t count;

    count = (DWT->CTRL & DWT_CTRL_NUMCOMP_Msk) >> DWT_CTRL_NUMCOMP_Pos;
    if (count > DWTCTRL_MAX_COMP)
    {
        count = DWTCTRL_MAX_COMP;
    }

    return (uint8_t)count;
}

/*******************************************************************************
 * Name        : DWTCTRL_EnableTraceAndGetComparatorCount
 * Descript    : 打开 CoreSight trace 总开关并读取 DWT 比较器数量
 * Input       : no
 * Output      : 当前内核实现的 DWT 比较器数量
 * Note        : 配置 DWT 比较器前统一使用该函数, 避免重复读取 NUMCOMP。
 *******************************************************************************/
static uint8_t DWTCTRL_EnableTraceAndGetComparatorCount(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    __DSB();
    __ISB();

    return DWTCTRL_GetComparatorCount();
}

/*******************************************************************************
 * Name        : DWTCTRL_EnableTrace
 * Descript    : 打开 DWT/ITM/ETM 所在的 CoreSight trace 总开关
 * Input       : no
 * Output      : 1: DWT 可用; 0: 当前内核没有实现 DWT 比较器
 * Note        : DWT 周期计数器和比较器都要求 DEMCR.TRCENA 先置位
 *******************************************************************************/
INT8U DWTCTRL_EnableTrace(void)
{
    return (DWTCTRL_EnableTraceAndGetComparatorCount() != 0u) ? 1u : 0u;
}

/*******************************************************************************
 * Name        : DWTCTRL_EnableDebugMonitor
 * Descript    : 打开 DebugMonitor 异常入口
 * Input       : no
 * Output      : no
 * Note        : DWT 比较命中后若希望进入 DebugMon_HandlerC, 需要打开 MON_EN
 *******************************************************************************/
void DWTCTRL_EnableDebugMonitor(void)
{
    CoreDebug->DEMCR |= (CoreDebug_DEMCR_TRCENA_Msk | CoreDebug_DEMCR_MON_EN_Msk);
    __DSB();
    __ISB();
}

/*******************************************************************************
 * Name        : DWTCTRL_DisableDebugMonitor
 * Descript    : 关闭 DebugMonitor 异常入口
 * Input       : no
 * Output      : no
 * Note        : 只关闭 MON_EN, 不关闭 TRCENA, 避免影响仍在运行的 CYCCNT
 *******************************************************************************/
void DWTCTRL_DisableDebugMonitor(void)
{
    CoreDebug->DEMCR &= ~CoreDebug_DEMCR_MON_EN_Msk;
    __DSB();
    __ISB();
}

/*******************************************************************************
 * Name        : DWTCTRL_GetCompReg
 * Descript    : 获取指定 DWT 比较器的 COMP 寄存器地址
 * Input       : comp: 比较器编号
 * Output      : COMP 寄存器指针; 0 表示编号不支持
 * Note        : COMP 保存指令地址、数据地址或数据值等比较目标。
 *******************************************************************************/
static volatile uint32_t *DWTCTRL_GetCompReg(uint8_t comp)
{
    switch (comp)
    {
        case 0u:
            return &DWT->COMP0;
        case 1u:
            return &DWT->COMP1;
        case 2u:
            return &DWT->COMP2;
        case 3u:
            return &DWT->COMP3;
        default:
            break;
    }

    return (volatile uint32_t *)0;
}

/*******************************************************************************
 * Name        : DWTCTRL_GetMaskReg
 * Descript    : 获取指定 DWT 比较器的 MASK 寄存器地址
 * Input       : comp: 比较器编号
 * Output      : MASK 寄存器指针; 0 表示编号不支持
 * Note        : MASK 表示地址比较时忽略的低地址位数。
 *******************************************************************************/
static volatile uint32_t *DWTCTRL_GetMaskReg(uint8_t comp)
{
    switch (comp)
    {
        case 0u:
            return &DWT->MASK0;
        case 1u:
            return &DWT->MASK1;
        case 2u:
            return &DWT->MASK2;
        case 3u:
            return &DWT->MASK3;
        default:
            break;
    }

    return (volatile uint32_t *)0;
}

/*******************************************************************************
 * Name        : DWTCTRL_GetFunctionReg
 * Descript    : 获取指定 DWT 比较器的 FUNCTION 寄存器地址
 * Input       : comp: 比较器编号
 * Output      : FUNCTION 寄存器指针; 0 表示编号不支持
 * Note        : FUNCTION 负责选择比较类型, 并保存 MATCHED 等状态位。
 *******************************************************************************/
static volatile uint32_t *DWTCTRL_GetFunctionReg(uint8_t comp)
{
    switch (comp)
    {
        case 0u:
            return &DWT->FUNCTION0;
        case 1u:
            return &DWT->FUNCTION1;
        case 2u:
            return &DWT->FUNCTION2;
        case 3u:
            return &DWT->FUNCTION3;
        default:
            break;
    }

    return (volatile uint32_t *)0;
}

/*******************************************************************************
 * Name        : DWTCTRL_IsValidComparator
 * Descript    : 判断 DWT 比较器编号是否有效
 * Input       : comp: 比较器编号
 * Output      : 1: 编号有效; 0: 编号超出当前内核实现范围
 * Note        : 实际可用比较器数量由 DWT->CTRL.NUMCOMP 给出。
 *******************************************************************************/
static INT8U DWTCTRL_IsValidComparator(uint8_t comp)
{
    return (comp < DWTCTRL_GetComparatorCount()) ? 1u : 0u;
}

/*******************************************************************************
 * Name        : DWTCTRL_IsValidMask
 * Descript    : 判断 DWT 地址 mask 参数是否有效
 * Input       : mask_bits: 地址比较忽略的低地址位数
 * Output      : 1: 参数有效; 0: 参数超出支持范围
 * Note        : Cortex-M DWT MASK 字段按低地址位数配置, 当前限制为 0~31。
 *******************************************************************************/
static INT8U DWTCTRL_IsValidMask(uint8_t mask_bits)
{
    return (mask_bits <= DWTCTRL_MAX_MASK_BITS) ? 1u : 0u;
}

/*******************************************************************************
 * Name        : DWTCTRL_IsAddrAlignedToMask
 * Descript    : 判断地址是否满足 DWT mask 对齐要求
 * Input       : addr: 待比较的地址
 *               mask_bits: 地址比较忽略的低地址位数
 * Output      : 1: 地址满足对齐; 0: 地址低位与 mask 范围冲突
 * Note        : mask_bits 非 0 时, 被忽略的低地址位必须为 0。
 *******************************************************************************/
static INT8U DWTCTRL_IsAddrAlignedToMask(uint32_t addr, uint8_t mask_bits)
{
    uint32_t mask;

    if (mask_bits == 0u)
    {
        return 1u;
    }

    mask = (1UL << mask_bits) - 1UL;

    return ((addr & mask) == 0u) ? 1u : 0u;
}

/*******************************************************************************
 * Name        : DWTCTRL_MakeAccessFunction
 * Descript    : 根据访问类型生成 DWT FUNCTION 比较编码
 * Input       : access_mode: DWTCTRL_ACCESS_READ/WRITE/READWRITE
 * Output      : FUNCTION[3:0] 编码; 0 表示访问类型无效
 * Note        : 数据地址和值比较都会复用这个访问类型编码。
 *******************************************************************************/
static uint32_t DWTCTRL_MakeAccessFunction(uint8_t access_mode)
{
    switch (access_mode)
    {
        case DWTCTRL_ACCESS_READ:
            return DWTCTRL_FUNC_DATA_READ;
        case DWTCTRL_ACCESS_WRITE:
            return DWTCTRL_FUNC_DATA_WRITE;
        case DWTCTRL_ACCESS_READWRITE:
            return DWTCTRL_FUNC_DATA_RW;
        default:
            break;
    }

    return DWTCTRL_FUNC_DISABLED;
}

/*******************************************************************************
 * Name        : DWTCTRL_IsValidDataSize
 * Descript    : 判断 DWT 数据值比较宽度是否有效
 * Input       : data_size: DWTCTRL_SIZE_BYTE/HALFWORD/WORD
 * Output      : 1: 宽度有效; 0: 宽度无效
 * Note        : 数据值比较宽度最终写入 FUNCTION.DATAVSIZE。
 *******************************************************************************/
static INT8U DWTCTRL_IsValidDataSize(uint8_t data_size)
{
    return (data_size <= DWTCTRL_SIZE_WORD) ? 1u : 0u;
}

/*******************************************************************************
 * Name        : DWTCTRL_FormatDataValue
 * Descript    : 校验并生成写入 DWT_COMPn 的数据值比较格式
 * Input       : value: 命令指定的数据值
 *               data_size: DWTCTRL_SIZE_BYTE/HALFWORD/WORD
 *               compare_value: 格式化后的 32 bit 比较值输出
 * Output      : 1: 参数有效; 0: 数据宽度无效或数值超出宽度
 * Note        : byte/halfword 比较要求把目标值复制到 COMPn 的全部字节/半字。
 *******************************************************************************/
static INT8U DWTCTRL_FormatDataValue(uint32_t value,
                                    uint8_t data_size,
                                    uint32_t *compare_value)
{
    uint32_t formatted_value;

    if (compare_value == (uint32_t *)0)
    {
        return 0u;
    }

    switch (data_size)
    {
        case DWTCTRL_SIZE_BYTE:
            if (value > 0xFFu)
            {
                return 0u;
            }
            formatted_value = value |
                              (value << 8) |
                              (value << 16) |
                              (value << 24);
            break;

        case DWTCTRL_SIZE_HALFWORD:
            if (value > 0xFFFFu)
            {
                return 0u;
            }
            formatted_value = value | (value << 16);
            break;

        case DWTCTRL_SIZE_WORD:
            formatted_value = value;
            break;

        default:
            return 0u;
    }

    *compare_value = formatted_value;
    return 1u;
}

/*******************************************************************************
 * Name        : DWTCTRL_MakeDataValueFunction
 * Descript    : 生成 DWT 数据值比较 FUNCTION 配置值
 * Input       : data_size: 数据值比较宽度
 *               access_mode: 数据访问类型
 * Output      : FUNCTION 配置值; 0 表示参数无效
 * Note        : 返回值包含 DATAVMATCH、DATAVSIZE 和读写访问类型。
 *******************************************************************************/
static uint32_t DWTCTRL_MakeDataValueFunction(uint8_t data_size, uint8_t access_mode)
{
    uint32_t function;

    function = DWTCTRL_MakeAccessFunction(access_mode);
    if ((function == DWTCTRL_FUNC_DISABLED) ||
        (DWTCTRL_IsValidDataSize(data_size) == 0u))
    {
        return DWTCTRL_FUNC_DISABLED;
    }

    /*
     * 支持数据值比较的比较器如果存在, 必须从 comparator 1 开始连续编号。
     * DATAVMATCH 表示当前比较器保存数据值, FUNCTION[3:0] 仍然选择读/写访问类型。
     */
    return function |
           DWT_FUNCTION_DATAVMATCH_Msk |
           ((uint32_t)data_size << DWT_FUNCTION_DATAVSIZE_Pos);
}

/*******************************************************************************
 * Name        : DWTCTRL_ProbeDataValueComparator
 * Descript    : 探测指定比较器是否实现数据值比较及第二地址链接
 * Input       : function_reg: 待探测比较器的 FUNCTION 寄存器
 *               link1_enabled: LNK1ENA 探测结果输出
 * Output      : 1: DATAVMATCH 可写且已实现; 0: 当前比较器不支持数据值比较
 * Note        : 不硬编码具体比较器能力, 通过 DATAVMATCH 写入回读确认。
 *******************************************************************************/
static INT8U DWTCTRL_ProbeDataValueComparator(volatile uint32_t *function_reg,
                                              uint8_t *link1_enabled)
{
    uint32_t actual;

    if ((function_reg == (volatile uint32_t *)0) ||
        (link1_enabled == (uint8_t *)0))
    {
        return 0u;
    }

    *function_reg = DWTCTRL_FUNC_DISABLED;
    *function_reg = DWT_FUNCTION_DATAVMATCH_Msk;
    __DSB();
    __ISB();

    actual = *function_reg;
    *link1_enabled = ((actual & DWT_FUNCTION_LNK1ENA_Msk) != 0u) ? 1u : 0u;

    *function_reg = DWTCTRL_FUNC_DISABLED;
    __DSB();
    __ISB();

    return ((actual & DWT_FUNCTION_DATAVMATCH_Msk) != 0u) ? 1u : 0u;
}

/*******************************************************************************
 * Name        : DWTCTRL_AddDataValueAddressLinks
 * Descript    : 设置数据值比较使用的 DATAVADDR0/1 链接
 * Input       : function: 数据值比较 FUNCTION 基础配置
 *               linked_comp: DATAVADDR0/1 指向的比较器编号
 *               link1_enabled: 非 0 表示硬件实现第二地址链接
 * Output      : 加入 DATAVADDR0/1 后的 FUNCTION 配置
 * Note        : 任意地址值比较时 linked_comp 指向值比较器自身。
 *******************************************************************************/
static uint32_t DWTCTRL_AddDataValueAddressLinks(uint32_t function,
                                                 uint8_t linked_comp,
                                                 uint8_t link1_enabled)
{
    function |= ((uint32_t)linked_comp << DWT_FUNCTION_DATAVADDR0_Pos);
    if (link1_enabled != 0u)
    {
        function |= ((uint32_t)linked_comp << DWT_FUNCTION_DATAVADDR1_Pos);
    }

    return function;
}

/*******************************************************************************
 * Name        : DWTCTRL_ClearDwtTrapFlag
 * Descript    : 清除 DWTTRAP 调试事件标志
 * Input       : no
 * Output      : no
 * Note        : 写 1 清 DFSR.DWTTRAP, 避免旧命中状态影响后续判断。
 *******************************************************************************/
static void DWTCTRL_ClearDwtTrapFlag(void)
{
#ifdef SCB_DFSR_DWTTRAP_Msk
    SCB->DFSR = SCB_DFSR_DWTTRAP_Msk;
#endif
}

/*******************************************************************************
 * Name        : DWTCTRL_IsFunctionSet
 * Descript    : 校验 DWT FUNCTION 寄存器是否按预期配置成功
 * Input       : function_reg: FUNCTION 寄存器地址
 *               expected: 期望写入的 FUNCTION 关键位
 * Output      : 1: 配置匹配; 0: 配置不匹配
 * Note        : 只比较功能相关位, 不比较 MATCHED 等硬件状态位。
 *******************************************************************************/
static INT8U DWTCTRL_IsFunctionSet(volatile uint32_t *function_reg, uint32_t expected)
{
    uint32_t actual;

    actual = *function_reg & (DWT_FUNCTION_DATAVMATCH_Msk |
                              DWT_FUNCTION_DATAVSIZE_Msk |
                              DWT_FUNCTION_DATAVADDR0_Msk |
                              DWT_FUNCTION_DATAVADDR1_Msk |
                              DWT_FUNCTION_FUNCTION_Msk);
    expected &= (DWT_FUNCTION_DATAVMATCH_Msk |
                 DWT_FUNCTION_DATAVSIZE_Msk |
                 DWT_FUNCTION_DATAVADDR0_Msk |
                 DWT_FUNCTION_DATAVADDR1_Msk |
                 DWT_FUNCTION_FUNCTION_Msk);

    return (actual == expected) ? 1u : 0u;
}

/*******************************************************************************
 * Name        : DWTCTRL_DisableComparator
 * Descript    : 关闭指定 DWT 比较器
 * Input       : comp: 比较器编号, 0~3
 * Output      : no
 * Note        : 先清 FUNCTION, 再清 COMP/MASK, 避免改配置时产生误触发
 *******************************************************************************/
void DWTCTRL_DisableComparator(uint8_t comp)
{
    volatile uint32_t *comp_reg;
    volatile uint32_t *mask_reg;
    volatile uint32_t *function_reg;

    if (DWTCTRL_IsValidComparator(comp) == 0u)
    {
        return;
    }

    comp_reg = DWTCTRL_GetCompReg(comp);
    mask_reg = DWTCTRL_GetMaskReg(comp);
    function_reg = DWTCTRL_GetFunctionReg(comp);

    if ((comp_reg == (volatile uint32_t *)0) ||
        (mask_reg == (volatile uint32_t *)0) ||
        (function_reg == (volatile uint32_t *)0))
    {
        return;
    }

    *function_reg = DWTCTRL_FUNC_DISABLED;
    *comp_reg = 0u;
    *mask_reg = 0u;
    __DSB();
    __ISB();
}

/*******************************************************************************
 * Name        : DWTCTRL_DisableAllComparators
 * Descript    : 关闭所有已实现的 DWT 比较器
 * Input       : no
 * Output      : no
 * Note        : 不影响 CYCCNT, 只清除 COMP/MASK/FUNCTION 比较配置
 *******************************************************************************/
void DWTCTRL_DisableAllComparators(void)
{
    uint8_t comp;
    uint8_t count;

    count = DWTCTRL_GetComparatorCount();
    for (comp = 0u; comp < count; comp++)
    {
        DWTCTRL_DisableComparator(comp);
    }

    DWTCTRL_ClearDwtTrapFlag();
}

/*******************************************************************************
 * Name        : DWTCTRL_CycleCounterInit
 * Descript    : 初始化并打开 DWT 周期计数器
 * Input       : no
 * Output      : 1: CYCCNT 已打开; 0: 当前内核未实现 CYCCNT
 * Note        : CYCCNT 按 CPU core clock 递增, 可用于测量代码执行周期
 *******************************************************************************/
INT8U DWTCTRL_CycleCounterInit(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;

    if ((DWT->CTRL & DWT_CTRL_NOCYCCNT_Msk) != 0u)
    {
        return 0u;
    }

    DWT->CYCCNT = 0u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    __DSB();
    __ISB();

    return ((DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk) != 0u) ? 1u : 0u;
}

/*******************************************************************************
 * Name        : DWTCTRL_CycleCounterReset
 * Descript    : 清零 DWT 周期计数器
 * Input       : no
 * Output      : no
 * Note        : 不改变 CYCCNTENA 状态, 只把当前计数值清零
 *******************************************************************************/
void DWTCTRL_CycleCounterReset(void)
{
    DWT->CYCCNT = 0u;
}

/*******************************************************************************
 * Name        : DWTCTRL_CycleCounterGet
 * Descript    : 读取 DWT 周期计数器当前值
 * Input       : no
 * Output      : 当前 CYCCNT 值
 * Note        : 计数器为 32 位, 长时间运行后会自然回绕
 *******************************************************************************/
uint32_t DWTCTRL_CycleCounterGet(void)
{
    return DWT->CYCCNT;
}

/*******************************************************************************
 * Name        : DWTCTRL_CycleCounterStop
 * Descript    : 停止 DWT 周期计数器
 * Input       : no
 * Output      : no
 * Note        : 只清 CYCCNTENA, 不清 CYCCNT 当前值
 *******************************************************************************/
void DWTCTRL_CycleCounterStop(void)
{
    DWT->CTRL &= ~DWT_CTRL_CYCCNTENA_Msk;
}

/*******************************************************************************
 * Name        : DWTCTRL_SetInstructionAddressComparator
 * Descript    : 配置 DWT 指令地址比较
 * Input       : comp: 比较器编号
 *               addr: 指令地址, Thumb 函数地址可带 bit0
 *               mask_bits: 忽略的低地址位数, 0 表示精确比较
 * Output      : 1: 配置成功; 0: 比较器或参数不支持
 * Note        : 命中后会产生 DWTTRAP 调试事件, 是否进入 DebugMonitor 取决于 MON_EN
 *******************************************************************************/
INT8U DWTCTRL_SetInstructionAddressComparator(uint8_t comp, uint32_t addr, uint8_t mask_bits)
{
    volatile uint32_t *comp_reg;
    volatile uint32_t *mask_reg;
    volatile uint32_t *function_reg;
    uint32_t aligned_addr;
    uint8_t comparator_count;

    aligned_addr = addr & ~1UL;
    comparator_count = DWTCTRL_EnableTraceAndGetComparatorCount();

    if ((comparator_count == 0u) ||
        (comp >= comparator_count) ||
        (DWTCTRL_IsValidMask(mask_bits) == 0u) ||
        (DWTCTRL_IsAddrAlignedToMask(aligned_addr, mask_bits) == 0u))
    {
        return 0u;
    }

    comp_reg = DWTCTRL_GetCompReg(comp);
    mask_reg = DWTCTRL_GetMaskReg(comp);
    function_reg = DWTCTRL_GetFunctionReg(comp);

    *function_reg = DWTCTRL_FUNC_DISABLED;
    *comp_reg = aligned_addr;
    *mask_reg = (uint32_t)mask_bits;
    DWTCTRL_ClearDwtTrapFlag();
    *function_reg = DWTCTRL_FUNC_PC_MATCH;
    __DSB();
    __ISB();

    return DWTCTRL_IsFunctionSet(function_reg, DWTCTRL_FUNC_PC_MATCH);
}

/*******************************************************************************
 * Name        : DWTCTRL_SetDataAddressComparator
 * Descript    : 配置 DWT 数据地址比较
 * Input       : comp: 比较器编号
 *               addr: 数据地址
 *               mask_bits: 忽略的低地址位数, 0 表示精确比较
 *               access_mode: DWTCTRL_ACCESS_READ/WRITE/READWRITE
 * Output      : 1: 配置成功; 0: 比较器或参数不支持
 * Note        : 可用于观察某个变量或一段地址范围的读、写、读写访问
 *******************************************************************************/
INT8U DWTCTRL_SetDataAddressComparator(uint8_t comp, uint32_t addr, uint8_t mask_bits, uint8_t access_mode)
{
    volatile uint32_t *comp_reg;
    volatile uint32_t *mask_reg;
    volatile uint32_t *function_reg;
    uint32_t function;
    uint8_t comparator_count;

    function = DWTCTRL_MakeAccessFunction(access_mode);
    comparator_count = DWTCTRL_EnableTraceAndGetComparatorCount();

    if ((comparator_count == 0u) ||
        (function == DWTCTRL_FUNC_DISABLED) ||
        (comp >= comparator_count) ||
        (DWTCTRL_IsValidMask(mask_bits) == 0u) ||
        (DWTCTRL_IsAddrAlignedToMask(addr, mask_bits) == 0u))
    {
        return 0u;
    }

    comp_reg = DWTCTRL_GetCompReg(comp);
    mask_reg = DWTCTRL_GetMaskReg(comp);
    function_reg = DWTCTRL_GetFunctionReg(comp);

    *function_reg = DWTCTRL_FUNC_DISABLED;
    *comp_reg = addr;
    *mask_reg = (uint32_t)mask_bits;
    DWTCTRL_ClearDwtTrapFlag();
    *function_reg = function;
    __DSB();
    __ISB();

    return DWTCTRL_IsFunctionSet(function_reg, function);
}

/*******************************************************************************
 * Name        : DWTCTRL_SetDataValueComparator
 * Descript    : 配置 DWT 数据值比较
 * Input       : comp: 数据值比较器编号, 必须从 COMP1 开始
 *               value: 要匹配的数据值
 *               data_size: DWTCTRL_SIZE_BYTE/HALFWORD/WORD
 *               access_mode: DWTCTRL_ACCESS_READ/WRITE/READWRITE
 * Output      : 1: 配置成功; 0: 当前内核或参数不支持
 * Note        : 支持数据值比较的比较器从 COMP1 开始, COMP0 不用于单独数据值比较。
 *               若实际芯片要求地址一起参与匹配, 请使用 DWTCTRL_SetDataAddressValueComparator。
 *******************************************************************************/
INT8U DWTCTRL_SetDataValueComparator(uint8_t comp, uint32_t value, uint8_t data_size, uint8_t access_mode)
{
    volatile uint32_t *comp_reg;
    volatile uint32_t *mask_reg;
    volatile uint32_t *function_reg;
    uint32_t compare_value;
    uint32_t function;
    uint8_t comparator_count;
    uint8_t link1_enabled;

    function = DWTCTRL_MakeDataValueFunction(data_size, access_mode);
    comparator_count = DWTCTRL_EnableTraceAndGetComparatorCount();

    if ((comp < DWTCTRL_DATA_VALUE_COMP) ||
        (comp >= comparator_count) ||
        (function == DWTCTRL_FUNC_DISABLED) ||
        (DWTCTRL_FormatDataValue(value, data_size, &compare_value) == 0u))
    {
        return 0u;
    }

    comp_reg = DWTCTRL_GetCompReg(comp);
    mask_reg = DWTCTRL_GetMaskReg(comp);
    function_reg = DWTCTRL_GetFunctionReg(comp);

    if (DWTCTRL_ProbeDataValueComparator(function_reg, &link1_enabled) == 0u)
    {
        return 0u;
    }

    function = DWTCTRL_AddDataValueAddressLinks(function,
                                                comp,
                                                link1_enabled);

    *comp_reg = compare_value;
    *mask_reg = 0u;
    DWTCTRL_ClearDwtTrapFlag();
    *function_reg = function;
    __DSB();
    __ISB();

    return DWTCTRL_IsFunctionSet(function_reg, function);
}

/*******************************************************************************
 * Name        : DWTCTRL_SetDataAddressValueComparator
 * Descript    : 配置 DWT 数据地址 + 数据值组合比较
 * Input       : addr_comp: 地址比较器编号
 *               value_comp: 数据值比较器编号, 必须从 COMP1 开始
 *               addr: 数据地址
 *               mask_bits: 地址比较忽略的低地址位数
 *               value: 要匹配的数据值
 *               data_size: DWTCTRL_SIZE_BYTE/HALFWORD/WORD
 *               access_mode: DWTCTRL_ACCESS_READ/WRITE/READWRITE
 * Output      : 1: 配置成功; 0: 当前内核或参数不支持
 * Note        : addr_comp 保存地址条件, value_comp 保存数据值条件;
 *               DATAVADDR0 指向 addr_comp, 因此命中条件为地址和值同时匹配。
 *******************************************************************************/
INT8U DWTCTRL_SetDataAddressValueComparator(uint8_t addr_comp,
                                            uint8_t value_comp,
                                            uint32_t addr,
                                            uint8_t mask_bits,
                                            uint32_t value,
                                            uint8_t data_size,
                                            uint8_t access_mode)
{
    volatile uint32_t *addr_comp_reg;
    volatile uint32_t *addr_mask_reg;
    volatile uint32_t *addr_function_reg;
    volatile uint32_t *value_comp_reg;
    volatile uint32_t *value_mask_reg;
    volatile uint32_t *value_function_reg;
    uint32_t compare_value;
    uint32_t value_function;
    uint8_t comparator_count;
    uint8_t link1_enabled;

    value_function = DWTCTRL_MakeDataValueFunction(data_size, access_mode);
    comparator_count = DWTCTRL_EnableTraceAndGetComparatorCount();

    if ((addr_comp >= comparator_count) ||
        (value_comp < DWTCTRL_DATA_VALUE_COMP) ||
        (value_comp >= comparator_count) ||
        (addr_comp == value_comp) ||
        (DWTCTRL_IsValidMask(mask_bits) == 0u) ||
        (DWTCTRL_IsAddrAlignedToMask(addr, mask_bits) == 0u) ||
        (value_function == DWTCTRL_FUNC_DISABLED) ||
        (DWTCTRL_FormatDataValue(value, data_size, &compare_value) == 0u))
    {
        return 0u;
    }

    addr_comp_reg = DWTCTRL_GetCompReg(addr_comp);
    addr_mask_reg = DWTCTRL_GetMaskReg(addr_comp);
    addr_function_reg = DWTCTRL_GetFunctionReg(addr_comp);
    value_comp_reg = DWTCTRL_GetCompReg(value_comp);
    value_mask_reg = DWTCTRL_GetMaskReg(value_comp);
    value_function_reg = DWTCTRL_GetFunctionReg(value_comp);

    if (DWTCTRL_ProbeDataValueComparator(value_function_reg,
                                         &link1_enabled) == 0u)
    {
        return 0u;
    }

    *addr_function_reg = DWTCTRL_FUNC_DISABLED;
    *value_function_reg = DWTCTRL_FUNC_DISABLED;

    *addr_comp_reg = addr;
    *addr_mask_reg = (uint32_t)mask_bits;
    *value_comp_reg = compare_value;
    *value_mask_reg = 0u;

    value_function = DWTCTRL_AddDataValueAddressLinks(value_function,
                                                      addr_comp,
                                                      link1_enabled);

    DWTCTRL_ClearDwtTrapFlag();
    *value_function_reg = value_function;
    __DSB();
    __ISB();

    if (DWTCTRL_IsFunctionSet(addr_function_reg,
                              DWTCTRL_FUNC_DISABLED) == 0u)
    {
        return 0u;
    }

    return DWTCTRL_IsFunctionSet(value_function_reg, value_function);
}

/*******************************************************************************
 * Name        : DWTCTRL_IsComparatorMatched
 * Descript    : 查询指定 DWT 比较器是否已经匹配过
 * Input       : comp: 比较器编号
 * Output      : 1: MATCHED 位置位; 0: 未匹配或比较器不存在
 * Note        : MATCHED 是硬件状态位, 可用于调试时辅助判断是哪路比较器触发
 *******************************************************************************/
INT8U DWTCTRL_IsComparatorMatched(uint8_t comp)
{
    volatile uint32_t *function_reg;

    if (DWTCTRL_IsValidComparator(comp) == 0u)
    {
        return 0u;
    }

    function_reg = DWTCTRL_GetFunctionReg(comp);
    if (function_reg == (volatile uint32_t *)0)
    {
        return 0u;
    }

    return ((*function_reg & DWT_FUNCTION_MATCHED_Msk) != 0u) ? 1u : 0u;
}
