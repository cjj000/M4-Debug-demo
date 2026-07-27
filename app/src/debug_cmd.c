#include "sys.h"
#include "data.h"
#include "sysfunc.h"
#include <string.h>
#include <stdio.h>

#define DBGCTRL_MAX_TOKENS             9u

/*******************************************************************************
 * Name        : TrimDbgctrlFrame
 * Descript    : 调试命令尾部空白裁剪函数
 * Input       : frame: 以 '\0' 结尾的命令字符串
 * Output      : 无
 * Note        : 串口帧末尾可能带 \r、\n、空格或 Tab, 分词解析前统一去掉。
 *******************************************************************************/
static void TrimDbgctrlFrame(char *frame)
{
    size_t len;

    if (frame == (char *)0)
    {
        return;
    }

    len = strlen(frame);
    while ((len > 0u) &&
           ((frame[len - 1u] == '\r') ||
            (frame[len - 1u] == '\n') ||
            (frame[len - 1u] == ' ') ||
            (frame[len - 1u] == '\t')))
    {
        frame[len - 1u] = '\0';
        len--;
    }
}

/*******************************************************************************
 * Name        : SplitDbgctrlTokens
 * Descript    : 调试命令分词函数
 * Input       : frame: 命令字符串, 函数内部会原地修改
 *               tokens: 分词结果指针数组
 *               max_tokens: 调用方支持的最大 token 数量
 * Output      : token 数量; 返回 max_tokens + 1 表示 token 过多
 * Note        : 所有调试命令都先按空格/Tab 分词, 再进入统一解析流程。
 *******************************************************************************/
static uint8_t SplitDbgctrlTokens(char *frame, char *tokens[], uint8_t max_tokens)
{
    uint8_t count = 0u;
    char *p = frame;

    if ((frame == (char *)0) || (tokens == (char **)0) || (max_tokens == 0u))
    {
        return 0u;
    }

    while (*p != '\0')
    {
        while ((*p == ' ') || (*p == '\t'))
        {
            p++;
        }

        if (*p == '\0')
        {
            break;
        }

        if (count >= max_tokens)
        {
            return (uint8_t)(max_tokens + 1u);
        }

        tokens[count] = p;
        count++;

        while ((*p != '\0') && (*p != ' ') && (*p != '\t'))
        {
            p++;
        }

        if (*p != '\0')
        {
            *p = '\0';
            p++;
        }
    }

    return count;
}

/*******************************************************************************
 * Name        : IsDbgctrlTextEqual
 * Descript    : 命令 token 忽略大小写比较函数
 * Input       : lhs/rhs: 待比较字符串
 * Output      : 1: 相等; 0: 不相等
 * Note        : 命令关键字、别名、size 和 access 参数统一使用这个函数比较。
 *******************************************************************************/
static INT8U IsDbgctrlTextEqual(const char *lhs, const char *rhs)
{
    if ((lhs == (const char *)0) || (rhs == (const char *)0))
    {
        return 0u;
    }

    while ((*lhs != '\0') && (*rhs != '\0'))
    {
        char lhs_ch = *lhs;
        char rhs_ch = *rhs;

        if ((lhs_ch >= 'A') && (lhs_ch <= 'Z'))
        {
            lhs_ch = (char)(lhs_ch - 'A' + 'a');
        }

        if ((rhs_ch >= 'A') && (rhs_ch <= 'Z'))
        {
            rhs_ch = (char)(rhs_ch - 'A' + 'a');
        }

        if (lhs_ch != rhs_ch)
        {
            return 0u;
        }

        lhs++;
        rhs++;
    }

    return ((*lhs == '\0') && (*rhs == '\0')) ? 1u : 0u;
}

/*******************************************************************************
 * Name        : ParseDbgctrlHexToken
 * Descript    : 十六进制参数 token 解析函数
 * Input       : token: 参数文本
 *               value: uint32 解析结果输出
 * Output      : 1: 解析成功; 0: 参数无效
 * Note        : 兼容原来的 "%lx" 命令格式, 地址和值即使不带 0x 也按十六进制解析。
 *******************************************************************************/
static INT8U ParseDbgctrlHexToken(const char *token, uint32_t *value)
{
    unsigned long parsed;
    char tail;

    if ((token == (const char *)0) || (value == (uint32_t *)0))
    {
        return 0u;
    }

    if (sscanf(token, "%lx%c", &parsed, &tail) != 1)
    {
        return 0u;
    }

    *value = (uint32_t)parsed;
    return 1u;
}

