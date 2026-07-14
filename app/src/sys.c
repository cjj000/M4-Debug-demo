#include "sys.h"
#include "sysfunc.h"

/*******************************************************************************
 * Name        : sys_nvic_set_vector_table
 * Descript    : 中断向量表偏移设置函数
 * Input       : baseaddr: 向量表基地址
 *               offset: 偏移量, 低 9 位必须为 0
 * Output      : no
 * Note        : 设置 VTOR 寄存器, 切换当前使用的中断向量表基址
 *******************************************************************************/
void sys_nvic_set_vector_table(uint32_t baseaddr, uint32_t offset)
{
    /* 设置 NVIC 中断向量表偏移寄存器 VTOR, 低 9 位无效 */
    SCB->VTOR = baseaddr | (offset & (uint32_t)0xFFFFFE00);
}

/*******************************************************************************
 * Name        : sys_nvic_priority_group_config
 * Descript    : NVIC 优先级分组配置函数
 * Input       : group: 0~4, 共 5 个分组
 * Output      : no
 * Note        : 按给定分组设置抢占优先级和响应优先级的位数划分
 *******************************************************************************/
static void sys_nvic_priority_group_config(uint8_t group)
{
    uint32_t temp, temp1;
    temp1 = (~group) & 0x07;/* 取后三位 */
    temp1 <<= 8;
    temp = SCB->AIRCR;      /* 读取当前配置 */
    temp &= 0X0000F8FF;     /* 清除原有分组 */
    temp |= 0X05FA0000;     /* 写入钥匙值 */
    temp |= temp1;
    SCB->AIRCR = temp;      /* 设置分组 */
}

/*******************************************************************************
 * Name        : sys_nvic_init
 * Descript    : NVIC 中断初始化函数
 * Input       : pprio: 抢占优先级
 *               sprio: 响应优先级
 *               ch: 中断通道号
 *               group: 中断分组
 *               0: 0 位抢占优先级, 4 位响应优先级
 *               1: 1 位抢占优先级, 3 位响应优先级
 *               2: 2 位抢占优先级, 2 位响应优先级
 *               3: 3 位抢占优先级, 1 位响应优先级
 *               4: 4 位抢占优先级, 0 位响应优先级
 * Output      : no
 * Note        : 设置指定中断通道的优先级分组、优先级和使能状态; 优先级数值不能超出当前分组允许范围
 *******************************************************************************/
void sys_nvic_init(uint8_t pprio, uint8_t sprio, uint8_t ch, uint8_t group)
{
    uint32_t temp;
    sys_nvic_priority_group_config(group);  /* 设置中断分组 */
    temp = pprio << (4 - group);
    temp |= sprio & (0x0f >> group);
    temp &= 0xf;                            /* 只保留低 4 位 */
    NVIC->ISER[ch / 32] |= 1 << (ch % 32);  /* 使能对应中断位 */
    NVIC->IP[ch] |= temp << 4;              /* 设置优先级 */
}

/*******************************************************************************
 * Name        : sys_nvic_ex_config
 * Descript    : 外部中断配置函数
 * Input       : p_gpiox: GPIO 端口指针, 只针对 GPIOA~GPIOI
 *               pinx: 引脚位, 每一位代表一个 IO
 *               tmode: 触发方式
 *               SYS_GPIO_FTIR: 下降沿触发
 *               SYS_GPIO_RTIR: 上升沿触发
 *               SYS_GPIO_BTIR: 双边沿触发
 * Output      : no
 * Note        : 自动完成 GPIO 到 EXTI 中断线的映射并配置触发方式
 *******************************************************************************/
void sys_nvic_ex_config(GPIO_TypeDef *p_gpiox, uint16_t pinx, uint8_t tmode)
{
    uint8_t offset;
    uint32_t gpio_num = 0;      /* GPIO 编号, 0~10, 对应 GPIOA~GPIOK */
    uint32_t pinpos = 0, pos = 0, curpin = 0;

    gpio_num = ((uint32_t)p_gpiox - (uint32_t)GPIOA) / 0X400 ;/* 计算 GPIO 编号 */
    RCC->APB2ENR |= 1 << 14;    /* 使能 SYSCFG 时钟 */

    for (pinpos = 0; pinpos < 16; pinpos++)
    {
        pos = 1 << pinpos;      /* 当前检测位 */
        curpin = pinx & pos;    /* 判断该引脚是否需要配置 */

        if (curpin == pos)      /* 需要配置 */
        {
            offset = (pinpos % 4) * 4;
            SYSCFG->EXTICR[pinpos / 4] &= ~(0x000F << offset);  /* 清除原有映射 */
            SYSCFG->EXTICR[pinpos / 4] |= gpio_num << offset;   /* EXTI.BITx 映射到 GPIOx.BITx */

            EXTI->IMR |= 1 << pinpos;   /* 使能 line BITx 中断 */

            if (tmode & 0x01) EXTI->FTSR |= 1 << pinpos;        /* 配置下降沿触发 */

            if (tmode & 0x02) EXTI->RTSR |= 1 << pinpos;        /* 配置上升沿触发 */
        }
    }
}

