#include "sys.h"
#include "data.h"
#include "sysfunc.h"

/* 如果使用 OS, 则需要包含对应的头文件。 */
#if SYS_SUPPORT_OS
#include "os.h"   /* OS 支持 */
#endif

/******************************************************************************************/
/* 以下代码用于支持 printf, 需要在工程中选择 use MicroLIB */

#if 1
#if (__ARMCC_VERSION >= 6010050)            /* 使用 AC6 编译器时 */
__asm(".global __use_no_semihosting\n\t");  /* 声明不使用半主机模式 */
__asm(".global __ARM_use_no_argv \n\t");    /* AC6 需要声明 main 为无参数形式 */

#else
/* 使用 AC5 编译器时, 需要定义 __FILE 并关闭半主机模式 */
#pragma import(__use_no_semihosting)

//struct __FILE
//{
//    int handle;
//    /* Whatever you require here. If the only file you are using is */
//    /* standard output using printf() for debugging, no file handling */
//    /* is required. */
//};

#endif

/* 关闭半主机模式后, 需要重定向以下函数, 兼容 AC5/AC6。 */
int _ttywrch(int ch)
{
    ch = ch;
    return ch;
}

/* 重定义 _sys_exit() 以避免使用半主机模式。 */
void _sys_exit(int x)
{
    x = x;
}

char *_sys_command_string(char *cmd, int len)
{
    return NULL;
}

/* FILE 在 stdio.h 中定义。 */
FILE __stdout;

/* 重定向 fputc, printf 最终会通过该函数输出字符。 */
int fputc(int ch, FILE *f)
{
    while ((USART_UX->SR & 0X40) == 0);     /* 等待上一个字符发送完成 */

    USART_UX->DR = (uint8_t)ch;             /* 将待发送字符写入 DR 寄存器 */
    return ch;
}
#endif
/******************************************************************************************/
#if USART_EN_RX

/* 接收缓冲区, 最大长度为 USART_REC_LEN 字节。 */
uint8_t g_usart_rx_buf[USART_REC_LEN];

/*
 * 接收状态:
 * bit15: 接收完成标志
 * bit14: 已接收到 0x0d
 * bit13~0: 已接收的有效字节数
 */
uint16_t g_usart_rx_sta = 0;

/*******************************************************************************
 * @brief       串口X中断服务函数
 * @param       无
 * @retval      无
 * @note        以 0x0d 0x0a 作为一帧接收结束标志
 *******************************************************************************/
void USART_UX_IRQHandler(void)
{
    uint16_t rxsta = g_usart_rx_sta;
#if SYS_SUPPORT_OS   /* 如果 SYS_SUPPORT_OS 为真, 则需要支持 OS。 */
    OSIntEnter();
#endif

    while (USART_UX->SR & (1 << 5))              /* 循环读取已接收到的数据 */
    {
        uint8_t rxdata = USART_UX->DR;

        if (rxsta & USART_RX_STA_DONE)           /* 当前帧已接收完成, 丢弃后续数据 */
        {
            continue;
        }

        if (rxsta & USART_RX_STA_CR)             /* 已接收到 0x0d */
        {
            if (rxdata == 0x0a)                  /* 再收到 0x0a, 则认为一帧完成 */
            {
                rxsta |= USART_RX_STA_DONE;      /* 标记整帧接收完成 */
                OSSemPost(g_my_sem);             /* 通知通信任务处理本帧数据 */
            }
            else
            {
                rxsta = 0;                       /* 接收格式错误, 重新开始 */
            }
            continue;
        }

        if (rxdata == 0x0d)
        {
            rxsta |= USART_RX_STA_CR;            /* 标记已接收到 0x0d */
            continue;
        }

        g_usart_rx_buf[rxsta & USART_RX_STA_LEN_MASK] = rxdata; /* 保存有效数据 */
        rxsta++;

        if ((rxsta & USART_RX_STA_LEN_MASK) > (USART_REC_LEN - 1))
        {
            rxsta = 0;                           /* 缓冲区溢出, 重新开始接收 */
        }
    }

    if (USART_UX->SR & (1 << 4))                /* 检测到串口空闲线 */
    {
        volatile uint32_t sr;
        volatile uint32_t dr;

        sr = USART_UX->SR;                      /* 读 SR + DR 清除 IDLE 标志 */
        dr = USART_UX->DR;
        (void)sr;
        (void)dr;

        if (((rxsta & USART_RX_STA_DONE) == 0u) &&
            (((rxsta & USART_RX_STA_LEN_MASK) != 0u) ||
             ((rxsta & USART_RX_STA_CR) != 0u)))
        {
            rxsta = 0u;                         /* 空闲后仍未形成完整帧, 丢弃残留半帧 */
        }
    }

    g_usart_rx_sta = rxsta;

#if SYS_SUPPORT_OS  /* 如果 SYS_SUPPORT_OS 为真, 则需要支持 OS。 */
    OSIntExit();
#endif
}
#endif