/*******************************************************************************
 * Name        : ParseDbgctrlDecToken
 * Descript    : 十进制参数 token 解析函数
 * Input       : token: 参数文本
 *               value: uint32 解析结果输出
 * Output      : 1: 解析成功; 0: 参数无效
 * Note        : 用于比较器编号、mask 位数和调试触发次数等十进制参数。
 *******************************************************************************/
static INT8U ParseDbgctrlDecToken(const char *token, uint32_t *value)
{
    unsigned long parsed;
    char tail;

    if ((token == (const char *)0) || (value == (uint32_t *)0))
    {
        return 0u;
    }

    if (sscanf(token, "%lu%c", &parsed, &tail) != 1)
    {
        return 0u;
    }

    *value = (uint32_t)parsed;
    return 1u;
}

/*******************************************************************************
 * Name        : ParseDwtAccessToken
 * Descript    : DWT 访问类型参数解析函数
 * Input       : token: 访问类型 token
 *               access_mode: 访问类型解析结果输出
 * Output      : 1: 解析成功; 0: 参数无效
 * Note        : 支持 r/read/0、w/write/1、rw/readwrite/2。
 *******************************************************************************/
static INT8U ParseDwtAccessToken(const char *token, uint8_t *access_mode)
{
    if ((token == (const char *)0) || (access_mode == (uint8_t *)0))
    {
        return 0u;
    }

    if ((IsDbgctrlTextEqual(token, "0") != 0u) ||
        (IsDbgctrlTextEqual(token, "r") != 0u) ||
        (IsDbgctrlTextEqual(token, "read") != 0u))
    {
        *access_mode = DWTCTRL_ACCESS_READ;
        return 1u;
    }

    if ((IsDbgctrlTextEqual(token, "1") != 0u) ||
        (IsDbgctrlTextEqual(token, "w") != 0u) ||
        (IsDbgctrlTextEqual(token, "write") != 0u))
    {
        *access_mode = DWTCTRL_ACCESS_WRITE;
        return 1u;
    }

    if ((IsDbgctrlTextEqual(token, "2") != 0u) ||
        (IsDbgctrlTextEqual(token, "rw") != 0u) ||
        (IsDbgctrlTextEqual(token, "readwrite") != 0u))
    {
        *access_mode = DWTCTRL_ACCESS_READWRITE;
        return 1u;
    }

    return 0u;
}

/*******************************************************************************
 * Name        : ParseDwtSizeToken
 * Descript    : DWT 数据宽度参数解析函数
 * Input       : token: 数据宽度 token
 *               data_size: 数据宽度解析结果输出
 * Output      : 1: 解析成功; 0: 参数无效
 * Note        : 支持 byte/b/0、half/halfword/h/1、word/w/2。
 *******************************************************************************/
static INT8U ParseDwtSizeToken(const char *token, uint8_t *data_size)
{
    if ((token == (const char *)0) || (data_size == (uint8_t *)0))
    {
        return 0u;
    }

    if ((IsDbgctrlTextEqual(token, "0") != 0u) ||
        (IsDbgctrlTextEqual(token, "b") != 0u) ||
        (IsDbgctrlTextEqual(token, "byte") != 0u))
    {
        *data_size = DWTCTRL_SIZE_BYTE;
        return 1u;
    }

    if ((IsDbgctrlTextEqual(token, "1") != 0u) ||
        (IsDbgctrlTextEqual(token, "h") != 0u) ||
        (IsDbgctrlTextEqual(token, "half") != 0u) ||
        (IsDbgctrlTextEqual(token, "halfword") != 0u))
    {
        *data_size = DWTCTRL_SIZE_HALFWORD;
        return 1u;
    }

    if ((IsDbgctrlTextEqual(token, "2") != 0u) ||
        (IsDbgctrlTextEqual(token, "w") != 0u) ||
        (IsDbgctrlTextEqual(token, "word") != 0u))
    {
        *data_size = DWTCTRL_SIZE_WORD;
        return 1u;
    }

    return 0u;
}