/*******************************************************************************
 * Name        : sys_gpio_af_set
 * Descript    : GPIO 复用功能设置函数
 * Input       : p_gpiox: GPIO 端口指针
 *               pinx: 引脚位, 每一位代表一个 IO
 *               afx: AF0~AF15
 * Output      : no
 * Note        : 为指定 GPIO 引脚写入 AF 寄存器, 选择复用功能号
 *******************************************************************************/
void sys_gpio_af_set(GPIO_TypeDef *p_gpiox, uint16_t pinx, uint8_t afx)
{
    uint32_t pinpos = 0, pos = 0, curpin = 0;;

    for (pinpos = 0; pinpos < 16; pinpos++)
    {
        pos = 1 << pinpos;      /* 当前检测位 */
        curpin = pinx & pos;    /* 判断该引脚是否需要配置 */

        if (curpin == pos)      /* 需要配置 */
        {
            p_gpiox->AFR[pinpos >> 3] &= ~(0X0F << ((pinpos & 0X07) * 4));
            p_gpiox->AFR[pinpos >> 3] |= (uint32_t)afx << ((pinpos & 0X07) * 4);
        }
    }
}

/*******************************************************************************
 * Name        : sys_gpio_set
 * Descript    : GPIO 通用配置函数
 * Input       : p_gpiox: GPIO 端口指针
 *               pinx: 引脚位, 每一位代表一个 IO
 *               mode: 工作模式
 *               SYS_GPIO_MODE_IN: 普通输入
 *               SYS_GPIO_MODE_OUT: 普通输出
 *               SYS_GPIO_MODE_AF: 复用功能
 *               SYS_GPIO_MODE_AIN: 模拟输入
 *               otype: 输出类型
 *               SYS_GPIO_OTYPE_PP: 推挽输出
 *               SYS_GPIO_OTYPE_OD: 开漏输出
 *               ospeed: 输出速度
 *               pupd: 上下拉配置
 * Output      : no
 * Note        : 统一配置指定 GPIO 引脚的模式、输出类型、速度和上下拉属性; 输入模式或模拟模式下 OTYPE 和 OSPEED 无效
 *******************************************************************************/
void sys_gpio_set(GPIO_TypeDef *p_gpiox, uint16_t pinx, uint32_t mode, uint32_t otype, uint32_t ospeed, uint32_t pupd)
{
    uint32_t pinpos = 0, pos = 0, curpin = 0;

    for (pinpos = 0; pinpos < 16; pinpos++)
    {
        pos = 1 << pinpos;      /* 当前检测位 */
        curpin = pinx & pos;    /* 判断该引脚是否需要配置 */

        if (curpin == pos)      /* 需要配置 */
        {
            p_gpiox->MODER &= ~(3 << (pinpos * 2)); /* 清除原有模式 */
            p_gpiox->MODER |= mode << (pinpos * 2); /* 设置新模式 */

            if ((mode == 0X01) || (mode == 0X02))   /* 输出模式或复用模式 */
            {
                p_gpiox->OSPEEDR &= ~(3 << (pinpos * 2));       /* 清除原有速度 */
                p_gpiox->OSPEEDR |= (ospeed << (pinpos * 2));   /* 设置输出速度 */
                p_gpiox->OTYPER &= ~(1 << pinpos) ;             /* 清除原有输出类型 */
                p_gpiox->OTYPER |= otype << pinpos;             /* 设置输出类型 */
            }

            p_gpiox->PUPDR &= ~(3 << (pinpos * 2)); /* 清除原有上下拉 */
            p_gpiox->PUPDR |= pupd << (pinpos * 2); /* 设置上下拉 */
        }
    }
}

/*******************************************************************************
 * Name        : sys_gpio_pin_set
 * Descript    : GPIO 引脚输出设置函数
 * Input       : p_gpiox: GPIO 端口指针
 *               pinx: 引脚位
 *               status: 输出状态, 0 为低电平, 1 为高电平
 * Output      : no
 * Note        : 根据状态参数将指定 GPIO 引脚拉高或拉低
 *******************************************************************************/
void sys_gpio_pin_set(GPIO_TypeDef *p_gpiox, uint16_t pinx, uint8_t status)
{
    if (status & 0X01)
    {
        p_gpiox->BSRRL = pinx;  /* 将 GPIOx 的 pinx 置 1 */
    }
    else
    {
        p_gpiox->BSRRH = pinx;;  /* 将 GPIOx 的 pinx 清 0 */
    }
}