/*******************************************************************************
 * Name        : usart_init
 * Descript    : 串口初始化函数
 * Input       : sclk: 串口时钟源频率, 单位 MHz
 *               串口1 和 串口6 的时钟源为: rcc_pclk2 = 84MHz
 *               串口2~5 / 7 / 8 的时钟源为: rcc_pclk1 = 42MHz
 *               baudrate: 波特率
 * Output      : no
 * Note        : 必须确保 sclk 设置正确, 否则波特率会异常; 函数内部会完成 GPIO、波特率和接收中断配置
 *******************************************************************************/
void usart_init(uint32_t sclk, uint32_t baudrate)
{
    uint32_t temp;
    /* IO 和时钟配置 */
    USART_TX_GPIO_CLK_ENABLE(); /* 使能串口 TX 引脚时钟 */
    USART_RX_GPIO_CLK_ENABLE(); /* 使能串口 RX 引脚时钟 */
    USART_UX_CLK_ENABLE();      /* 使能串口时钟 */

    sys_gpio_set(USART_TX_GPIO_PORT, USART_TX_GPIO_PIN,
                 SYS_GPIO_MODE_AF, SYS_GPIO_OTYPE_PP, SYS_GPIO_SPEED_MID, SYS_GPIO_PUPD_PU);    /* 配置 TX 引脚复用 */

    sys_gpio_set(USART_RX_GPIO_PORT, USART_RX_GPIO_PIN,
                 SYS_GPIO_MODE_AF, SYS_GPIO_OTYPE_PP, SYS_GPIO_SPEED_MID, SYS_GPIO_PUPD_PU);    /* 配置 RX 引脚复用 */

    sys_gpio_af_set(GPIOA, USART_TX_GPIO_PIN, USART_TX_GPIO_AF);    /* 设置 TX 引脚复用功能 */
    sys_gpio_af_set(GPIOA, USART_RX_GPIO_PIN, USART_RX_GPIO_AF);    /* 设置 RX 引脚复用功能 */

    temp = (sclk * 1000000 + baudrate / 2) / baudrate;              /* 计算 USARTDIV, OVER8 = 0 */
    /* 波特率设置 */
    USART_UX->BRR = temp;       /* 设置波特率 */
    USART_UX->CR1 = 0;          /* 清零 CR1 寄存器 */
    USART_UX->CR1 |= 0 << 12;   /* M = 0, 8 位数据位 */
    USART_UX->CR1 |= 0 << 15;   /* OVER8 = 0, 16 倍过采样 */
    USART_UX->CR1 |= 1 << 3;    /* 使能发送 */
#if USART_EN_RX  /* 如果启用了接收 */
    /* 使能接收与接收中断 */
    USART_UX->CR1 |= 1 << 2;    /* 使能接收 */
    USART_UX->CR1 |= 1 << 5;    /* 使能接收缓冲区非空中断 */
    USART_UX->CR1 |= 1 << 4;    /* 使能空闲线中断, 用于丢弃不完整帧 */
    sys_nvic_init(3, 3, USART_UX_IRQn, 2); /* 配置串口中断优先级, 分组 2 */
#endif
    USART_UX->CR1 |= 1 << 13;   /* 使能串口 */
}