/*******************************************************************************
 * Name        : ParseDbgctrlCmd
 * Descript    : 调试控制命令解析函数
 * Input       : data: 串口命令数据
 *               len: 命令数据长度
 *               cmd: 命令解析结果输出
 * Output      : 1: 解析成功; 0: 命令无效
 * Note        : 这里只把文本转换成 DBGCTRL_CMD_MSG, 不直接操作断点、单步或 DWT 硬件。
 *               命令格式:
 *                 功能              命令内容
 *                 继续运行          normal
 *                 继续运行          0
 *                 设置断点停止      stop <FPB比较器编号> <地址>
 *                 设置断点停止      1 <FPB比较器编号> <地址>
 *                 单步调试          step <FPB比较器编号> <地址> <调试触发次数>
 *                 单步调试          2 <FPB比较器编号> <地址> <调试触发次数>
 *                 关闭DWT观察点     dwt off
 *                 DWT指令地址比较   dwt pc <比较器编号> <地址> <mask位数>
 *                 DWT数据地址比较   dwt data <比较器编号> <地址> <mask位数> <访问类型>
 *                 DWT数据值比较     dwt val <比较器编号> <数据值> <数据宽度> <访问类型>
 *                 DWT地址+值比较    dwt data-val <地址比较器编号> <数据值比较器编号> <地址> <mask位数> <数据值> <数据宽度> <访问类型>
 *
 *               参数说明:
 *                 <地址>/<数据值>                  按十六进制解析, 可以不带 0x 前缀。
 *                 <比较器编号>/<mask位数>/<调试触发次数> 按十进制解析。
 *                 <调试触发次数>                  包含起始断点命中, 后续执行次数为该值减 1。
 *                 <数据宽度>                       支持 b/byte/0、h/half/halfword/1、w/word/2。
 *                 <访问类型>                       支持 r/read/0、w/write/1、rw/readwrite/2。
 *                 主 SRAM 代码断点仍使用 BKPT, 命令中的 FPB 比较器编号不会被占用。
 *******************************************************************************/