/*******************************************************************************
 * Name        : sys_gpio_pin_get
 * Descript    : GPIO 引脚输入读取函数
 * Input       : p_gpiox: GPIO 端口指针
 *               pinx: 引脚位
 * Output      : 0 表示低电平, 1 表示高电平
 * Note        : 读取指定 GPIO 引脚当前输入电平并返回 0 或 1
 *******************************************************************************/
uint8_t sys_gpio_pin_get(GPIO_TypeDef *p_gpiox, uint16_t pinx)
{
    if (p_gpiox->IDR & pinx)
    {
        return 1;   /* pinx 当前为高电平 */
    }
    else
    {
        return 0;   /* pinx 当前为低电平 */
    }
}

/*******************************************************************************
 * Name        : sys_wfi_set
 * Descript    : WFI 指令执行函数
 * Input       : no
 * Output      : no
 * Note        : 执行 WFI 指令使内核进入等待中断状态
 *******************************************************************************/
void sys_wfi_set(void)
{
    __ASM volatile("wfi");
}

/*******************************************************************************
 * Name        : sys_intx_disable
 * Descript    : 全局中断关闭函数
 * Input       : no
 * Output      : no
 * Note        : 关闭普通可屏蔽中断, 不影响 Fault 和 NMI
 *******************************************************************************/
void sys_intx_disable(void)
{
    __ASM volatile("cpsid i");
}

/*******************************************************************************
 * Name        : sys_intx_enable
 * Descript    : 全局中断开启函数
 * Input       : no
 * Output      : no
 * Note        : 重新打开普通可屏蔽中断
 *******************************************************************************/
void sys_intx_enable(void)
{
    __ASM volatile("cpsie i");
}

/*******************************************************************************
 * Name        : sys_msr_msp
 * Descript    : 主堆栈指针设置函数
 * Input       : addr: 栈顶地址
 * Output      : no
 * Note        : 将 MSP 设置为指定地址, 常用于启动阶段或跳转到应用程序入口前重设栈顶
 *******************************************************************************/
void sys_msr_msp(uint32_t addr)
{
    __set_MSP(addr);    /* 设置主堆栈地址 */
}

/*******************************************************************************
 * Name        : sys_standby
 * Descript    : 待机模式进入函数
 * Input       : no
 * Output      : no
 * Note        : 配置电源控制寄存器并执行 WFI, 使系统进入待机模式
 *******************************************************************************/
void sys_standby(void)
{
    RCC->APB1ENR |= 1 << 28;    /* 使能电源时钟 */
    PWR->CSR |= 1 << 8;         /* 清除 WKUP 引脚唤醒标志 */
    PWR->CR |= 1 << 2;          /* 清除 WKUP 标志 */
    PWR->CR |= 1 << 1;          /* PDDS = 1, 进入待机模式 */
    SCB->SCR |= 1 << 2;         /* 设置 SLEEPDEEP 位 */
    sys_wfi_set();              /* 执行 WFI 指令进入待机 */
}

/*******************************************************************************
 * Name        : sys_soft_reset
 * Descript    : 软件复位函数
 * Input       : no
 * Output      : no
 * Note        : 通过 AIRCR 寄存器触发一次系统软件复位
 *******************************************************************************/
void sys_soft_reset(void)
{
    SCB->AIRCR = 0X05FA0000 | (uint32_t)0x04;
}

/*******************************************************************************
 * Name        : sys_clock_set
 * Descript    : 系统时钟配置函数
 * Input       : plln: PLL 倍频系数, 取值范围 64~432
 *               pllm: PLL 预分频系数, 取值范围 2~63
 *               pllp: PLLP 分频系数, 取值为 2/4/6/8
 *               pllq: PLLQ 分频系数, 取值范围 2~15
 * Output      : 0: 成功; 1: HSE 启动失败; 2: PLL 启动失败; 4: 系统时钟切换失败
 * Note        : 启动 HSE/PLL 并切换系统主时钟, 同时配置总线分频和 Flash 等待周期
 *               Fvco = Fs * (plln / pllm)
 *               Fsys = Fvco / pllp
 *               Fq   = Fvco / pllq
 *               当外部晶振为 8MHz 时, 推荐配置: plln = 336, pllm = 8, pllp = 2, pllq = 7
 *               最终得到: Fsys = 168MHz, APB1 = 42MHz, APB2 = 84MHz
 *******************************************************************************/
uint8_t sys_clock_set(uint32_t plln, uint32_t pllm, uint32_t pllp, uint32_t pllq)
{
    uint32_t retry = 0;
    uint8_t retval = 0;
    uint8_t swsval = 0;

    RCC->CR |= 1 << 16; /* HSEON = 1, 开启外部高速时钟 */

    while (((RCC->CR & (1 << 17)) == 0) && (retry < 0X7FFF))
    {
        retry++;        /* 等待 HSE 就绪 */
    }

    if (retry == 0X7FFF)
    {
        retval = 1;     /* HSE 无法启动 */
    }
    else
    {
        RCC->APB1ENR |= 1 << 28;                /* 使能电源接口时钟 */
        PWR->CR |= 3 << 14;                     /* 高性能模式, 时钟可达 168MHz */
        
        RCC->PLLCFGR |= 0X3F & pllm;            /* 配置 PLLM 预分频 */
        RCC->PLLCFGR |= plln << 6;              /* 配置 PLLN 倍频 */
        RCC->PLLCFGR |= ((pllp >> 1) - 1) << 16;/* 配置 PLLP 分频 */
        RCC->PLLCFGR |= pllq << 24;             /* 配置 PLLQ 分频 */
        RCC->PLLCFGR |= 1 << 22;                /* 选择 HSE 作为 PLL 时钟源 */

        RCC->CFGR |= 0 << 4;                    /* AHB 不分频 */
        RCC->CFGR |= 5 << 10;                   /* APB1 4 分频 */
        RCC->CFGR |= 4 << 13;                   /* APB2 2 分频 */

        RCC->CR |= 1 << 24;                     /* 开启 PLL */

        retry = 0;
        while ((RCC->CR & (1 << 25)) == 0)      /* 等待 PLL 就绪 */
        {
            retry++;

            if (retry > 0X1FFFFF)
            {
                retval = 2;                     /* PLL 无法启动 */
                break;
            }
        }

        FLASH->ACR |= 1 << 8;                   /* 使能预取 */
        FLASH->ACR |= 1 << 9;                   /* 使能指令 Cache */
        FLASH->ACR |= 1 << 10;                  /* 使能数据 Cache */
        FLASH->ACR |= 5 << 0;                   /* 5 个 CPU 等待周期 */
        
        RCC->CFGR |= 2 << 0;                    /* 选择 PLL 作为系统时钟 */
        
        retry = 0;
        while (swsval != 3)                     /* 等待系统时钟切换完成 */
        {
            swsval = (RCC->CFGR & 0X0C) >> 2;   /* 读取时钟状态 */
            retry++;

            if (retry > 0X1FFFFF)
            {
                retval = 4; /* 无法完成时钟切换 */
                break;
            }
        }
    }

    return retval;
}

/*******************************************************************************
 * Name        : sys_stm32_clock_init
 * Descript    : STM32 系统时钟初始化函数
 * Input       : plln: PLLN 倍频系数
 *               pllm: PLLM 预分频系数
 *               pllp: PLLP 分频系数
 *               pllq: PLLQ 分频系数
 * Output      : no
 * Note        : 复位时钟相关寄存器后调用 sys_clock_set 完成系统时钟初始化
 *******************************************************************************/
void sys_stm32_clock_init(uint32_t plln, uint32_t pllm, uint32_t pllp, uint32_t pllq)
{
    RCC->CR = 0x00000001;           /* 开启 HSI, 并复位其他配置 */
    RCC->CFGR = 0x00000000;         /* 复位 CFGR */
    RCC->PLLCFGR = 0x00000000;      /* 复位 PLLCFGR */
    RCC->CIR = 0x00000000;          /* 关闭所有时钟中断 */
    
    sys_clock_set(plln, pllm, pllp, pllq);  /* 配置系统时钟 */

    /* 配置中断向量表偏移 */
#ifdef  VECT_TAB_RAM
    sys_nvic_set_vector_table(SRAM_BASE, 0x0);
#else
    sys_nvic_set_vector_table(FLASH_BASE, 0x0);
#endif
}

/*******************************************************************************
 * Name        : EnableGPIO_PeriphClock
 * Descript    : GPIO 外设时钟使能函数
 * Input       : BitAddr: 引脚地址编码
 * Output      : no
 * Note        : 根据引脚地址编码使能对应 GPIO 端口的 AHB1 时钟
 *******************************************************************************/
void EnableGPIO_PeriphClock( uint16_t BitAddr )
{
   switch( BitAddr/BitsPerWord )
   {
	   case 0:
		   RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA, ENABLE);
		   break;
	   case 1:
		   RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB, ENABLE);
		   break;
	   case 2:
		   RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOC, ENABLE);
		   break;
	   case 3:
		   RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOD, ENABLE);
		   break;
	   case 4:
		   RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOE, ENABLE);
		   break;
	   case 5:
		   RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOF, ENABLE);
		   break;
	   case 6:
		   RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOG, ENABLE);
		   break;	   
	   case 7:
		   RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOH, ENABLE);
		   break;
		case 8:
		   RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOI, ENABLE);
		   break;
       default:
		   break;
   }
}