INT8U ParseDbgctrlCmd(const INT8U *data, INT16U len, DBGCTRL_CMD_MSG *cmd)
{
    char frame[USART_REC_LEN + 1u];
    char *tokens[DBGCTRL_MAX_TOKENS];
    uint8_t token_count;
    uint8_t arg_count;
    uint32_t addr;
    uint32_t steps;
    uint32_t comp;
    uint32_t value_comp;
    uint32_t mask_bits;
    uint32_t value;
    uint8_t access_mode;
    uint8_t data_size;

    if ((data == (const INT8U *)0) || (cmd == (DBGCTRL_CMD_MSG *)0) || (len > USART_REC_LEN))
    {
        return 0u;
    }

    memset(cmd, 0, sizeof(DBGCTRL_CMD_MSG));
    memcpy(frame, data, len);
    frame[len] = '\0';
    TrimDbgctrlFrame(frame);

    token_count = SplitDbgctrlTokens(frame, tokens, DBGCTRL_MAX_TOKENS);
    if ((token_count == 0u) || (token_count > DBGCTRL_MAX_TOKENS))
    {
        return 0u;
    }

    if ((token_count == 1u) &&
        ((IsDbgctrlTextEqual(tokens[0], "0") != 0u) ||
         (IsDbgctrlTextEqual(tokens[0], "normal") != 0u)))
    {
        cmd->mode = DBGCTRL_MODE_NORMAL;
        return 1u;
    }

    if ((token_count == 3u) &&
        ((IsDbgctrlTextEqual(tokens[0], "1") != 0u) ||
         (IsDbgctrlTextEqual(tokens[0], "stop") != 0u)))
    {
        if ((ParseDbgctrlDecToken(tokens[1], &comp) == 0u) ||
            (ParseDbgctrlHexToken(tokens[2], &addr) == 0u) ||
            (comp > 255u))
        {
            return 0u;
        }

        cmd->mode = DBGCTRL_MODE_STOP;
        cmd->fpb_comp = (uint8_t)comp;
        cmd->break_addr = addr;
        return 1u;
    }

    if ((token_count == 4u) &&
        ((IsDbgctrlTextEqual(tokens[0], "2") != 0u) ||
         (IsDbgctrlTextEqual(tokens[0], "step") != 0u)))
    {
        if ((ParseDbgctrlDecToken(tokens[1], &comp) == 0u) ||
            (ParseDbgctrlHexToken(tokens[2], &addr) == 0u) ||
            (ParseDbgctrlDecToken(tokens[3], &steps) == 0u) ||
            (comp > 255u) ||
            (steps == 0u) ||
            (steps > 0xFFFFu))
        {
            return 0u;
        }

        cmd->mode = DBGCTRL_MODE_SINGLE_STEP;
        cmd->fpb_comp = (uint8_t)comp;
        cmd->break_addr = addr;
        cmd->step_count = (uint16_t)steps;
        return 1u;
    }

    if ((token_count == 2u) &&
        (IsDbgctrlTextEqual(tokens[0], "dwt") != 0u) &&
        (IsDbgctrlTextEqual(tokens[1], "off") != 0u))
    {
        cmd->mode = DBGCTRL_MODE_DWT_OFF;
        return 1u;
    }

    if ((token_count >= 2u) &&
        (IsDbgctrlTextEqual(tokens[0], "dwt") != 0u) &&
        (IsDbgctrlTextEqual(tokens[1], "pc") != 0u))
    {
        arg_count = (uint8_t)(token_count - 2u);
        if ((arg_count != 3u) ||
            (ParseDbgctrlDecToken(tokens[2], &comp) == 0u) ||
            (ParseDbgctrlHexToken(tokens[3], &addr) == 0u) ||
            (ParseDbgctrlDecToken(tokens[4], &mask_bits) == 0u))
        {
            return 0u;
        }

        if ((comp > 255u) || (mask_bits > 255u))
        {
            return 0u;
        }

        cmd->mode = DBGCTRL_MODE_DWT_INSN_ADDR;
        cmd->dwt_comp = (uint8_t)comp;
        cmd->dwt_addr = addr;
        cmd->dwt_mask_bits = (uint8_t)mask_bits;
        return 1u;
    }

    if ((token_count >= 2u) &&
        (IsDbgctrlTextEqual(tokens[0], "dwt") != 0u) &&
        (IsDbgctrlTextEqual(tokens[1], "data") != 0u))
    {
        arg_count = (uint8_t)(token_count - 2u);
        if ((arg_count != 4u) ||
            (ParseDbgctrlDecToken(tokens[2], &comp) == 0u) ||
            (ParseDbgctrlHexToken(tokens[3], &addr) == 0u) ||
            (ParseDbgctrlDecToken(tokens[4], &mask_bits) == 0u) ||
            (ParseDwtAccessToken(tokens[5], &access_mode) == 0u))
        {
            return 0u;
        }

        if ((comp > 255u) || (mask_bits > 255u))
        {
            return 0u;
        }

        cmd->mode = DBGCTRL_MODE_DWT_DATA_ADDR;
        cmd->dwt_comp = (uint8_t)comp;
        cmd->dwt_addr = addr;
        cmd->dwt_mask_bits = (uint8_t)mask_bits;
        cmd->dwt_access_mode = access_mode;
        return 1u;
    }

    if ((token_count >= 2u) &&
        (IsDbgctrlTextEqual(tokens[0], "dwt") != 0u) &&
        (IsDbgctrlTextEqual(tokens[1], "val") != 0u))
    {
        arg_count = (uint8_t)(token_count - 2u);
        if ((arg_count != 4u) ||
            (ParseDbgctrlDecToken(tokens[2], &comp) == 0u) ||
            (ParseDbgctrlHexToken(tokens[3], &value) == 0u) ||
            (ParseDwtSizeToken(tokens[4], &data_size) == 0u) ||
            (ParseDwtAccessToken(tokens[5], &access_mode) == 0u))
        {
            return 0u;
        }

        if (comp > 255u)
        {
            return 0u;
        }

        cmd->mode = DBGCTRL_MODE_DWT_DATA_VALUE;
        cmd->dwt_value_comp = (uint8_t)comp;
        cmd->dwt_value = value;
        cmd->dwt_data_size = data_size;
        cmd->dwt_access_mode = access_mode;
        return 1u;
    }

    if ((token_count >= 2u) &&
        (IsDbgctrlTextEqual(tokens[0], "dwt") != 0u) &&
        (IsDbgctrlTextEqual(tokens[1], "data-val") != 0u))
    {
        arg_count = (uint8_t)(token_count - 2u);
        if ((arg_count != 7u) ||
            (ParseDbgctrlDecToken(tokens[2], &comp) == 0u) ||
            (ParseDbgctrlDecToken(tokens[3], &value_comp) == 0u) ||
            (ParseDbgctrlHexToken(tokens[4], &addr) == 0u) ||
            (ParseDbgctrlDecToken(tokens[5], &mask_bits) == 0u) ||
            (ParseDbgctrlHexToken(tokens[6], &value) == 0u) ||
            (ParseDwtSizeToken(tokens[7], &data_size) == 0u) ||
            (ParseDwtAccessToken(tokens[8], &access_mode) == 0u))
        {
            return 0u;
        }

        if ((comp > 255u) || (value_comp > 255u) || (mask_bits > 255u))
        {
            return 0u;
        }

        cmd->mode = DBGCTRL_MODE_DWT_ADDR_VALUE;
        cmd->dwt_comp = (uint8_t)comp;
        cmd->dwt_value_comp = (uint8_t)value_comp;
        cmd->dwt_addr = addr;
        cmd->dwt_mask_bits = (uint8_t)mask_bits;
        cmd->dwt_value = value;
        cmd->dwt_data_size = data_size;
        cmd->dwt_access_mode = access_mode;
        return 1u;
    }

    return 0u;
}
